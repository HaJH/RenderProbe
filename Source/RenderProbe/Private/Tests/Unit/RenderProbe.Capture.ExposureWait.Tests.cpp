// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeExposureWait.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeExposureWaitTests
{

static constexpr int32 FlushValue = 0;
static constexpr int32 GpuIdleValue = 1;
static constexpr int32 FenceValue = 2;
static constexpr int32 BelowRangeValue = -1;
static constexpr int32 AboveRangeValue = 3;

TEST_CLASS(RenderProbeExposureWaitConsoleValue, "RenderProbe.Unit.Capture")
{
	TEST_METHOD(ZeroSelectsFlush)
	{
		ASSERT_THAT(IsTrue(RenderProbeExposureWait::FromConsoleValue(FlushValue) == ERenderProbeExposureWait::Flush));
	}

	TEST_METHOD(OneSelectsGpuIdle)
	{
		ASSERT_THAT(IsTrue(RenderProbeExposureWait::FromConsoleValue(GpuIdleValue) == ERenderProbeExposureWait::GpuIdle));
	}

	TEST_METHOD(TwoSelectsFence)
	{
		ASSERT_THAT(IsTrue(RenderProbeExposureWait::FromConsoleValue(FenceValue) == ERenderProbeExposureWait::Fence));
	}

	TEST_METHOD(ValueBelowRangeSelectsDefaultGpuIdle)
	{
		ASSERT_THAT(IsTrue(RenderProbeExposureWait::FromConsoleValue(BelowRangeValue) == ERenderProbeExposureWait::GpuIdle));
	}

	TEST_METHOD(ValueAboveRangeSelectsDefaultGpuIdle)
	{
		ASSERT_THAT(IsTrue(RenderProbeExposureWait::FromConsoleValue(AboveRangeValue) == ERenderProbeExposureWait::GpuIdle));
	}
};

}

#endif
