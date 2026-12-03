// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeExposureWait.h"

#include "RHICommandList.h"
#include "RenderingThread.h"

void RenderProbeExposureWait::WaitForSubmittedRenders()
{
	ENQUEUE_RENDER_COMMAND(RenderProbeWaitForGpuIdle)([](FRHICommandListImmediate& RHICmdList)
	{
		RHICmdList.SubmitAndBlockUntilGPUIdle();
	});
	FlushRenderingCommands();
}
