// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeTimeline.h"

#include "RenderProbeJob.h"

namespace RenderProbeTimeline
{
	static constexpr double RelativeMultipleTolerance = 1e-6;

	bool IsWholeMultiple(const double Value, const double Step)
	{
		const double Ratio = Value / Step;
		return FMath::Abs(Ratio - FMath::RoundToDouble(Ratio)) <= RelativeMultipleTolerance * FMath::Max(1.0, FMath::Abs(Ratio));
	}

	TArray<double> GetTimes(const FRenderProbeTimeline& Timeline)
	{
		if (Timeline.EndSeconds <= Timeline.StartSeconds)
		{
			return { Timeline.StartSeconds };
		}

		check(Timeline.StepSeconds > 0.0);
		const int32 Count = FMath::RoundToInt32((Timeline.EndSeconds - Timeline.StartSeconds) / Timeline.StepSeconds) + 1;
		TArray<double> Times;
		Times.Reserve(Count);
		for (int32 Index = 0; Index < Count - 1; ++Index)
		{
			Times.Add(Timeline.StartSeconds + Index * Timeline.StepSeconds);
		}
		Times.Add(Timeline.EndSeconds);
		return Times;
	}
}
