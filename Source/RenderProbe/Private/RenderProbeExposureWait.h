// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

enum class ERenderProbeExposureWait : uint8
{
	Flush,
	GpuIdle,
	Fence,
};

namespace RenderProbeExposureWait
{
	/** Values outside the enum's range give the default, GpuIdle. */
	ERenderProbeExposureWait FromConsoleValue(int32 Value);

	/** Reads RenderProbe.ExposureWait. */
	ERenderProbeExposureWait Get();

	const TCHAR* GetName(ERenderProbeExposureWait Wait);

	/** Returns once every render command queued before the call has run; the current wait decides how the GPU work they submitted is waited for. */
	void WaitForSubmittedRenders();
}
