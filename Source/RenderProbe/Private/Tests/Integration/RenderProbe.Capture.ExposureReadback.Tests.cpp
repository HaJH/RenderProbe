// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Components/MeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformTime.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Materials/MaterialInterface.h"
#include "Math/IntPoint.h"
#include "Math/Vector.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RenderProbeCompilationWait.h"
#include "RenderProbeDiagnostic.h"
#include "RenderProbeExposureSource.h"
#include "RenderProbeJob.h"
#include "RenderProbeProfileSettings.h"
#include "RenderProbeStage.h"
#include "RenderProbeTransform.h"
#include "Tests/Support/RenderProbeTestOutputDir.h"
#include "Tests/Support/RenderProbeTestRhi.h"
#include "Templates/ValueOrError.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeExposureReadbackTests
{

static constexpr const TCHAR* CubeMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
static constexpr TCHAR CaptureFileFormat[] = TEXT("capture_%d.png");
static constexpr int32 SmallResolutionX = 64;
static constexpr int32 SmallResolutionY = 48;
static constexpr double SimulationStepSeconds = 1.0 / 60.0;
static constexpr double CompilationTimeoutSeconds = 60.0;
static constexpr int32 RepeatCount = 5;
static constexpr float FullInverseExposureBlend = 1.f;
/** In front of and above the cube on the side the default fitBounds camera looks from. */
static constexpr double LightX = -200.0;
static constexpr double LightZ = 100.0;

static bool HaveSamePixels(const FImage& A, const FImage& B)
{
	return A.SizeX == B.SizeX && A.SizeY == B.SizeY && A.Format == B.Format && A.RawData == B.RawData;
}

TEST_CLASS(RenderProbeExposureReadback, "RenderProbe.Integration.Capture")
{
	FRenderProbeTestOutputDir OutputDir;

	TEST_METHOD(LocalLightBlendingTowardInverseExposureCapturesSamePixelsEveryTime)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}

		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, CubeMeshPath);
		ASSERT_THAT(IsNotNull(Cube));

		FRenderProbeProfileSettings Settings;
		Settings.Rig.bEnabled = false;
		Settings.Lumen.bEnabled = false;
		FRenderProbeStage Stage(Settings, FRenderProbeStageAssets(), FIntPoint(SmallResolutionX, SmallResolutionY), SimulationStepSeconds);
		ASSERT_THAT(IsTrue(Stage.HasRenderScene()));

		FRenderProbeSubjectSource Source;
		Source.Mesh = Cube;
		const FRenderProbeSubject Subject = Stage.PlaceSubject(Source);
		ASSERT_THAT(IsNotNull(Subject.Mesh));
		const TStrongObjectPtr<UPointLightComponent> Light(NewObject<UPointLightComponent>(GetTransientPackage()));
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetInverseExposureBlend(FullInverseExposureBlend);
		Light->SetWorldLocation(FVector(LightX, 0.0, LightZ));
		Light->RegisterComponentWithWorld(Subject.Mesh->GetWorld());
		ON_SCOPE_EXIT
		{
			Light->UnregisterComponent();
			Stage.RemoveSubject(Subject);
		};
		ASSERT_THAT(IsTrue(RenderProbeCompilationWait::WaitForAllAssets(FPlatformTime::Seconds() + CompilationTimeoutSeconds)));

		const FRenderProbeCamera Camera;
		TArray<FImage> Images;
		for (int32 RepeatIndex = 0; RepeatIndex < RepeatCount; ++RepeatIndex)
		{
			const FString FilePath = FPaths::Combine(OutputDir.Get(), FString::Printf(CaptureFileFormat, RepeatIndex));
			const TValueOrError<ERenderProbeExposureSource, FRenderProbeDiagnostic> Captured = Stage.Capture(Subject, Camera, FilePath);
			ASSERT_THAT(IsTrue(Captured.HasValue(), Captured.HasError() ? *Captured.GetError().Detail : TEXT("")));
			ASSERT_THAT(IsTrue(FImageUtils::LoadImage(*FilePath, Images.AddDefaulted_GetRef())));
		}

		for (int32 RepeatIndex = 1; RepeatIndex < RepeatCount; ++RepeatIndex)
		{
			ASSERT_THAT(IsTrue(HaveSamePixels(Images[0], Images[RepeatIndex])));
		}
	}
};

}

#endif
