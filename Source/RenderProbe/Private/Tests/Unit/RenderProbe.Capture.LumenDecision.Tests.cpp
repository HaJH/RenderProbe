// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Engine/Scene.h"
#include "RenderProbeCaptureSetup.h"
#include "RenderProbeProfileSettings.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeLumenDecisionTests
{

static constexpr int32 CaptureCountFloor = 3;
static constexpr int32 ConvergenceCaptures = 3;
static constexpr int32 CaptureCountWithConvergence = ConvergenceCaptures + 1;
static constexpr int32 CaptureCountWithoutLumen = CaptureCountFloor;
static constexpr int32 ConvergenceCapturesAtFloor = CaptureCountFloor - 1;

TEST_CLASS(RenderProbeLumenDecision, "RenderProbe.Unit.Capture")
{
	FRenderProbeProfileSettings Settings;

	BEFORE_EACH()
	{
		Settings.Lumen.ConvergenceCaptures = ConvergenceCaptures;
	}

	int32 MakeLumenCaptureCount(const int32 Convergence)
	{
		Settings.Lumen.bEnabled = true;
		Settings.Lumen.ConvergenceCaptures = Convergence;
		return RenderProbeCaptureSetup::Make(Settings).CaptureCount;
	}

	TEST_METHOD(DisabledProfileWithoutOverridesUsesNoLumen)
	{
		Settings.Lumen.bEnabled = false;

		const FRenderProbeCaptureSetup Setup = RenderProbeCaptureSetup::Make(Settings);

		ASSERT_THAT(IsFalse(Setup.bUsesLumen));
		ASSERT_THAT(AreEqual(CaptureCountWithoutLumen, Setup.CaptureCount));
		ASSERT_THAT(IsTrue(Setup.PostProcess.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::None));
		ASSERT_THAT(IsTrue(Setup.PostProcess.ReflectionMethod == EReflectionMethod::None));
	}

	TEST_METHOD(EnabledProfileWithoutOverridesUsesLumenEverywhere)
	{
		Settings.Lumen.bEnabled = true;

		const FRenderProbeCaptureSetup Setup = RenderProbeCaptureSetup::Make(Settings);

		ASSERT_THAT(IsTrue(Setup.bUsesLumen));
		ASSERT_THAT(AreEqual(CaptureCountWithConvergence, Setup.CaptureCount));
		ASSERT_THAT(IsTrue(Setup.PostProcess.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::Lumen));
		ASSERT_THAT(IsTrue(Setup.PostProcess.ReflectionMethod == EReflectionMethod::Lumen));
	}

	TEST_METHOD(LumenOverrideInPostProcessTurnsLumenOnForDisabledProfile)
	{
		Settings.Lumen.bEnabled = false;
		Settings.PostProcess.bOverride_DynamicGlobalIlluminationMethod = true;
		Settings.PostProcess.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::Lumen;

		const FRenderProbeCaptureSetup Setup = RenderProbeCaptureSetup::Make(Settings);

		ASSERT_THAT(IsTrue(Setup.bUsesLumen));
		ASSERT_THAT(AreEqual(CaptureCountWithConvergence, Setup.CaptureCount));
		ASSERT_THAT(IsTrue(Setup.PostProcess.ReflectionMethod == EReflectionMethod::Lumen));
	}

	TEST_METHOD(NonLumenOverridesInPostProcessTurnLumenOffForEnabledProfile)
	{
		Settings.Lumen.bEnabled = true;
		Settings.PostProcess.bOverride_DynamicGlobalIlluminationMethod = true;
		Settings.PostProcess.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::ScreenSpace;
		Settings.PostProcess.bOverride_ReflectionMethod = true;
		Settings.PostProcess.ReflectionMethod = EReflectionMethod::ScreenSpace;

		const FRenderProbeCaptureSetup Setup = RenderProbeCaptureSetup::Make(Settings);

		ASSERT_THAT(IsFalse(Setup.bUsesLumen));
		ASSERT_THAT(AreEqual(CaptureCountWithoutLumen, Setup.CaptureCount));
		ASSERT_THAT(IsTrue(Setup.PostProcess.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::ScreenSpace));
		ASSERT_THAT(IsTrue(Setup.PostProcess.ReflectionMethod == EReflectionMethod::ScreenSpace));
	}

	TEST_METHOD(LumenProfileWithoutConvergenceCapturesCapturesAtTheFloor)
	{
		ASSERT_THAT(AreEqual(CaptureCountFloor, MakeLumenCaptureCount(0)));
	}

	TEST_METHOD(LumenProfileWithOneConvergenceCaptureCapturesAtTheFloor)
	{
		ASSERT_THAT(AreEqual(CaptureCountFloor, MakeLumenCaptureCount(1)));
	}

	TEST_METHOD(LumenProfileWhoseConvergenceReachesTheFloorCapturesAtTheFloor)
	{
		ASSERT_THAT(AreEqual(CaptureCountFloor, MakeLumenCaptureCount(ConvergenceCapturesAtFloor)));
	}

	TEST_METHOD(LumenProfileWhoseConvergencePassesTheFloorCapturesOnceMoreThanConvergence)
	{
		ASSERT_THAT(AreEqual(CaptureCountFloor + 1, MakeLumenCaptureCount(ConvergenceCapturesAtFloor + 1)));
	}

	TEST_METHOD(LeavesTheExposureMethodUnset)
	{
		const FRenderProbeCaptureSetup Setup = RenderProbeCaptureSetup::Make(Settings);

		ASSERT_THAT(IsFalse(Setup.PostProcess.bOverride_AutoExposureMethod));
		ASSERT_THAT(IsFalse(Setup.PostProcess.bOverride_AutoExposureApplyPhysicalCameraExposure));
	}
};

}

#endif
