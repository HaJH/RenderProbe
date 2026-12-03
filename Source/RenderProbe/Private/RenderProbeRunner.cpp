// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeRunner.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Components/MeshComponent.h"
#include "CoreGlobals.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "Math/Box.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Optional.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "RenderProbeCommandLineSwitches.h"
#include "RenderProbeComparison.h"
#include "RenderProbeCompilationWait.h"
#include "RenderProbeContactSheet.h"
#include "RenderProbeDiagnostic.h"
#include "RenderProbeExposureSource.h"
#include "RenderProbeJob.h"
#include "RenderProbeJobValidation.h"
#include "RenderProbeJson.h"
#include "RenderProbeLog.h"
#include "RenderProbeMaterialStats.h"
#include "RenderProbeNiagaraParameters.h"
#include "RenderProbeNiagaraSetup.h"
#include "RenderProbeOutputPaths.h"
#include "RenderProbeProfile.h"
#include "RenderProbeStage.h"
#include "RenderProbeTimeline.h"
#include "Templates/ValueOrError.h"
#include "UObject/SoftObjectPath.h"

namespace RenderProbeRunnerLocal
{
	static constexpr TCHAR ObjectNameDelimiter = TEXT('.');
	static constexpr const TCHAR* WriteResultStep = TEXT("writing result.json");
	static constexpr const TCHAR* ReadSheetFrameStep = TEXT("reading a capture for the contact sheet");
	static constexpr const TCHAR* WriteSheetStep = TEXT("writing the contact sheet");
	static constexpr const TCHAR* RepeatCapturePrefix = TEXT("RenderProbeRepeat-");
	static constexpr const TCHAR* RepeatCaptureExtension = TEXT(".png");
	static constexpr const TCHAR* ListSeparator = TEXT(", ");

	struct FSlotMaterial
	{
		FString Key;
		UMaterialInterface* Material = nullptr;
	};

	static bool CanRenderInThisProcess()
	{
		return !IsRunningCommandlet() || IsAllowCommandletRendering();
	}

	static void ReportRenderingUnavailable(const FString& Detail, FRenderProbeResult& OutResult)
	{
		UE_LOG(LogRenderProbe, Error, TEXT("%s"), *Detail);
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::RenderingUnavailable, FString(), Detail));
	}

	static TSet<FString> CollectComparedItemNames(const FRenderProbeJob& Job)
	{
		TSet<FString> Names;
		for (const FRenderProbeCompare& Compare : Job.Compare)
		{
			Names.Add(Compare.A);
			Names.Add(Compare.B);
		}
		return Names;
	}

	static FString FindCapture(const FRenderProbeResult& Result, const FString& ItemName, const FString& CameraName, const double TimeSeconds)
	{
		const FRenderProbeItemResult* Item = Result.Items.FindByPredicate([&ItemName](const FRenderProbeItemResult& Candidate)
		{
			return Candidate.Name.Equals(ItemName, ESearchCase::CaseSensitive);
		});
		const FRenderProbeCapture* Capture = Item ? Item->Captures.FindByPredicate([&CameraName, TimeSeconds](const FRenderProbeCapture& Candidate)
		{
			return Candidate.Camera.Equals(CameraName, ESearchCase::CaseSensitive) && Candidate.TimeSeconds == TimeSeconds;
		}) : nullptr;
		return Capture ? Capture->Image : FString();
	}

	static TArray<FString> FindCameraCaptures(const FRenderProbeItemResult& Item, const FString& CameraName)
	{
		TArray<FString> Paths;
		for (const FRenderProbeCapture& Capture : Item.Captures)
		{
			if (Capture.Camera.Equals(CameraName, ESearchCase::CaseSensitive))
			{
				Paths.Add(Capture.Image);
			}
		}
		return Paths;
	}

	static void WriteSheet(const TArray<FString>& FramePaths, const FIntPoint SheetSize, const FString& CameraName, const FString& SheetPath,
		FRenderProbeItemResult& OutItemResult)
	{
		TArray<FImage> Frames;
		for (const FString& FramePath : FramePaths)
		{
			if (!FImageUtils::LoadImage(*FramePath, Frames.AddDefaulted_GetRef()))
			{
				OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::MakeOutputFailed(FramePath, ReadSheetFrameStep));
				return;
			}
		}
		if (!FImageUtils::SaveImageByExtension(*SheetPath, RenderProbeContactSheet::Make(Frames, SheetSize)))
		{
			OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::MakeOutputFailed(SheetPath, WriteSheetStep));
			return;
		}
		OutItemResult.Sheets.Add(CameraName, SheetPath);
	}

	static void CaptureSubjectTimeline(FRenderProbeStage& Stage, const FRenderProbeSubject& Subject, const FRenderProbeJob& Job, const FString& ItemName,
		const TArray<double>& Times, const bool bCompared, TMap<FString, FString>& OutRepeatPathsByCapture, FRenderProbeItemResult& OutItemResult)
	{
		for (int32 TimeIndex = 0; TimeIndex < Times.Num(); ++TimeIndex)
		{
			Stage.SetTime(Times[TimeIndex]);
			for (const FRenderProbeCamera& Camera : Job.Cameras)
			{
				const FString CapturePath = RenderProbeOutputPaths::CapturePath(Job.OutputDir, ItemName, Camera.Name, TimeIndex, Times.Num());
				TValueOrError<ERenderProbeExposureSource, FRenderProbeDiagnostic> Captured = Stage.Capture(Subject, Camera, CapturePath);
				if (Captured.HasError())
				{
					OutItemResult.Diagnostics.Add(Captured.StealError());
					continue;
				}
				FRenderProbeCapture& Capture = OutItemResult.Captures.AddDefaulted_GetRef();
				Capture.Camera = Camera.Name;
				Capture.TimeSeconds = Times[TimeIndex];
				Capture.Image = CapturePath;
				OutItemResult.ExposureSource = Captured.GetValue();
				if (!bCompared)
				{
					continue;
				}

				const FString RepeatPath = FPaths::CreateTempFilename(FPlatformProcess::UserTempDir(), RepeatCapturePrefix, RepeatCaptureExtension);
				TValueOrError<ERenderProbeExposureSource, FRenderProbeDiagnostic> Repeated = Stage.Capture(Subject, Camera, RepeatPath);
				if (Repeated.HasValue())
				{
					OutRepeatPathsByCapture.Add(CapturePath, RepeatPath);
				}
				else
				{
					OutItemResult.Diagnostics.Add(Repeated.StealError());
				}
			}
		}
	}

	static void WriteItemSheets(const FRenderProbeJob& Job, const FString& ItemName, const int32 TimeCount, FRenderProbeItemResult& OutItemResult)
	{
		if (TimeCount <= 1)
		{
			return;
		}
		for (const FRenderProbeCamera& Camera : Job.Cameras)
		{
			const TArray<FString> FramePaths = FindCameraCaptures(OutItemResult, Camera.Name);
			if (FramePaths.Num() == TimeCount)
			{
				WriteSheet(FramePaths, Job.Resolution, Camera.Name, RenderProbeOutputPaths::SheetPath(Job.OutputDir, ItemName, Camera.Name), OutItemResult);
			}
		}
	}

	static FString FindRepeat(const TMap<FString, FString>& RepeatPathsByCapture, const FString& CapturePath)
	{
		const FString* Path = CapturePath.IsEmpty() ? nullptr : RepeatPathsByCapture.Find(CapturePath);
		return Path ? *Path : FString();
	}

	static void AddSubjectDiagnostic(const FRenderProbeSubjectDiagnostic& SubjectDiagnostic, FRenderProbeResult& OutResult)
	{
		FRenderProbeItemResult* Item = OutResult.Items.FindByPredicate([&SubjectDiagnostic](const FRenderProbeItemResult& Candidate)
		{
			return Candidate.Name.Equals(SubjectDiagnostic.Subject, ESearchCase::CaseSensitive);
		});
		check(Item);
		Item->Diagnostics.Add(SubjectDiagnostic.Diagnostic);
	}

	static void CompareCaptures(const FRenderProbeJob& Job, const TMap<FString, FString>& RepeatPathsByCapture, FRenderProbeResult& OutResult)
	{
		const TArray<double> Times = RenderProbeTimeline::GetTimes(Job.Timeline);
		for (const FRenderProbeCompare& Compare : Job.Compare)
		{
			for (const FRenderProbeCamera& Camera : Job.Cameras)
			{
				for (int32 TimeIndex = 0; TimeIndex < Times.Num(); ++TimeIndex)
				{
					FRenderProbeComparisonCaptures Captures;
					Captures.A = FindCapture(OutResult, Compare.A, Camera.Name, Times[TimeIndex]);
					Captures.ARepeat = FindRepeat(RepeatPathsByCapture, Captures.A);
					Captures.B = FindCapture(OutResult, Compare.B, Camera.Name, Times[TimeIndex]);
					Captures.BRepeat = FindRepeat(RepeatPathsByCapture, Captures.B);

					FRenderProbeComparisonOutcome Outcome = RenderProbeComparison::Judge(Compare, Camera.Name, Captures,
						RenderProbeOutputPaths::DiffPath(Job.OutputDir, Compare.Name, Camera.Name, TimeIndex, Times.Num()));
					Outcome.Result.TimeSeconds = Times[TimeIndex];
					for (const FRenderProbeSubjectDiagnostic& SubjectDiagnostic : Outcome.SubjectDiagnostics)
					{
						AddSubjectDiagnostic(SubjectDiagnostic, OutResult);
					}
					OutResult.Diagnostics.Append(MoveTemp(Outcome.JobDiagnostics));
					OutResult.Compare.Add(MoveTemp(Outcome.Result));
				}
			}
		}
	}

	static void DeleteRepeatCaptures(const TMap<FString, FString>& RepeatPathsByCapture)
	{
		for (const TPair<FString, FString>& Repeat : RepeatPathsByCapture)
		{
			IFileManager::Get().Delete(*Repeat.Value);
		}
	}

	static FString ToObjectPath(const FString& Path)
	{
		int32 DelimiterIndex = INDEX_NONE;
		if (Path.FindChar(ObjectNameDelimiter, DelimiterIndex))
		{
			return Path;
		}
		FString ObjectPath = Path;
		ObjectPath.AppendChar(ObjectNameDelimiter);
		ObjectPath += FPackageName::GetShortName(Path);
		return ObjectPath;
	}

	static bool IsSlotIndexKey(const FString& Key)
	{
		return !Key.IsEmpty() && Algo::AllOf(Key, [](const TCHAR Character) { return FChar::IsDigit(Character); });
	}

	static int32 FindSlotIndex(const FString& Key, const TArray<FName>& SlotNames)
	{
		if (IsSlotIndexKey(Key))
		{
			int32 SlotIndex = INDEX_NONE;
			LexFromString(SlotIndex, *Key);
			return SlotNames.IsValidIndex(SlotIndex) ? SlotIndex : INDEX_NONE;
		}
		return SlotNames.IndexOfByKey(FName(*Key));
	}

	static bool HasAnyDiagnostic(const FRenderProbeResult& Result)
	{
		return !Result.Diagnostics.IsEmpty()
			|| Algo::AnyOf(Result.Items, [](const FRenderProbeItemResult& Item) { return !Item.Diagnostics.IsEmpty(); });
	}

	static bool AreAllComparisonsSimilar(const FRenderProbeResult& Result)
	{
		return Algo::AllOf(Result.Compare, [](const FRenderProbeCompareResult& Compare)
		{
			return Compare.Similar.IsSet() && Compare.Similar.GetValue();
		});
	}

	static void AddResource(UMaterialInterface* Material, TArray<FMaterialResource*>& OutResources)
	{
		if (FMaterialResource* Resource = RenderProbeMaterialStats::FindResource(Material))
		{
			OutResources.AddUnique(Resource);
		}
	}

	static TOptional<FString> FindDefaultMaterialReason(UMaterialInterface* Material, const bool bSkeletal)
	{
		if (!Material)
		{
			return FString(TEXT("slot has no material"));
		}
		if (Material == UMaterial::GetDefaultMaterial(MD_Surface))
		{
			return FString::Printf(TEXT("slot uses the engine default material %s"), *Material->GetPathName());
		}

		const FMaterialResource* Resource = RenderProbeMaterialStats::FindResource(Material);
		if (!Resource)
		{
			return FString::Printf(TEXT("%s has no material resource for the editor shader platform"), *Material->GetPathName());
		}
		if (!Resource->GetCompileErrors().IsEmpty())
		{
			return FString::Printf(TEXT("%s failed to compile"), *Material->GetPathName());
		}
		if (!Resource->GetGameThreadShaderMap())
		{
			return FString::Printf(TEXT("%s has no shader map"), *Material->GetPathName());
		}
		if (bSkeletal && !Material->CheckMaterialUsage_Concurrent(MATUSAGE_SkeletalMesh))
		{
			return FString::Printf(TEXT("%s cannot be used with skeletal meshes"), *Material->GetPathName());
		}
		return {};
	}

	static void ReportDefaultMaterials(const UMeshComponent& Subject, const bool bSkeletal, FRenderProbeItemResult& OutItemResult)
	{
		for (int32 SlotIndex = 0; SlotIndex < Subject.GetNumMaterials(); ++SlotIndex)
		{
			if (TOptional<FString> Reason = FindDefaultMaterialReason(Subject.GetMaterial(SlotIndex), bSkeletal))
			{
				OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::DefaultMaterial, LexToString(SlotIndex), Reason.GetValue()));
			}
		}
	}

	static bool ReportStillCompiling(UMaterialInterface* Material, const FString& SlotKey, const TSet<const FMaterialResource*>& StillCompiling,
		FRenderProbeItemResult& OutItemResult)
	{
		const FMaterialResource* Resource = RenderProbeMaterialStats::FindResource(Material);
		if (!Resource || !StillCompiling.Contains(Resource))
		{
			return false;
		}
		OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::Timeout, SlotKey,
			FString::Printf(TEXT("%s was still compiling when the wait limit passed; the subject was not captured"), *Material->GetPathName())));
		return true;
	}

	static bool ReportStillCompiling(const TArray<UMaterialInterface*>& SlotMaterials, const TArray<UMaterialInterface*>& NiagaraMaterials,
		const TSet<const FMaterialResource*>& StillCompiling, FRenderProbeItemResult& OutItemResult)
	{
		bool bAnyStillCompiling = false;
		for (int32 SlotIndex = 0; SlotIndex < SlotMaterials.Num(); ++SlotIndex)
		{
			bAnyStillCompiling |= ReportStillCompiling(SlotMaterials[SlotIndex], LexToString(SlotIndex), StillCompiling, OutItemResult);
		}
		for (UMaterialInterface* Material : NiagaraMaterials)
		{
			bAnyStillCompiling |= ReportStillCompiling(Material, FString(), StillCompiling, OutItemResult);
		}
		return bAnyStillCompiling;
	}

	static void ReportNiagaraUnavailable(const ERenderProbeNiagaraUnavailable Unavailable, const TArray<FString>& EnvironmentNames, FRenderProbeResult& OutResult)
	{
		if (EnvironmentNames.IsEmpty())
		{
			return;
		}
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::NiagaraUnavailable, FString(),
			FString::Printf(TEXT("%s; these environment Niagara components were captured without being simulated: %s"),
				RenderProbeNiagaraSetup::Describe(Unavailable), *FString::Join(EnvironmentNames, ListSeparator))));
	}

	static void ReportInactiveEnvironmentNiagara(const TSet<FString>& InactiveNames, FRenderProbeResult& OutResult)
	{
		if (InactiveNames.IsEmpty())
		{
			return;
		}
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::Timeout, FString(),
			FString::Printf(TEXT("environment Niagara components were still not active when the wait limit passed; subjects were captured without them: %s"),
				*FString::Join(InactiveNames.Array(), ListSeparator))));
	}

	static void WaitForSceneMaterials(const TArray<UMaterialInterface*>& SceneMaterials, const double WaitDeadline, FRenderProbeResult& OutResult)
	{
		TArray<FMaterialResource*> Resources;
		for (UMaterialInterface* Material : SceneMaterials)
		{
			AddResource(Material, Resources);
		}
		const TSet<const FMaterialResource*> StillCompiling = RenderProbeCompilationWait::WaitForMaterials(Resources, WaitDeadline);
		if (StillCompiling.IsEmpty())
		{
			return;
		}

		TArray<FString> StillCompilingPaths;
		for (UMaterialInterface* Material : SceneMaterials)
		{
			const FMaterialResource* Resource = RenderProbeMaterialStats::FindResource(Material);
			if (Resource && StillCompiling.Contains(Resource))
			{
				StillCompilingPaths.Add(Material->GetPathName());
			}
		}
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::Timeout, FString(),
			FString::Printf(TEXT("scene materials were still compiling when the wait limit passed; the scene was captured as it was: %s"),
				*FString::Join(StillCompilingPaths, ListSeparator))));
	}
}

struct URenderProbeRunner::FItemPlan
{
	const FRenderProbeItem* Item = nullptr;
	TArray<RenderProbeRunnerLocal::FSlotMaterial> Slots;
	UObject* Mesh = nullptr;
	TArray<UMaterialInterface*> RenderMaterials;
	UNiagaraSystem* Niagara = nullptr;
	TArray<FRenderProbeNiagaraParameterValue> NiagaraParameters;
	TOptional<FBox> NiagaraBounds;
	TArray<UMaterialInterface*> NiagaraMaterials;

	bool CanCapture() const
	{
		const bool bMeshReady = Item->Mesh.IsEmpty() || Mesh;
		const bool bNiagaraReady = Item->Niagara.IsEmpty() || Niagara;
		return bMeshReady && bNiagaraReady && (Mesh || Niagara);
	}
};

FRenderProbeResult URenderProbeRunner::Run(const FRenderProbeJob& Job)
{
	FRenderProbeResult Result;
	Result.Diagnostics = RenderProbeJobValidation::Validate(Job);
	if (!Result.Diagnostics.IsEmpty())
	{
		return Finish(Job.OutputDir, MoveTemp(Result));
	}

	const FRenderProbeProfileSettings* Settings = ResolveProfileSettings(Job, Result);
	const FRenderProbeStageAssets StageAssets = Settings ? ResolveStageAssets(*Settings, Result) : FRenderProbeStageAssets();

	TArray<FItemPlan> Plans;
	for (const FRenderProbeItem& Item : Job.Items)
	{
		FRenderProbeItemResult& ItemResult = Result.Items.AddDefaulted_GetRef();
		ItemResult.Name = Item.Name;
		Plans.Add(PlanItem(Item, ItemResult));
	}

	TArray<FMaterialResource*> Resources;
	for (const FItemPlan& Plan : Plans)
	{
		for (const RenderProbeRunnerLocal::FSlotMaterial& Slot : Plan.Slots)
		{
			RenderProbeRunnerLocal::AddResource(Slot.Material, Resources);
		}
		for (UMaterialInterface* Material : Plan.RenderMaterials)
		{
			RenderProbeRunnerLocal::AddResource(Material, Resources);
		}
		for (UMaterialInterface* Material : Plan.NiagaraMaterials)
		{
			RenderProbeRunnerLocal::AddResource(Material, Resources);
		}
	}
	const double WaitDeadline = FPlatformTime::Seconds() + Job.WaitTimeoutSeconds;
	const TSet<const FMaterialResource*> StillCompiling = RenderProbeCompilationWait::WaitForMaterials(Resources, WaitDeadline);

	TMap<FString, FString> RepeatPathsByCapture;
	if (Settings)
	{
		CaptureItems(Job, *Settings, StageAssets, Plans, StillCompiling, WaitDeadline, RepeatPathsByCapture, Result);
	}
	RenderProbeRunnerLocal::CompareCaptures(Job, RepeatPathsByCapture, Result);
	RenderProbeRunnerLocal::DeleteRepeatCaptures(RepeatPathsByCapture);

	const bool bAnyStats = Algo::AnyOf(Job.Items, [](const FRenderProbeItem& Item) { return Item.bStats; });
	if (bAnyStats && !FApp::CanEverRender())
	{
		RenderProbeRunnerLocal::ReportRenderingUnavailable(FString::Printf(
			TEXT("material statistics need a process that can render; this process never renders, so the engine creates no material resources. In a commandlet, add %s to the command line; a process without an RHI cannot measure statistics. No statistics were measured"),
			RenderProbeCommandLineSwitches::AllowCommandletRendering), Result);
		return Finish(Job.OutputDir, MoveTemp(Result));
	}

	for (int32 PlanIndex = 0; PlanIndex < Plans.Num(); ++PlanIndex)
	{
		const FItemPlan& Plan = Plans[PlanIndex];
		if (!Plan.Item->bStats)
		{
			continue;
		}
		for (const RenderProbeRunnerLocal::FSlotMaterial& Slot : Plan.Slots)
		{
			RenderProbeMaterialStats::Measure(Slot.Material, Slot.Key, StillCompiling, Result.Items[PlanIndex]);
		}
	}

	return Finish(Job.OutputDir, MoveTemp(Result));
}

FRenderProbeResult URenderProbeRunner::RunJson(const FString& JobJson)
{
	TValueOrError<FRenderProbeJob, FRenderProbeResult> Job = ReadJobJson(JobJson);
	return Job.HasValue() ? Run(Job.GetValue()) : Job.StealError();
}

FRenderProbeResult URenderProbeRunner::RunJobFile(const FString& JobFilePath)
{
	TValueOrError<FRenderProbeJob, FRenderProbeResult> Job = ReadJobFile(JobFilePath);
	return Job.HasValue() ? Run(Job.GetValue()) : Job.StealError();
}

TValueOrError<FRenderProbeJob, FRenderProbeResult> URenderProbeRunner::ReadJobJson(const FString& JobJson)
{
	FRenderProbeJob Job;
	FString Error;
	if (!RenderProbeJson::JobFromJsonString(JobJson, Job, Error))
	{
		return MakeError(InvalidJobResult(MoveTemp(Error)));
	}
	return MakeValue(MoveTemp(Job));
}

TValueOrError<FRenderProbeJob, FRenderProbeResult> URenderProbeRunner::ReadJobFile(const FString& JobFilePath)
{
	FString JobJson;
	if (!FFileHelper::LoadFileToString(JobJson, *JobFilePath))
	{
		return MakeError(InvalidJobResult(FString::Printf(TEXT("cannot read job file '%s'"), *JobFilePath)));
	}
	return ReadJobJson(JobJson);
}

UObject* URenderProbeRunner::LoadAsset(const FString& Path)
{
	const FSoftObjectPath SoftPath(RenderProbeRunnerLocal::ToObjectPath(Path));
	if (SoftPath.IsNull())
	{
		return nullptr;
	}

	UObject* Asset = SoftPath.ResolveObject();
	if (!Asset && FPackageName::DoesPackageExist(SoftPath.GetLongPackageName()))
	{
		Asset = SoftPath.TryLoad();
	}
	if (Asset)
	{
		LoadedAssets.Add(Asset);
	}
	return Asset;
}

const FRenderProbeProfileSettings* URenderProbeRunner::ResolveProfileSettings(const FRenderProbeJob& Job, FRenderProbeResult& OutResult)
{
	if (Job.Profile.Settings.IsSet())
	{
		return &Job.Profile.Settings.GetValue();
	}

	const URenderProbeProfile* Profile = Cast<URenderProbeProfile>(LoadAsset(Job.Profile.Asset));
	if (!Profile)
	{
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::MissingAsset, FString(),
			FString::Printf(TEXT("profile asset '%s' does not exist or is not a RenderProbeProfile"), *Job.Profile.Asset)));
		return nullptr;
	}
	return &Profile->Settings;
}

template <typename AssetType>
AssetType* URenderProbeRunner::LoadProfileAsset(const FSoftObjectPath& Path, const TCHAR* What, FRenderProbeResult& OutResult)
{
	AssetType* Asset = Path.IsNull() ? nullptr : Cast<AssetType>(LoadAsset(Path.ToString()));
	if (!Asset)
	{
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::MissingAsset, FString(),
			FString::Printf(TEXT("%s '%s' does not exist or is not a %s"), What, *Path.ToString(), *AssetType::StaticClass()->GetName())));
	}
	return Asset;
}

FRenderProbeStageAssets URenderProbeRunner::ResolveStageAssets(const FRenderProbeProfileSettings& Settings, FRenderProbeResult& OutResult)
{
	FRenderProbeStageAssets Assets;
	const FRenderProbeRigSettings& Rig = Settings.Rig;
	if (Rig.bEnabled && Rig.SkyLight.bEnabled && !Rig.SkyLight.Cubemap.IsNull())
	{
		Assets.SkyCubemap = LoadProfileAsset<UTextureCube>(Rig.SkyLight.Cubemap.ToSoftObjectPath(), TEXT("sky light cubemap"), OutResult);
	}
	if (Rig.bEnabled && Rig.Floor.bEnabled)
	{
		Assets.FloorMesh = LoadProfileAsset<UStaticMesh>(Rig.Floor.Mesh.ToSoftObjectPath(), TEXT("floor mesh"), OutResult);
		if (!Rig.Floor.Material.IsNull())
		{
			Assets.FloorMaterial = LoadProfileAsset<UMaterialInterface>(Rig.Floor.Material.ToSoftObjectPath(), TEXT("floor material"), OutResult);
		}
	}

	for (const FRenderProbeEnvironmentLevel& Level : Settings.EnvironmentLevels)
	{
		UWorld* LevelWorld = LoadProfileAsset<UWorld>(Level.Level.ToSoftObjectPath(), TEXT("environment level"), OutResult);
		if (!LevelWorld)
		{
			continue;
		}
		if (LevelWorld->IsPartitionedWorld())
		{
			OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::UnsupportedLevel, FString(),
				FString::Printf(TEXT("environment level '%s' is a world partition map"), *LevelWorld->GetPathName())));
			continue;
		}
		Assets.Levels.Add({ LevelWorld, Level.Placement });
	}
	return Assets;
}

void URenderProbeRunner::CaptureItems(const FRenderProbeJob& Job, const FRenderProbeProfileSettings& Settings, const FRenderProbeStageAssets& Assets,
	const TArray<FItemPlan>& Plans, const TSet<const FMaterialResource*>& StillCompiling, const double WaitDeadline, TMap<FString, FString>& OutRepeatPathsByCapture,
	FRenderProbeResult& OutResult)
{
	const bool bAnyCapture = Algo::AnyOf(Plans, [](const FItemPlan& Plan) { return Plan.CanCapture(); });
	if (!bAnyCapture || Job.Cameras.IsEmpty())
	{
		return;
	}
	if (!RenderProbeRunnerLocal::CanRenderInThisProcess())
	{
		RenderProbeRunnerLocal::ReportRenderingUnavailable(FString::Printf(TEXT("this commandlet cannot render; add %s to the command line. No subject was captured"),
			RenderProbeCommandLineSwitches::AllowCommandletRendering), OutResult);
		return;
	}

	FRenderProbeStage Stage(Settings, Assets, Job.Resolution, Job.Timeline.SimulationStepSeconds);
	if (!Stage.HasRenderScene())
	{
		RenderProbeRunnerLocal::ReportRenderingUnavailable(
			TEXT("the preview world has no render scene (the process runs without an RHI or is not a client). No subject was captured"), OutResult);
		return;
	}
	for (const FString& FailedLevel : Stage.StreamLevels(Assets.Levels))
	{
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::MissingAsset, FString(),
			FString::Printf(TEXT("environment level '%s' could not be streamed"), *FailedLevel)));
	}
	RenderProbeRunnerLocal::WaitForSceneMaterials(Stage.CollectSceneMaterials(), WaitDeadline, OutResult);
	if (!RenderProbeCompilationWait::WaitForAllAssets(WaitDeadline))
	{
		OutResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::Timeout, FString(),
			TEXT("assets were still compiling when the wait limit passed before the sky light capture; the rig and environment levels were captured as they were")));
	}
	Stage.UpdateEnvironmentCaptures();
	const TOptional<ERenderProbeNiagaraUnavailable> NiagaraUnavailable = Stage.GetNiagaraUnavailable();
	if (NiagaraUnavailable.IsSet())
	{
		RenderProbeRunnerLocal::ReportNiagaraUnavailable(NiagaraUnavailable.GetValue(), Stage.GetEnvironmentNiagaraNames(), OutResult);
	}

	const TArray<double> Times = RenderProbeTimeline::GetTimes(Job.Timeline);
	const TSet<FString> ComparedItemNames = RenderProbeRunnerLocal::CollectComparedItemNames(Job);
	TSet<FString> InactiveEnvironmentNiagara;
	for (int32 PlanIndex = 0; PlanIndex < Plans.Num(); ++PlanIndex)
	{
		const FItemPlan& Plan = Plans[PlanIndex];
		if (!Plan.CanCapture())
		{
			continue;
		}
		const bool bCompared = ComparedItemNames.Contains(Plan.Item->Name);
		FRenderProbeItemResult& ItemResult = OutResult.Items[PlanIndex];
		if (Plan.Niagara && NiagaraUnavailable.IsSet())
		{
			ItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::NiagaraUnavailable, FString(),
				FString::Printf(TEXT("%s; the subject was not captured"), RenderProbeNiagaraSetup::Describe(NiagaraUnavailable.GetValue()))));
			continue;
		}
		if (RenderProbeRunnerLocal::ReportStillCompiling(Plan.RenderMaterials, Plan.NiagaraMaterials, StillCompiling, ItemResult))
		{
			continue;
		}
		if (Plan.Niagara && !RenderProbeCompilationWait::WaitForNiagaraSystem(*Plan.Niagara, WaitDeadline))
		{
			ItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::Timeout, FString(),
				FString::Printf(TEXT("%s was still compiling when the wait limit passed; the subject was not captured"), *Plan.Niagara->GetPathName())));
			continue;
		}

		FRenderProbeSubjectSource Source;
		Source.Mesh = Plan.Mesh;
		Source.SlotMaterials = Plan.RenderMaterials;
		Source.Niagara = Plan.Niagara;
		Source.NiagaraParameters = Plan.NiagaraParameters;
		Source.NiagaraBounds = Plan.NiagaraBounds;
		Source.Visibility = Plan.Item->NiagaraVisibility;
		Source.Transform = Plan.Item->Transform;
		const FRenderProbeSubject Subject = Stage.PlaceSubject(Source);
		if (Subject.Mesh)
		{
			RenderProbeRunnerLocal::ReportDefaultMaterials(*Subject.Mesh, Plan.Mesh->IsA<USkeletalMesh>(), ItemResult);
		}
		Stage.BeginTimeline();
		const TArray<const UNiagaraComponent*> Inactive = Stage.WaitForNiagaraActivation(WaitDeadline);
		bool bSubjectInactive = false;
		for (const UNiagaraComponent* Component : Inactive)
		{
			if (Component == Subject.Niagara)
			{
				bSubjectInactive = true;
			}
			else
			{
				InactiveEnvironmentNiagara.Add(Component->GetPathName());
			}
		}
		if (bSubjectInactive)
		{
			ItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::Timeout, FString(),
				FString::Printf(TEXT("%s was still not active when the wait limit passed; the subject was not captured"), *Plan.Niagara->GetPathName())));
			Stage.RemoveSubject(Subject);
			continue;
		}

		RenderProbeRunnerLocal::CaptureSubjectTimeline(Stage, Subject, Job, Plan.Item->Name, Times, bCompared, OutRepeatPathsByCapture, ItemResult);
		RenderProbeRunnerLocal::WriteItemSheets(Job, Plan.Item->Name, Times.Num(), ItemResult);
		Stage.RemoveSubject(Subject);
	}
	RenderProbeRunnerLocal::ReportInactiveEnvironmentNiagara(InactiveEnvironmentNiagara, OutResult);
}

URenderProbeRunner::FItemPlan URenderProbeRunner::PlanItem(const FRenderProbeItem& Item, FRenderProbeItemResult& OutItemResult)
{
	FItemPlan Plan;
	Plan.Item = &Item;

	if (!Item.Niagara.IsEmpty())
	{
		PlanNiagara(Item, Plan, OutItemResult);
	}

	if (Item.Mesh.IsEmpty())
	{
		PlanLabeledMaterials(Item, Plan, OutItemResult);
		return Plan;
	}

	UObject* Mesh = LoadAsset(Item.Mesh);
	if (!Mesh)
	{
		OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::MissingAsset, FString(),
			FString::Printf(TEXT("mesh '%s' does not exist"), *Item.Mesh)));
		return Plan;
	}
	PlanMeshSlots(Item, *Mesh, Plan, OutItemResult);
	return Plan;
}

void URenderProbeRunner::PlanNiagara(const FRenderProbeItem& Item, FItemPlan& OutPlan, FRenderProbeItemResult& OutItemResult)
{
	UObject* Asset = LoadAsset(Item.Niagara);
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	if (!System)
	{
		const FString Detail = Asset
			? FString::Printf(TEXT("'%s' is not a Niagara system"), *Item.Niagara)
			: FString::Printf(TEXT("Niagara system '%s' does not exist"), *Item.Niagara);
		OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::MissingAsset, FString(), Detail));
		return;
	}

	TValueOrError<TArray<FRenderProbeNiagaraParameterValue>, FRenderProbeDiagnostic> Parameters = RenderProbeNiagaraParameters::Resolve(
		*System, *Item.NiagaraParameters.JsonObject, [this](const FString& Path) { return LoadAsset(Path); });
	if (Parameters.HasError())
	{
		OutItemResult.Diagnostics.Add(Parameters.StealError());
		return;
	}

	OutPlan.Niagara = System;
	OutPlan.NiagaraParameters = Parameters.StealValue();
	OutPlan.NiagaraBounds = RenderProbeNiagaraSetup::ChooseFitBounds(RenderProbeNiagaraSetup::ReadBoundsSources(Item.NiagaraBounds, *System));
	OutPlan.NiagaraMaterials = RenderProbeNiagaraSetup::CollectMaterials(*System);
}

void URenderProbeRunner::PlanMeshSlots(const FRenderProbeItem& Item, UObject& Mesh, FItemPlan& OutPlan, FRenderProbeItemResult& OutItemResult)
{
	TArray<FName> SlotNames;
	TArray<UMaterialInterface*> SlotMaterials;
	if (const UStaticMesh* StaticMesh = Cast<const UStaticMesh>(&Mesh))
	{
		for (const FStaticMaterial& StaticMaterial : StaticMesh->GetStaticMaterials())
		{
			SlotNames.Add(StaticMaterial.MaterialSlotName);
			SlotMaterials.Add(StaticMaterial.MaterialInterface.Get());
		}
	}
	else if (const USkeletalMesh* SkeletalMesh = Cast<const USkeletalMesh>(&Mesh))
	{
		for (const FSkeletalMaterial& SkeletalMaterial : SkeletalMesh->GetMaterials())
		{
			SlotNames.Add(SkeletalMaterial.MaterialSlotName);
			SlotMaterials.Add(SkeletalMaterial.MaterialInterface.Get());
		}
	}
	else
	{
		OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::MissingAsset, FString(),
			FString::Printf(TEXT("'%s' is not a static or skeletal mesh"), *Item.Mesh)));
		return;
	}

	TArray<UMaterialInterface*> RenderMaterials = SlotMaterials;
	TArray<bool> SlotUsable;
	SlotUsable.Init(true, SlotMaterials.Num());
	for (const TPair<FString, FString>& Override : Item.Materials)
	{
		const int32 SlotIndex = RenderProbeRunnerLocal::FindSlotIndex(Override.Key, SlotNames);
		if (SlotIndex == INDEX_NONE)
		{
			OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::InvalidJob, Override.Key,
				FString::Printf(TEXT("material key '%s' matches no slot index or slot name of mesh '%s'"), *Override.Key, *Item.Mesh)));
			continue;
		}

		UMaterialInterface* Material = LoadMaterial(Override.Key, Override.Value, OutItemResult);
		SlotMaterials[SlotIndex] = Material;
		SlotUsable[SlotIndex] = Material != nullptr;
		if (Material)
		{
			RenderMaterials[SlotIndex] = Material;
		}
	}

	if (Mesh.IsA<USkeletalMesh>())
	{
		for (UMaterialInterface* Material : RenderMaterials)
		{
			if (Material)
			{
				Material->CheckMaterialUsage(MATUSAGE_SkeletalMesh);
			}
		}
	}
	OutPlan.Mesh = &Mesh;
	OutPlan.RenderMaterials = MoveTemp(RenderMaterials);

	for (int32 SlotIndex = 0; SlotIndex < SlotMaterials.Num(); ++SlotIndex)
	{
		if (SlotUsable[SlotIndex])
		{
			OutPlan.Slots.Add({ LexToString(SlotIndex), SlotMaterials[SlotIndex] });
		}
	}
}

void URenderProbeRunner::PlanLabeledMaterials(const FRenderProbeItem& Item, FItemPlan& OutPlan, FRenderProbeItemResult& OutItemResult)
{
	for (const TPair<FString, FString>& Labeled : Item.Materials)
	{
		if (UMaterialInterface* Material = LoadMaterial(Labeled.Key, Labeled.Value, OutItemResult))
		{
			OutPlan.Slots.Add({ Labeled.Key, Material });
		}
	}
}

UMaterialInterface* URenderProbeRunner::LoadMaterial(const FString& SlotKey, const FString& Path, FRenderProbeItemResult& OutItemResult)
{
	UObject* Asset = LoadAsset(Path);
	UMaterialInterface* Material = Cast<UMaterialInterface>(Asset);
	if (!Material)
	{
		const FString Detail = Asset
			? FString::Printf(TEXT("'%s' is not a material"), *Path)
			: FString::Printf(TEXT("material '%s' does not exist"), *Path);
		OutItemResult.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::MissingAsset, SlotKey, Detail));
	}
	return Material;
}

FRenderProbeResult URenderProbeRunner::InvalidJobResult(FString Detail)
{
	FRenderProbeResult Result;
	Result.Diagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::InvalidJob, FString(), MoveTemp(Detail)));
	return Finish(FString(), MoveTemp(Result));
}

FRenderProbeResult URenderProbeRunner::Finish(const FString& OutputDir, FRenderProbeResult Result)
{
	Result.bOk = !RenderProbeRunnerLocal::HasAnyDiagnostic(Result) && RenderProbeRunnerLocal::AreAllComparisonsSimilar(Result);

	if (!OutputDir.IsEmpty())
	{
		const FString ResultPath = RenderProbeOutputPaths::ResultPath(OutputDir);
		IFileManager::Get().MakeDirectory(*OutputDir, true);
		if (!FFileHelper::SaveStringToFile(RenderProbeJson::ResultToJsonString(Result), *ResultPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			Result.Diagnostics.Add(FRenderProbeDiagnostic::MakeOutputFailed(ResultPath, RenderProbeRunnerLocal::WriteResultStep));
			Result.bOk = false;
		}
	}
	return Result;
}
