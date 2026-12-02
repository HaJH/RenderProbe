// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeExposureWait.h"

#include "DynamicRHI.h"
#include "HAL/IConsoleManager.h"
#include "RHICommandList.h"
#include "RHIResources.h"
#include "RenderingThread.h"

namespace RenderProbeExposureWaitLocal
{
	static constexpr ERenderProbeExposureWait DefaultWait = ERenderProbeExposureWait::GpuIdle;
	static constexpr const TCHAR* VariableName = TEXT("RenderProbe.ExposureWait");
	static constexpr const TCHAR* VariableHelp = TEXT(
		"How a RenderProbe capture waits between its renders, so that the exposure read back from the GPU reaches the next render. "
		"Every wait first runs the queued render commands. 0 Flush: no GPU wait. 1 GpuIdle: block until the GPU is idle. "
		"2 Fence: write a GPU fence after the render and wait for it. Other values use 1.");
	static constexpr const TCHAR* FenceName = TEXT("RenderProbeExposureWait");
	static constexpr const TCHAR* FlushName = TEXT("Flush");
	static constexpr const TCHAR* GpuIdleName = TEXT("GpuIdle");
	static constexpr const TCHAR* FenceWaitName = TEXT("Fence");

	static TAutoConsoleVariable<int32> CVarExposureWait(VariableName, static_cast<int32>(DefaultWait), VariableHelp, ECVF_Default);
}

ERenderProbeExposureWait RenderProbeExposureWait::FromConsoleValue(const int32 Value)
{
	if (Value >= static_cast<int32>(ERenderProbeExposureWait::Flush) && Value <= static_cast<int32>(ERenderProbeExposureWait::Fence))
	{
		return static_cast<ERenderProbeExposureWait>(Value);
	}
	return RenderProbeExposureWaitLocal::DefaultWait;
}

ERenderProbeExposureWait RenderProbeExposureWait::Get()
{
	return FromConsoleValue(RenderProbeExposureWaitLocal::CVarExposureWait.GetValueOnGameThread());
}

const TCHAR* RenderProbeExposureWait::GetName(const ERenderProbeExposureWait Wait)
{
	switch (Wait)
	{
	case ERenderProbeExposureWait::Flush:
		return RenderProbeExposureWaitLocal::FlushName;
	case ERenderProbeExposureWait::GpuIdle:
		return RenderProbeExposureWaitLocal::GpuIdleName;
	case ERenderProbeExposureWait::Fence:
		return RenderProbeExposureWaitLocal::FenceWaitName;
	}
	checkNoEntry();
	return nullptr;
}

void RenderProbeExposureWait::WaitForSubmittedRenders()
{
	switch (Get())
	{
	case ERenderProbeExposureWait::Flush:
		break;
	case ERenderProbeExposureWait::GpuIdle:
		ENQUEUE_RENDER_COMMAND(RenderProbeWaitForGpuIdle)([](FRHICommandListImmediate& RHICmdList)
		{
			RHICmdList.SubmitAndBlockUntilGPUIdle();
		});
		break;
	case ERenderProbeExposureWait::Fence:
		ENQUEUE_RENDER_COMMAND(RenderProbeWaitForFence)([](FRHICommandListImmediate& RHICmdList)
		{
			const FGPUFenceRHIRef Fence = RHICreateGPUFence(FName(RenderProbeExposureWaitLocal::FenceName));
			RHICmdList.WriteGPUFence(Fence);
			/** The fence can only pass on the GPU once the command list that writes it has been submitted. */
			RHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThread);
			Fence->Wait(RHICmdList, RHICmdList.GetGPUMask());
		});
		break;
	}
	FlushRenderingCommands();
}
