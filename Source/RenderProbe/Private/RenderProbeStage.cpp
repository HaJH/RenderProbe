// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeStage.h"

#include "Components/ActorComponent.h"
#include "Components/DecalComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/LightComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/Scene.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureCube.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "FXSystem.h"
#include "HAL/IConsoleManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Interfaces/Interface_PostProcessVolume.h"
#include "Materials/MaterialInterface.h"
#include "Math/BoxSphereBounds.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraWorldManager.h"
#include "PreviewScene.h"
#include "RenderProbeCompilationWait.h"
#include "RenderProbeExposureWait.h"
#include "RenderProbeJob.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "Templates/Casts.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

namespace RenderProbeStageLocal
{
	/** Any id other than none gives the streamed level a name distinct from an already loaded copy of the same level. */
	static constexpr int32 LevelInstanceRenameId = 1;
	static constexpr double Half = 0.5;
	static constexpr uint8 OpaqueAlpha = 255;
	static constexpr const TCHAR* ReadRenderTargetStep = TEXT("reading the render target");
	static constexpr const TCHAR* WritePngStep = TEXT("writing the PNG");
	static constexpr const TCHAR* DefaultAutoExposureMethodVariable = TEXT("r.DefaultFeature.AutoExposure.Method");
	static constexpr TCHAR VolumeExposureFailureFormat[] = TEXT("post process volume '%s': %s");
	static constexpr const TCHAR* BoundedVolumeReason = TEXT("the volume sets the exposure but is not unbound");
	static constexpr const TCHAR* PartialBlendWeightReason = TEXT("the volume sets the exposure with a blend weight below 1");
	static constexpr const TCHAR* MissingBrightnessBoundReason = TEXT("the volume sets the exposure but does not override both the minimum and the maximum brightness");
	static constexpr const TCHAR* UnequalBrightnessBoundsReason = TEXT("the volume's minimum and maximum brightness differ");
	static constexpr const TCHAR* VolumesDisagreeReason = TEXT("the volume's brightness differs from that of another volume that sets the exposure");
	static constexpr const TCHAR* ManualMethodVolumeReason = TEXT("the volume sets the manual exposure method, which does not read the minimum and maximum brightness");
	static constexpr const TCHAR* ManualProjectDefaultReason = TEXT("the volumes fix the brightness without an exposure method and the project's default exposure method (r.DefaultFeature.AutoExposure.Method) is manual, which does not read the minimum and maximum brightness; set a non-manual method on a volume or in the profile");
	static constexpr const TCHAR* ProfileBrightnessWithoutMethodReason = TEXT("the profile's postProcess overrides the minimum or maximum auto exposure brightness without an exposure method while the world fixes the exposure; set autoExposureMethod in the profile as well");
	static constexpr TCHAR ExposureNotReadyFormat[] = TEXT("the exposure read back from the GPU had not reached the view before the final render (exposure wait: %s)");
	static constexpr int32 CaptureViewIndex = 0;
	static constexpr float NoMaxSimTime = 0.f;
	static constexpr bool bResetOnActivate = true;
	static constexpr bool bWaitForGpu = false;
	static constexpr TCHAR NiagaraBoundsUnavailableFormat[] = TEXT("camera '%s' frames the subject's bounds, and its Niagara system %s has no niagaraBounds, no fixed bounds and not every emitter has fixed bounds");

	static FTransform ToTransform(const FRenderProbeTransform& Transform)
	{
		return FTransform(Transform.Rotation, Transform.Location, Transform.Scale);
	}

	static UMeshComponent* CreateMeshComponent(UObject& Mesh)
	{
		if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(&Mesh))
		{
			UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(GetTransientPackage());
			Component->SetStaticMesh(StaticMesh);
			return Component;
		}
		USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(GetTransientPackage());
		Component->bComponentUseFixedSkelBounds = true;
		Component->SetSkeletalMeshAsset(CastChecked<USkeletalMesh>(&Mesh));
		return Component;
	}

	static bool IsRegisteredIn(const UActorComponent& Component, const UWorld& World)
	{
		return Component.IsRegistered() && Component.GetWorld() == &World;
	}

	static void MakeOpaque(FImage& Image)
	{
		Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		for (FColor& Pixel : Image.AsBGRA8())
		{
			Pixel.A = OpaqueAlpha;
		}
	}

	static FRenderProbeVolumeExposure ToVolumeExposure(const FPostProcessVolumeProperties& Properties)
	{
		const FPostProcessSettings& Settings = *Properties.Settings;
		FRenderProbeVolumeExposure Exposure;
		Exposure.bUnbound = Properties.bIsUnbound;
		Exposure.BlendWeight = Properties.BlendWeight;
		Exposure.bOverridesMethod = Settings.bOverride_AutoExposureMethod;
		Exposure.Method = Settings.AutoExposureMethod;
		Exposure.bOverridesMinBrightness = Settings.bOverride_AutoExposureMinBrightness;
		Exposure.MinBrightness = Settings.AutoExposureMinBrightness;
		Exposure.bOverridesMaxBrightness = Settings.bOverride_AutoExposureMaxBrightness;
		Exposure.MaxBrightness = Settings.AutoExposureMaxBrightness;
		return Exposure;
	}

	static EAutoExposureMethod GetProjectDefaultAutoExposureMethod()
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(DefaultAutoExposureMethodVariable);
		check(Variable);
		const int32 Value = Variable->GetInt();
		return Value >= 0 && Value < AEM_MAX ? static_cast<EAutoExposureMethod>(Value) : FPostProcessSettings().AutoExposureMethod.GetValue();
	}

	static const TCHAR* DescribeUnsupportedWorldExposure(const ERenderProbeUnsupportedWorldExposure Reason)
	{
		switch (Reason)
		{
		case ERenderProbeUnsupportedWorldExposure::BoundedVolume:
			return BoundedVolumeReason;
		case ERenderProbeUnsupportedWorldExposure::PartialBlendWeight:
			return PartialBlendWeightReason;
		case ERenderProbeUnsupportedWorldExposure::MissingBrightnessBound:
			return MissingBrightnessBoundReason;
		case ERenderProbeUnsupportedWorldExposure::UnequalBrightnessBounds:
			return UnequalBrightnessBoundsReason;
		case ERenderProbeUnsupportedWorldExposure::VolumesDisagree:
			return VolumesDisagreeReason;
		case ERenderProbeUnsupportedWorldExposure::ManualMethodVolume:
			return ManualMethodVolumeReason;
		case ERenderProbeUnsupportedWorldExposure::ManualProjectDefault:
			return ManualProjectDefaultReason;
		}
		checkNoEntry();
		return nullptr;
	}

	/** Reads on the render thread, which updates the value, after every render command queued so far has run. */
	static float ReadLastExposure(USceneCaptureComponent2D& CaptureComponent)
	{
		const FSceneViewStateInterface* ViewState = CaptureComponent.GetViewState(CaptureViewIndex);
		check(ViewState);
		float LastExposure = 0.f;
		ENQUEUE_RENDER_COMMAND(RenderProbeReadLastExposure)([ViewState, &LastExposure](FRHICommandListImmediate&)
		{
			LastExposure = ViewState->GetLastEyeAdaptationExposure();
		});
		FlushRenderingCommands();
		return LastExposure;
	}
}

FRenderProbeStage::FRenderProbeStage(const FRenderProbeProfileSettings& Settings, const FRenderProbeStageAssets& Assets, const FIntPoint InResolution,
	const double InSimulationStepSeconds)
	: CaptureSetup(RenderProbeCaptureSetup::Make(Settings))
	, SubjectTransform(Settings.SubjectTransform.Rotation, Settings.SubjectTransform.Location)
	, Resolution(InResolution)
	, SimulationStepSeconds(InSimulationStepSeconds)
{
	Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues()
		.SetCreateDefaultLighting(false)
		.SetForceMipsResident(true)
		.SetTransactional(false)
		.AllowLumenPrimitiveTrackingInPreviewWorld(CaptureSetup.bUsesLumen));

	/** The preview world never ticks; only SetTime moves its time. */
	SetWorldTime(CurrentTimeSeconds);
	UWorld* World = Scene->GetWorld();
	if (!World->FXSystem.IsValid() && HasRenderScene())
	{
		World->FXSystem = FFXSystemInterface::Create(World->GetFeatureLevel(), World->Scene);
	}
	NiagaraUnavailable = RenderProbeNiagaraSetup::FindUnavailable(World->FXSystem.IsValid(), RenderProbeNiagaraSetup::GetTickFlushMode());

	RenderTarget.Reset(NewObject<UTextureRenderTarget2D>(GetTransientPackage()));
	RenderTarget->RenderTargetFormat = RTF_RGBA8_SRGB;
	RenderTarget->ClearColor = FLinearColor::Black;
	RenderTarget->InitAutoFormat(Resolution.X, Resolution.Y);
	RenderTarget->UpdateResourceImmediate(true);

	AddRig(Settings.Rig, Assets);
}

FRenderProbeStage::~FRenderProbeStage()
{
	for (ULevelStreamingDynamic* StreamedLevel : StreamedLevels)
	{
		StreamedLevel->SetIsRequestingUnloadAndRemoval(true);
	}
	if (!StreamedLevels.IsEmpty())
	{
		Scene->GetWorld()->FlushLevelStreaming(EFlushLevelStreamingType::Full);
	}
}

void FRenderProbeStage::AddRig(const FRenderProbeRigSettings& Rig, const FRenderProbeStageAssets& Assets)
{
	if (!Rig.bEnabled)
	{
		return;
	}

	if (Rig.DirectionalLight.bEnabled)
	{
		UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(GetTransientPackage());
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensity(Rig.DirectionalLight.Intensity);
		Light->SetLightColor(Rig.DirectionalLight.Color);
		Light->SetAtmosphereSunLight(Rig.DirectionalLight.bAtmosphereSunLight);
		Scene->AddComponent(Light, FTransform(Rig.DirectionalLight.Rotation));
	}

	if (Rig.SkyLight.bEnabled)
	{
		USkyLightComponent* SkyLight = NewObject<USkyLightComponent>(GetTransientPackage());
		SkyLight->SetMobility(EComponentMobility::Movable);
		SkyLight->SetIntensity(Rig.SkyLight.Intensity);
		if (Assets.SkyCubemap)
		{
			SkyLight->SourceType = SLS_SpecifiedCubemap;
			SkyLight->Cubemap = Assets.SkyCubemap;
		}
		else
		{
			SkyLight->SourceType = SLS_CapturedScene;
		}
		Scene->AddComponent(SkyLight, FTransform::Identity);
	}

	if (Rig.SkyAtmosphere.bEnabled)
	{
		Scene->AddComponent(NewObject<USkyAtmosphereComponent>(GetTransientPackage()), FTransform::Identity);
	}

	if (Rig.Floor.bEnabled && Assets.FloorMesh)
	{
		UStaticMeshComponent* Floor = NewObject<UStaticMeshComponent>(GetTransientPackage());
		Floor->SetStaticMesh(Assets.FloorMesh);
		if (Assets.FloorMaterial)
		{
			for (int32 SlotIndex = 0; SlotIndex < Floor->GetNumMaterials(); ++SlotIndex)
			{
				Floor->SetMaterial(SlotIndex, Assets.FloorMaterial);
			}
		}
		Scene->AddComponent(Floor, RenderProbeStageLocal::ToTransform(Rig.Floor.Transform));
	}
}

bool FRenderProbeStage::HasRenderScene() const
{
	const FSceneInterface* SceneInterface = Scene->GetWorld()->Scene;
	return SceneInterface && SceneInterface->GetRenderScene();
}

TArray<FString> FRenderProbeStage::StreamLevels(const TArray<FRenderProbeStageLevel>& Levels)
{
	UWorld* World = Scene->GetWorld();
	TArray<FString> FailedLevels;
	for (const FRenderProbeStageLevel& Level : Levels)
	{
		bool bSucceeded = false;
		ULevelStreamingDynamic* StreamedLevel = ULevelStreamingDynamic::LoadLevelInstance(
			World, Level.Level->GetPathName(), Level.Placement.Location, Level.Placement.Rotation, bSucceeded);
		if (!bSucceeded)
		{
			FailedLevels.Add(Level.Level->GetPathName());
			continue;
		}
		StreamedLevel->RenameForPIE(RenderProbeStageLocal::LevelInstanceRenameId);
		StreamedLevels.Add(StreamedLevel);
	}

	World->FlushLevelStreaming(EFlushLevelStreamingType::Full);
	CollectEnvironmentNiagara();
	return FailedLevels;
}

void FRenderProbeStage::CollectEnvironmentNiagara()
{
	const UWorld* World = Scene->GetWorld();
	for (UNiagaraComponent* Component : TObjectRange<UNiagaraComponent>())
	{
		if (RenderProbeStageLocal::IsRegisteredIn(*Component, *World) && Component->bAutoActivate && !SubjectNiagara.Contains(Component))
		{
			EnvironmentNiagara.AddUnique(Component);
		}
	}
	if (NiagaraUnavailable.IsSet())
	{
		return;
	}
	for (UNiagaraComponent* Component : EnvironmentNiagara)
	{
		ConfigureNiagara(*Component);
	}
}

void FRenderProbeStage::ConfigureNiagara(UNiagaraComponent& Component) const
{
	Component.SetForceSolo(true);
	Component.SetAllowScalability(false);
	Component.SetMaxSimTime(RenderProbeStageLocal::NoMaxSimTime);
}

TArray<UNiagaraComponent*> FRenderProbeStage::GetAllNiagara() const
{
	TArray<UNiagaraComponent*> Components = EnvironmentNiagara;
	Components.Append(SubjectNiagara);
	return Components;
}

TArray<FString> FRenderProbeStage::GetEnvironmentNiagaraNames() const
{
	TArray<FString> Names;
	for (const UNiagaraComponent* Component : EnvironmentNiagara)
	{
		Names.Add(Component->GetPathName());
	}
	return Names;
}

void FRenderProbeStage::SetWorldTime(const double Seconds)
{
	UWorld* World = Scene->GetWorld();
	World->TimeSeconds = Seconds;
	World->UnpausedTimeSeconds = Seconds;
	World->RealTimeSeconds = Seconds;
}

TArray<UMaterialInterface*> FRenderProbeStage::CollectSceneMaterials() const
{
	const UWorld* World = Scene->GetWorld();
	TArray<UMaterialInterface*> Materials;
	const auto AddMaterial = [&Materials](UMaterialInterface* Material)
	{
		if (Material)
		{
			Materials.AddUnique(Material);
		}
	};
	const auto AddBlendables = [&AddMaterial](const FPostProcessSettings& PostProcess)
	{
		for (const FWeightedBlendable& Blendable : PostProcess.WeightedBlendables.Array)
		{
			AddMaterial(Cast<UMaterialInterface>(Blendable.Object));
		}
	};

	for (const UPrimitiveComponent* Primitive : TObjectRange<UPrimitiveComponent>())
	{
		if (RenderProbeStageLocal::IsRegisteredIn(*Primitive, *World))
		{
			TArray<UMaterialInterface*> UsedMaterials;
			Primitive->GetUsedMaterials(UsedMaterials);
			for (UMaterialInterface* Material : UsedMaterials)
			{
				AddMaterial(Material);
			}
		}
	}
	for (const UDecalComponent* Decal : TObjectRange<UDecalComponent>())
	{
		if (RenderProbeStageLocal::IsRegisteredIn(*Decal, *World))
		{
			AddMaterial(Decal->GetDecalMaterial());
		}
	}
	for (const ULightComponent* Light : TObjectRange<ULightComponent>())
	{
		if (RenderProbeStageLocal::IsRegisteredIn(*Light, *World))
		{
			AddMaterial(Light->LightFunctionMaterial);
		}
	}
	for (const IInterface_PostProcessVolume& Volume : World->GetPostProcessVolumeIterator())
	{
		if (const FPostProcessSettings* PostProcess = Volume.GetProperties().Settings)
		{
			AddBlendables(*PostProcess);
		}
	}
	AddBlendables(CaptureSetup.PostProcess);
	for (const UNiagaraComponent* Component : EnvironmentNiagara)
	{
		if (const UNiagaraSystem* System = Component->GetAsset())
		{
			for (UMaterialInterface* Material : RenderProbeNiagaraSetup::CollectMaterials(*System))
			{
				AddMaterial(Material);
			}
		}
	}
	return Materials;
}

void FRenderProbeStage::UpdateEnvironmentCaptures()
{
	Scene->UpdateCaptureContents();
}

FRenderProbeSubject FRenderProbeStage::PlaceSubject(const FRenderProbeSubjectSource& Source)
{
	const FTransform Placement = RenderProbeStageLocal::ToTransform(Source.Transform) * SubjectTransform;
	FRenderProbeSubject Subject;
	Subject.NiagaraBounds = Source.NiagaraBounds;
	Subject.Visibility = Source.Visibility;

	if (Source.Mesh)
	{
		Subject.Mesh = RenderProbeStageLocal::CreateMeshComponent(*Source.Mesh);
		for (int32 SlotIndex = 0; SlotIndex < Source.SlotMaterials.Num(); ++SlotIndex)
		{
			if (Source.SlotMaterials[SlotIndex])
			{
				Subject.Mesh->SetMaterial(SlotIndex, Source.SlotMaterials[SlotIndex]);
			}
		}
		Scene->AddComponent(Subject.Mesh, Placement);
	}

	if (Source.Niagara)
	{
		check(!NiagaraUnavailable.IsSet());
		Subject.Niagara = NewObject<UNiagaraComponent>(GetTransientPackage());
		Subject.Niagara->bAutoActivate = false;
		Subject.Niagara->SetAsset(Source.Niagara);
		RenderProbeNiagaraParameters::Apply(*Subject.Niagara, Source.NiagaraParameters);
		ConfigureNiagara(*Subject.Niagara);
		Scene->AddComponent(Subject.Niagara, Placement);
		Subject.Niagara->Activate(RenderProbeStageLocal::bResetOnActivate);
		SubjectNiagara.Add(Subject.Niagara);
	}
	return Subject;
}

void FRenderProbeStage::RemoveSubject(const FRenderProbeSubject& Subject)
{
	if (Subject.Mesh)
	{
		Scene->RemoveComponent(Subject.Mesh);
	}
	if (Subject.Niagara)
	{
		SubjectNiagara.Remove(Subject.Niagara);
		Scene->RemoveComponent(Subject.Niagara);
	}
}

void FRenderProbeStage::BeginTimeline()
{
	CurrentTimeSeconds = 0.0;
	SetWorldTime(CurrentTimeSeconds);
	if (NiagaraUnavailable.IsSet())
	{
		return;
	}
	for (UNiagaraComponent* Component : GetAllNiagara())
	{
		Component->ResetSystem();
	}
}

TArray<const UNiagaraComponent*> FRenderProbeStage::WaitForNiagaraActivation(const double Deadline)
{
	if (NiagaraUnavailable.IsSet())
	{
		return {};
	}
	const TArray<UNiagaraComponent*> Components = GetAllNiagara();
	TArray<const UNiagaraComponent*> Inactive;
	RenderProbeCompilationWait::WaitUntil([&Components, &Inactive]()
	{
		Inactive.Reset();
		for (UNiagaraComponent* Component : Components)
		{
			if (!Component->IsActive())
			{
				Component->Activate(RenderProbeStageLocal::bResetOnActivate);
			}
			if (!Component->IsActive())
			{
				Inactive.Add(Component);
			}
		}
		return Inactive.IsEmpty();
	}, Deadline);
	return Inactive;
}

void FRenderProbeStage::SetTime(const double Seconds)
{
	check(Seconds >= CurrentTimeSeconds);
	const TArray<UNiagaraComponent*> Components = NiagaraUnavailable.IsSet() ? TArray<UNiagaraComponent*>() : GetAllNiagara();
	if (!Components.IsEmpty())
	{
		const int32 TickCount = FMath::RoundToInt32((Seconds - CurrentTimeSeconds) / SimulationStepSeconds);
		for (int32 Tick = 1; Tick <= TickCount; ++Tick)
		{
			SetWorldTime(CurrentTimeSeconds + Tick * SimulationStepSeconds);
			for (UNiagaraComponent* Component : Components)
			{
				Component->AdvanceSimulation(1, static_cast<float>(SimulationStepSeconds));
			}
		}
	}
	CurrentTimeSeconds = Seconds;
	SetWorldTime(CurrentTimeSeconds);
	if (!Components.IsEmpty())
	{
		UWorld* World = Scene->GetWorld();
		World->SendAllEndOfFrameUpdates();
		FNiagaraWorldManager* WorldManager = FNiagaraWorldManager::Get(World);
		check(WorldManager);
		WorldManager->FlushComputeAndDeferredQueues(RenderProbeStageLocal::bWaitForGpu);
	}
}

TValueOrError<FRenderProbeResolvedExposure, FString> FRenderProbeStage::ResolveExposure() const
{
	TArray<FRenderProbeVolumeExposure> Volumes;
	TArray<FString> VolumeNames;
	for (const IInterface_PostProcessVolume& Volume : Scene->GetWorld()->GetPostProcessVolumeIterator())
	{
		const FPostProcessVolumeProperties Properties = Volume.GetProperties();
		if (Properties.bIsEnabled && Properties.Settings)
		{
			Volumes.Add(RenderProbeStageLocal::ToVolumeExposure(Properties));
			VolumeNames.Add(CastChecked<UObject>(&Volume)->GetPathName());
		}
	}

	const FRenderProbeWorldExposureClassification WorldExposure = RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes,
		RenderProbeStageLocal::GetProjectDefaultAutoExposureMethod());
	TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(CaptureSetup.PostProcess,
		WorldExposure.Exposure);
	if (Resolved.HasValue())
	{
		return MakeValue(Resolved.StealValue());
	}
	if (Resolved.GetError() == ERenderProbeExposureFailure::ProfileBrightnessWithoutMethod)
	{
		return MakeError(FString(RenderProbeStageLocal::ProfileBrightnessWithoutMethodReason));
	}
	const TCHAR* Reason = RenderProbeStageLocal::DescribeUnsupportedWorldExposure(WorldExposure.Reason);
	if (!WorldExposure.VolumeIndex.IsSet())
	{
		return MakeError(FString(Reason));
	}
	return MakeError(FString::Printf(RenderProbeStageLocal::VolumeExposureFailureFormat, *VolumeNames[WorldExposure.VolumeIndex.GetValue()], Reason));
}

TValueOrError<ERenderProbeExposureSource, FRenderProbeDiagnostic> FRenderProbeStage::Capture(const FRenderProbeSubject& Subject, const FRenderProbeCamera& Camera,
	const FString& FilePath)
{
	TValueOrError<FTransform, FRenderProbeDiagnostic> CameraTransform = MakeCameraTransform(Subject, Camera);
	if (CameraTransform.HasError())
	{
		return MakeError(CameraTransform.StealError());
	}
	TValueOrError<FRenderProbeResolvedExposure, FString> Exposure = ResolveExposure();
	if (Exposure.HasError())
	{
		return MakeError(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::UnresolvedExposure, FString(), Exposure.StealError()));
	}

	USceneCaptureComponent2D* CaptureComponent = NewObject<USceneCaptureComponent2D>(GetTransientPackage());
	CaptureComponent->TextureTarget = RenderTarget.Get();
	CaptureComponent->CaptureSource = SCS_FinalColorLDR;
	CaptureComponent->bCaptureEveryFrame = false;
	CaptureComponent->bCaptureOnMovement = false;
	CaptureComponent->bAlwaysPersistRenderingState = true;
	CaptureComponent->FOVAngle = Camera.Fov;
	CaptureComponent->PostProcessSettings = Exposure.GetValue().PostProcess;
	CaptureComponent->PostProcessBlendWeight = 1.f;
	Scene->AddComponent(CaptureComponent, CameraTransform.GetValue());
	CaptureComponent->ShowFlags.SetTemporalAA(false);
	CaptureComponent->ShowFlags.SetMotionBlur(false);
	const FRenderProbeNiagaraCaptureFilter NiagaraFilter = RenderProbeNiagaraSetup::MakeCaptureFilter(Subject.Visibility);
	CaptureComponent->ShowFlags.SetNiagara(NiagaraFilter.bShowNiagara);
	if (NiagaraFilter.bShowOnlyNiagara)
	{
		CaptureComponent->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		for (UNiagaraComponent* Component : GetAllNiagara())
		{
			CaptureComponent->ShowOnlyComponent(Component);
		}
	}

	const int32 FinalCaptureIndex = CaptureSetup.CaptureCount - 1;
	for (int32 CaptureIndex = 0; CaptureIndex < FinalCaptureIndex; ++CaptureIndex)
	{
		CaptureComponent->CaptureScene();
		RenderProbeExposureWait::WaitForSubmittedRenders();
	}
	if (RenderProbeStageLocal::ReadLastExposure(*CaptureComponent) <= 0.f)
	{
		Scene->RemoveComponent(CaptureComponent);
		return MakeError(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::ExposureNotReady, FString(),
			FString::Printf(RenderProbeStageLocal::ExposureNotReadyFormat, RenderProbeExposureWait::GetName(RenderProbeExposureWait::Get()))));
	}
	CaptureComponent->CaptureScene();

	FImage Image;
	const bool bRead = FImageUtils::GetRenderTargetImage(RenderTarget.Get(), Image);
	Scene->RemoveComponent(CaptureComponent);
	if (!bRead)
	{
		return MakeError(FRenderProbeDiagnostic::MakeOutputFailed(FilePath, RenderProbeStageLocal::ReadRenderTargetStep));
	}
	RenderProbeStageLocal::MakeOpaque(Image);
	if (!FImageUtils::SaveImageByExtension(*FilePath, Image))
	{
		return MakeError(FRenderProbeDiagnostic::MakeOutputFailed(FilePath, RenderProbeStageLocal::WritePngStep));
	}
	return MakeValue(Exposure.GetValue().Source);
}

TValueOrError<FTransform, FRenderProbeDiagnostic> FRenderProbeStage::MakeCameraTransform(const FRenderProbeSubject& Subject, const FRenderProbeCamera& Camera) const
{
	if (Camera.Mode == ERenderProbeCameraMode::Explicit)
	{
		return MakeValue(FTransform(Camera.Rotation, Camera.Location));
	}

	TOptional<FBoxSphereBounds> Bounds;
	if (Subject.Mesh)
	{
		Bounds = Subject.Mesh->Bounds;
	}
	if (Subject.Niagara)
	{
		if (!Subject.NiagaraBounds.IsSet())
		{
			return MakeError(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::NiagaraBoundsUnavailable, FString(),
				FString::Printf(RenderProbeStageLocal::NiagaraBoundsUnavailableFormat, *Camera.Name, *GetPathNameSafe(Subject.Niagara->GetAsset()))));
		}
		const FBoxSphereBounds NiagaraBounds(Subject.NiagaraBounds->TransformBy(Subject.Niagara->GetComponentTransform()));
		Bounds = Bounds.IsSet() ? Union(Bounds.GetValue(), NiagaraBounds) : NiagaraBounds;
	}
	check(Bounds.IsSet());

	const double HalfHorizontalFov = FMath::DegreesToRadians(Camera.Fov * RenderProbeStageLocal::Half);
	const double HalfVerticalFov = FMath::Atan(FMath::Tan(HalfHorizontalFov) * Resolution.Y / Resolution.X);
	const double Distance = Bounds->SphereRadius / FMath::Sin(FMath::Min(HalfHorizontalFov, HalfVerticalFov));
	const FRotator Rotation(Camera.Pitch, Camera.Yaw, 0.f);
	return MakeValue(FTransform(Rotation, Bounds->Origin - Rotation.Vector() * Distance));
}
