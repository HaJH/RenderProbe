// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FRenderProbeTimeline;

namespace RenderProbeTimeline
{
	bool IsWholeMultiple(double Value, double Step);

	TArray<double> GetTimes(const FRenderProbeTimeline& Timeline);
}
