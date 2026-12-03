// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Algo/AnyOf.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "RenderProbeDiagnostic.h"
#include "RenderProbeJob.h"
#include "RenderProbeOutputPaths.h"
#include "RenderProbeProfileSettings.h"
#include "RenderProbeResult.h"
#include "RenderProbeRunner.h"
#include "Tests/Support/RenderProbeTestFloor.h"
#include "Tests/Support/RenderProbeTestMaterials.h"
#include "Tests/Support/RenderProbeTestOutputDir.h"
#include "Tests/Support/RenderProbeTestRhi.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeCaptureTests
{

static constexpr const TCHAR* CubeMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
static constexpr const TCHAR* SubjectName = TEXT("cube");
static constexpr const TCHAR* CameraName = TEXT("front");
static constexpr const TCHAR* FirstSlotKey = TEXT("0");
static constexpr const TCHAR* WritePngStep = TEXT("writing the PNG");
static constexpr const TCHAR* MaterialCompileFailureLog = TEXT("Failed to compile Material");
static constexpr const TCHAR* MissingTextureLog = TEXT("Missing input texture");
static constexpr int32 IgnoreAnyOccurrences = -1;
static constexpr int32 SmallResolutionX = 64;
static constexpr int32 SmallResolutionY = 48;
static constexpr float CameraPitch = -20.f;
static constexpr float LightPitch = -30.f;
static constexpr float FirstLightYaw = 0.f;
static constexpr float SecondLightYaw = 90.f;
static constexpr double EarlierTimeSeconds = 0.25;
static constexpr double LaterTimeSeconds = 0.5;
/** Looks straight down at the floor far enough from the cube at the origin that only the floor is in view. */
static constexpr double FloorCameraX = 600.0;
static constexpr double FloorCameraZ = 200.0;
static constexpr float StraightDownPitch = -90.f;
static constexpr int32 MinDominantChannelLead = 64;
static constexpr int32 OnlyTimeIndex = 0;
static constexpr int32 SingleTimeCount = 1;

static void SetSingleTime(FRenderProbeJob& Job, const double TimeSeconds)
{
	Job.Timeline.StartSeconds = TimeSeconds;
	Job.Timeline.EndSeconds = TimeSeconds;
}

static FRenderProbeJob MakeCubeJob(const FString& OutputDir, const UMaterialInterface* Material)
{
	FRenderProbeJob Job;
	Job.Profile.Settings.Emplace();
	Job.OutputDir = OutputDir;
	Job.Resolution = FIntPoint(SmallResolutionX, SmallResolutionY);

	FRenderProbeCamera& Camera = Job.Cameras.AddDefaulted_GetRef();
	Camera.Name = CameraName;
	Camera.Pitch = CameraPitch;

	FRenderProbeItem& Item = Job.Items.AddDefaulted_GetRef();
	Item.Name = SubjectName;
	Item.Mesh = CubeMeshPath;
	if (Material)
	{
		Item.Materials.Add(FirstSlotKey, Material->GetPathName());
	}
	return Job;
}

static FRenderProbeResult RunJob(const FRenderProbeJob& Job)
{
	const TStrongObjectPtr<URenderProbeRunner> Runner(NewObject<URenderProbeRunner>());
	return Runner->Run(Job);
}

static const FString* FindCapture(const FRenderProbeResult& Result)
{
	if (Result.Items.Num() != 1)
	{
		return nullptr;
	}
	const FRenderProbeCapture* Capture = Result.Items[0].Captures.FindByPredicate([](const FRenderProbeCapture& Candidate)
	{
		return Candidate.Camera == CameraName;
	});
	return Capture ? &Capture->Image : nullptr;
}

static bool HaveSamePixels(const FImage& A, const FImage& B)
{
	return A.SizeX == B.SizeX && A.SizeY == B.SizeY && A.Format == B.Format && A.RawData == B.RawData;
}

static bool LoadCaptures(const FRenderProbeResult& First, const FRenderProbeResult& Second, FImage& OutFirst, FImage& OutSecond)
{
	const FString* FirstPath = FindCapture(First);
	const FString* SecondPath = FindCapture(Second);
	return FirstPath && SecondPath && FImageUtils::LoadImage(**FirstPath, OutFirst) && FImageUtils::LoadImage(**SecondPath, OutSecond);
}

static FRenderProbeJob MakeFloorViewJob(const FString& OutputDir, const UMaterialInterface& FloorMaterial)
{
	FRenderProbeJob Job = MakeCubeJob(OutputDir, nullptr);
	FRenderProbeRigSettings& Rig = Job.Profile.Settings->Rig;
	RenderProbeTestFloor::PlacePlaneUnderCube(Rig);
	Rig.Floor.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(FloorMaterial.GetPathName()));

	FRenderProbeCamera& Camera = Job.Cameras[0];
	Camera.Mode = ERenderProbeCameraMode::Explicit;
	Camera.Location = FVector(FloorCameraX, 0.0, FloorCameraZ);
	Camera.Rotation = FRotator(StraightDownPitch, 0.f, 0.f);
	return Job;
}

TEST_CLASS(RenderProbeCapture, "RenderProbe.Integration.Capture")
{
	FRenderProbeTestOutputDir FirstOutputDir;
	FRenderProbeTestOutputDir SecondOutputDir;

	TEST_METHOD(WritesPngAtJobResolution)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}

		const TStrongObjectPtr<UMaterial> White(RenderProbeTestMaterials::CreateConstantColorMaterial(FLinearColor::White));

		const FRenderProbeResult Result = RunJob(MakeCubeJob(FirstOutputDir.Get(), White.Get()));

		ASSERT_THAT(AreEqual(1, Result.Items.Num()));
		ASSERT_THAT(IsTrue(Result.Items[0].Diagnostics.IsEmpty()));
		const FString* CapturePath = FindCapture(Result);
		ASSERT_THAT(IsNotNull(CapturePath));
		FImage Image;
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(**CapturePath, Image)));
		ASSERT_THAT(AreEqual(SmallResolutionX, Image.SizeX));
		ASSERT_THAT(AreEqual(SmallResolutionY, Image.SizeY));
	}

	TEST_METHOD(UnwritableCapturePathReportsOutputFailedWithoutImage)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		const FString CapturePath = RenderProbeOutputPaths::CapturePath(FirstOutputDir.Get(), SubjectName, CameraName, OnlyTimeIndex, SingleTimeCount);
		ASSERT_THAT(IsTrue(IFileManager::Get().MakeDirectory(*CapturePath, true)));

		const FRenderProbeResult Result = RunJob(MakeCubeJob(FirstOutputDir.Get(), nullptr));

		ASSERT_THAT(IsFalse(Result.bOk));
		ASSERT_THAT(AreEqual(1, Result.Items.Num()));
		ASSERT_THAT(IsNull(FindCapture(Result)));
		const bool bReportedOutputFailed = Algo::AnyOf(Result.Items[0].Diagnostics, [&CapturePath](const FRenderProbeDiagnostic& Diagnostic)
		{
			return Diagnostic.Kind == ERenderProbeDiagnosticKind::OutputFailed
				&& Diagnostic.Detail.Contains(WritePngStep, ESearchCase::CaseSensitive)
				&& Diagnostic.Detail.Contains(CapturePath, ESearchCase::CaseSensitive);
		});
		ASSERT_THAT(IsTrue(bReportedOutputFailed));
	}

	TEST_METHOD(SameJobTwiceWritesSamePixelsWithTimeDrivenMaterial)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		const TStrongObjectPtr<UMaterial> TimeColor(RenderProbeTestMaterials::CreateTimeColorMaterial());

		const FRenderProbeResult First = RunJob(MakeCubeJob(FirstOutputDir.Get(), TimeColor.Get()));
		const FRenderProbeResult Second = RunJob(MakeCubeJob(SecondOutputDir.Get(), TimeColor.Get()));

		const FString* FirstPath = FindCapture(First);
		const FString* SecondPath = FindCapture(Second);
		ASSERT_THAT(IsNotNull(FirstPath));
		ASSERT_THAT(IsNotNull(SecondPath));
		FImage FirstImage;
		FImage SecondImage;
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(**FirstPath, FirstImage)));
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(**SecondPath, SecondImage)));
		ASSERT_THAT(IsTrue(HaveSamePixels(FirstImage, SecondImage)));
	}

	TEST_METHOD(DifferentJobTimesWriteDifferentPixelsWithTimeDrivenMaterial)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		const TStrongObjectPtr<UMaterial> TimeColor(RenderProbeTestMaterials::CreateTimeColorMaterial());

		FRenderProbeJob EarlierJob = MakeCubeJob(FirstOutputDir.Get(), TimeColor.Get());
		SetSingleTime(EarlierJob, EarlierTimeSeconds);
		FRenderProbeJob LaterJob = MakeCubeJob(SecondOutputDir.Get(), TimeColor.Get());
		SetSingleTime(LaterJob, LaterTimeSeconds);

		FImage EarlierImage;
		FImage LaterImage;
		ASSERT_THAT(IsTrue(LoadCaptures(RunJob(EarlierJob), RunJob(LaterJob), EarlierImage, LaterImage)));
		ASSERT_THAT(IsFalse(HaveSamePixels(EarlierImage, LaterImage)));
	}

	TEST_METHOD(SameNonzeroJobTimeWritesSamePixelsWithTimeDrivenMaterial)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		const TStrongObjectPtr<UMaterial> TimeColor(RenderProbeTestMaterials::CreateTimeColorMaterial());

		FRenderProbeJob FirstJob = MakeCubeJob(FirstOutputDir.Get(), TimeColor.Get());
		SetSingleTime(FirstJob, LaterTimeSeconds);
		FRenderProbeJob SecondJob = MakeCubeJob(SecondOutputDir.Get(), TimeColor.Get());
		SetSingleTime(SecondJob, LaterTimeSeconds);

		FImage FirstImage;
		FImage SecondImage;
		ASSERT_THAT(IsTrue(LoadCaptures(RunJob(FirstJob), RunJob(SecondJob), FirstImage, SecondImage)));
		ASSERT_THAT(IsTrue(HaveSamePixels(FirstImage, SecondImage)));
	}

	TEST_METHOD(FreshFloorMaterialIsCompiledBeforeFirstCapture)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		const TStrongObjectPtr<UMaterial> FloorMaterial(RenderProbeTestMaterials::CreateConstantColorMaterial(FLinearColor::Green));

		const FRenderProbeResult Result = RunJob(MakeFloorViewJob(FirstOutputDir.Get(), *FloorMaterial.Get()));

		const FString* CapturePath = FindCapture(Result);
		ASSERT_THAT(IsNotNull(CapturePath));
		FImage Image;
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(**CapturePath, Image)));
		Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		const FColor Center = Image.AsBGRA8()[Image.SizeY / 2 * Image.SizeX + Image.SizeX / 2];
		ASSERT_THAT(IsTrue(Center.G >= Center.R + MinDominantChannelLead, *Center.ToString()));
		ASSERT_THAT(IsTrue(Center.G >= Center.B + MinDominantChannelLead, *Center.ToString()));
	}

	TEST_METHOD(SkyAtmosphereLightDirectionFollowsDirectionalLightRotation)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		const TStrongObjectPtr<UMaterial> LightDirection(RenderProbeTestMaterials::CreateSkyAtmosphereLightDirectionMaterial());

		FRenderProbeJob FirstJob = MakeCubeJob(FirstOutputDir.Get(), LightDirection.Get());
		FRenderProbeRigSettings& Rig = FirstJob.Profile.Settings->Rig;
		Rig.SkyAtmosphere.bEnabled = true;
		Rig.SkyLight.bEnabled = false;
		Rig.DirectionalLight.bAtmosphereSunLight = true;
		Rig.DirectionalLight.Rotation = FRotator(LightPitch, FirstLightYaw, 0.f);

		FRenderProbeJob SecondJob = FirstJob;
		SecondJob.OutputDir = SecondOutputDir.Get();
		SecondJob.Profile.Settings->Rig.DirectionalLight.Rotation = FRotator(LightPitch, SecondLightYaw, 0.f);

		const FRenderProbeResult First = RunJob(FirstJob);
		const FRenderProbeResult Second = RunJob(SecondJob);

		const FString* FirstPath = FindCapture(First);
		const FString* SecondPath = FindCapture(Second);
		ASSERT_THAT(IsNotNull(FirstPath));
		ASSERT_THAT(IsNotNull(SecondPath));
		FImage FirstImage;
		FImage SecondImage;
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(**FirstPath, FirstImage)));
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(**SecondPath, SecondImage)));
		ASSERT_THAT(IsFalse(HaveSamePixels(FirstImage, SecondImage)));
	}

	TEST_METHOD(SlotFallingBackToEngineDefaultReportsDefaultMaterial)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		TestRunner->AddExpectedMessagePlain(MaterialCompileFailureLog, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, IgnoreAnyOccurrences);
		TestRunner->AddExpectedMessagePlain(MissingTextureLog, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, IgnoreAnyOccurrences);
		const TStrongObjectPtr<UMaterial> Broken(RenderProbeTestMaterials::CreateMaterialMissingTexture());

		const FRenderProbeResult Result = RunJob(MakeCubeJob(FirstOutputDir.Get(), Broken.Get()));

		ASSERT_THAT(IsFalse(Result.bOk));
		ASSERT_THAT(AreEqual(1, Result.Items.Num()));
		const bool bReportedDefaultMaterial = Algo::AnyOf(Result.Items[0].Diagnostics, [](const FRenderProbeDiagnostic& Diagnostic)
		{
			return Diagnostic.Kind == ERenderProbeDiagnosticKind::DefaultMaterial && Diagnostic.Slot == FirstSlotKey;
		});
		ASSERT_THAT(IsTrue(bReportedDefaultMaterial));
	}
};

}

#endif
