// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "ImageCore.h"
#include "ImageUtils.h"
#include "Math/IntPoint.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "NiagaraSystem.h"
#include "RenderProbeJob.h"
#include "RenderProbeResult.h"
#include "RenderProbeRunner.h"
#include "Tests/Support/RenderProbeTestOutputDir.h"
#include "Tests/Support/RenderProbeTestRhi.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeNiagaraCaptureTests
{

static constexpr const TCHAR* CpuSystemPath = TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst.DirectionalBurst");
static constexpr const TCHAR* GpuSystemPath = TEXT("/Niagara/DefaultAssets/Templates/Systems/AttributeReaderTrails.AttributeReaderTrails");
static constexpr const TCHAR* CubeMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
static constexpr const TCHAR* WithNiagaraName = TEXT("withNiagara");
static constexpr const TCHAR* WithoutNiagaraName = TEXT("withoutNiagara");
static constexpr const TCHAR* ExcludedName = TEXT("excluded");
static constexpr const TCHAR* AddedCompareName = TEXT("added");
static constexpr const TCHAR* ExcludedCompareName = TEXT("hidden");
static constexpr const TCHAR* CameraName = TEXT("side");
static constexpr int32 ResolutionX = 128;
static constexpr int32 ResolutionY = 96;
static constexpr double FirstMomentSeconds = 0.1;
static constexpr double LastMomentSeconds = 0.3;
static constexpr double MomentStepSeconds = 0.2;
static constexpr int32 MomentCount = 2;
static constexpr int32 CompareCount = 2;
static constexpr double CubeScale = 0.2;
static constexpr double CameraDistance = 500.0;
static constexpr double CameraHeight = 150.0;
static constexpr float CameraPitch = -15.f;

static FRenderProbeItem MakeItem(const TCHAR* Name, const TCHAR* SystemPath, const ERenderProbeNiagaraVisibility Visibility)
{
	FRenderProbeItem Item;
	Item.Name = Name;
	Item.Mesh = CubeMeshPath;
	Item.Transform.Scale = FVector(CubeScale);
	if (SystemPath)
	{
		Item.Niagara = SystemPath;
	}
	Item.NiagaraVisibility = Visibility;
	return Item;
}

static FRenderProbeCompare MakeCompare(const TCHAR* Name, const TCHAR* A, const TCHAR* B)
{
	FRenderProbeCompare Compare;
	Compare.Name = Name;
	Compare.A = A;
	Compare.B = B;
	Compare.Tolerance = ERenderProbeTolerance::Zero;
	return Compare;
}

static FRenderProbeJob MakeJob(const FString& OutputDir, const TCHAR* SystemPath)
{
	FRenderProbeJob Job;
	Job.Profile.Settings.Emplace();
	Job.Profile.Settings->Lumen.bEnabled = false;
	Job.OutputDir = OutputDir;
	Job.Resolution = FIntPoint(ResolutionX, ResolutionY);
	Job.Timeline.StartSeconds = FirstMomentSeconds;
	Job.Timeline.EndSeconds = LastMomentSeconds;
	Job.Timeline.StepSeconds = MomentStepSeconds;

	FRenderProbeCamera& Camera = Job.Cameras.AddDefaulted_GetRef();
	Camera.Name = CameraName;
	Camera.Mode = ERenderProbeCameraMode::Explicit;
	Camera.Location = FVector(-CameraDistance, 0.0, CameraHeight);
	Camera.Rotation = FRotator(CameraPitch, 0.f, 0.f);

	Job.Items.Add(MakeItem(WithNiagaraName, SystemPath, ERenderProbeNiagaraVisibility::Include));
	Job.Items.Add(MakeItem(WithoutNiagaraName, nullptr, ERenderProbeNiagaraVisibility::Include));
	Job.Items.Add(MakeItem(ExcludedName, SystemPath, ERenderProbeNiagaraVisibility::Exclude));
	Job.Compare.Add(MakeCompare(AddedCompareName, WithNiagaraName, WithoutNiagaraName));
	Job.Compare.Add(MakeCompare(ExcludedCompareName, ExcludedName, WithoutNiagaraName));
	return Job;
}

static const FRenderProbeItemResult* FindItem(const FRenderProbeResult& Result, const TCHAR* Name)
{
	return Result.Items.FindByPredicate([Name](const FRenderProbeItemResult& Item) { return Item.Name == Name; });
}

static bool HaveSamePixels(const FImage& A, const FImage& B)
{
	return A.SizeX == B.SizeX && A.SizeY == B.SizeY && A.Format == B.Format && A.RawData == B.RawData;
}

TEST_CLASS(RenderProbeNiagaraCapture, "RenderProbe.Integration.Capture")
{
	FRenderProbeTestOutputDir OutputDir;

	void CapturesSystemOverTimeline(const TCHAR* SystemPath, const bool bExpectGpuEmitters)
	{
		const UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, SystemPath);
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(AreEqual(bExpectGpuEmitters, System->HasAnyGPUEmitters()));

		const TStrongObjectPtr<URenderProbeRunner> Runner(NewObject<URenderProbeRunner>());
		const FRenderProbeResult Result = Runner->Run(MakeJob(OutputDir.Get(), SystemPath));

		const FRenderProbeItemResult* WithNiagara = FindItem(Result, WithNiagaraName);
		ASSERT_THAT(IsNotNull(WithNiagara));
		ASSERT_THAT(IsTrue(WithNiagara->Diagnostics.IsEmpty(), WithNiagara->Diagnostics.IsEmpty() ? TEXT("") : *WithNiagara->Diagnostics[0].Detail));
		ASSERT_THAT(AreEqual(MomentCount, WithNiagara->Captures.Num()));
		ASSERT_THAT(IsNotNull(WithNiagara->Sheets.Find(CameraName)));

		FImage FirstFrame;
		FImage LastFrame;
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(*WithNiagara->Captures[0].Image, FirstFrame)));
		ASSERT_THAT(IsTrue(FImageUtils::LoadImage(*WithNiagara->Captures[1].Image, LastFrame)));
		ASSERT_THAT(IsFalse(HaveSamePixels(FirstFrame, LastFrame)));

		ASSERT_THAT(AreEqual(CompareCount * MomentCount, Result.Compare.Num()));
		for (const FRenderProbeCompareResult& Compare : Result.Compare)
		{
			ASSERT_THAT(IsTrue(Compare.Similar.IsSet(), *Compare.Name));
			const bool bExpectSimilar = Compare.Name == ExcludedCompareName;
			ASSERT_THAT(AreEqual(bExpectSimilar, Compare.Similar.GetValue(), *FString::Printf(TEXT("%s at %g"), *Compare.Name, Compare.TimeSeconds)));
		}
	}

	TEST_METHOD(CpuSystemShowsAndMovesOverTimelineAndExcludeHidesIt)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		CapturesSystemOverTimeline(CpuSystemPath, false);
	}

	TEST_METHOD(GpuSystemShowsAndMovesOverTimelineAndExcludeHidesIt)
	{
		if (!RenderProbeTestRhi::CanRender(*TestRunner))
		{
			return;
		}
		CapturesSystemOverTimeline(GpuSystemPath, true);
	}
};

}

#endif
