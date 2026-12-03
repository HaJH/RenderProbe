// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Algo/AnyOf.h"
#include "RenderProbeDiagnostic.h"
#include "RenderProbeJob.h"
#include "RenderProbeJobValidation.h"
#include "RenderProbeTimeline.h"

#include <limits>

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeJobTimeValidationTests
{

static constexpr const TCHAR* OutputDir = TEXT("C:/RenderProbeOut");
static constexpr const TCHAR* TimelineDetail = TEXT("timeline");
static constexpr double NegativeSeconds = -0.5;
static constexpr double PositiveSeconds = 3.25;
static constexpr double HalfSecond = 0.5;
static constexpr double QuarterSecond = 0.25;
static constexpr double OneSecond = 1.0;
static constexpr double TwoSeconds = 2.0;
static constexpr double OffGridStepSeconds = 0.3;
static constexpr double SixtiethSecond = 1.0 / 60.0;
static constexpr double TenthSecond = 0.1;
static constexpr double ThreeTenthsSecond = 0.3;
static constexpr double OffSimulationGridSeconds = 0.01;
static constexpr double TimeTolerance = 1e-9;
static constexpr const TCHAR* SheetDetail = TEXT("contact sheet");
static const FIntPoint SheetTooSmallResolution(2, 2);

static bool IsTimelineRejected(const TArray<FRenderProbeDiagnostic>& Diagnostics)
{
	return Algo::AnyOf(Diagnostics, [](const FRenderProbeDiagnostic& Diagnostic)
	{
		return Diagnostic.Kind == ERenderProbeDiagnosticKind::InvalidJob && Diagnostic.Detail.Contains(TimelineDetail, ESearchCase::CaseSensitive);
	});
}

static FRenderProbeTimeline MakeTimeline(const double Start, const double End, const double Step)
{
	FRenderProbeTimeline Timeline;
	Timeline.StartSeconds = Start;
	Timeline.EndSeconds = End;
	Timeline.StepSeconds = Step;
	return Timeline;
}

TEST_CLASS(RenderProbeJobTimeValidation, "RenderProbe.Unit.Job")
{
	FRenderProbeJob Job;

	BEFORE_EACH()
	{
		Job.Profile.Settings.Emplace();
		Job.OutputDir = OutputDir;
	}

	TEST_METHOD(DefaultTimelinePasses)
	{
		ASSERT_THAT(IsTrue(RenderProbeJobValidation::Validate(Job).IsEmpty()));
	}

	TEST_METHOD(SingleMomentPassesWithoutStep)
	{
		Job.Timeline = MakeTimeline(HalfSecond, HalfSecond, 0.0);
		ASSERT_THAT(IsTrue(RenderProbeJobValidation::Validate(Job).IsEmpty()));
	}

	TEST_METHOD(DecimalStepsOnSimulationGridPass)
	{
		Job.Timeline = MakeTimeline(TenthSecond, ThreeTenthsSecond, TenthSecond);
		Job.Timeline.SimulationStepSeconds = SixtiethSecond;
		ASSERT_THAT(IsTrue(RenderProbeJobValidation::Validate(Job).IsEmpty()));
	}

	TEST_METHOD(NegativeStartIsRejected)
	{
		Job.Timeline = MakeTimeline(NegativeSeconds, NegativeSeconds, 0.0);
		ASSERT_THAT(IsTrue(IsTimelineRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(NonFiniteValueIsRejected)
	{
		Job.Timeline = MakeTimeline(0.0, std::numeric_limits<double>::infinity(), OneSecond);
		ASSERT_THAT(IsTrue(IsTimelineRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(EndBeforeStartIsRejected)
	{
		Job.Timeline = MakeTimeline(OneSecond, HalfSecond, QuarterSecond);
		ASSERT_THAT(IsTrue(IsTimelineRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(RangeWithoutPositiveStepIsRejected)
	{
		Job.Timeline = MakeTimeline(0.0, OneSecond, 0.0);
		ASSERT_THAT(IsTrue(IsTimelineRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(RangeNotWholeMultipleOfStepIsRejected)
	{
		Job.Timeline = MakeTimeline(0.0, OneSecond, OffGridStepSeconds);
		ASSERT_THAT(IsTrue(IsTimelineRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(NonPositiveSimulationStepIsRejected)
	{
		Job.Timeline.SimulationStepSeconds = 0.0;
		ASSERT_THAT(IsTrue(IsTimelineRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(MomentOffSimulationGridIsRejected)
	{
		Job.Timeline = MakeTimeline(OffSimulationGridSeconds, OffSimulationGridSeconds, 0.0);
		ASSERT_THAT(IsTrue(IsTimelineRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(ResolutionSmallerThanSheetGridIsRejected)
	{
		Job.Timeline = MakeTimeline(0.0, OneSecond, QuarterSecond);
		Job.Resolution = SheetTooSmallResolution;
		ASSERT_THAT(IsTrue(Algo::AnyOf(RenderProbeJobValidation::Validate(Job), [](const FRenderProbeDiagnostic& Diagnostic)
		{
			return Diagnostic.Kind == ERenderProbeDiagnosticKind::InvalidJob && Diagnostic.Detail.Contains(SheetDetail, ESearchCase::CaseSensitive);
		})));
	}

	TEST_METHOD(SingleMomentIgnoresSheetGrid)
	{
		Job.Timeline = MakeTimeline(0.0, 0.0, 0.0);
		Job.Resolution = SheetTooSmallResolution;
		ASSERT_THAT(IsTrue(RenderProbeJobValidation::Validate(Job).IsEmpty()));
	}
};

TEST_CLASS(RenderProbeTimelineTimes, "RenderProbe.Unit.Job")
{
	TEST_METHOD(EqualStartAndEndGiveOneMoment)
	{
		const TArray<double> Times = RenderProbeTimeline::GetTimes(MakeTimeline(PositiveSeconds, PositiveSeconds, 0.0));
		ASSERT_THAT(AreEqual(1, Times.Num()));
		ASSERT_THAT(IsNear(PositiveSeconds, Times[0], TimeTolerance));
	}

	TEST_METHOD(RangeIncludesBothEndsInOrder)
	{
		const TArray<double> Times = RenderProbeTimeline::GetTimes(MakeTimeline(HalfSecond, TwoSeconds, HalfSecond));
		ASSERT_THAT(AreEqual(4, Times.Num()));
		ASSERT_THAT(IsNear(0.5, Times[0], TimeTolerance));
		ASSERT_THAT(IsNear(1.0, Times[1], TimeTolerance));
		ASSERT_THAT(IsNear(1.5, Times[2], TimeTolerance));
		ASSERT_THAT(IsNear(2.0, Times[3], TimeTolerance));
	}

	TEST_METHOD(LastMomentIsEndExactly)
	{
		const TArray<double> Times = RenderProbeTimeline::GetTimes(MakeTimeline(TenthSecond, ThreeTenthsSecond, TenthSecond));
		ASSERT_THAT(AreEqual(3, Times.Num()));
		ASSERT_THAT(IsTrue(Times.Last() == ThreeTenthsSecond));
	}

	TEST_METHOD(WholeMultipleAcceptsFloatingPointNoiseOnly)
	{
		ASSERT_THAT(IsTrue(RenderProbeTimeline::IsWholeMultiple(ThreeTenthsSecond, TenthSecond)));
		ASSERT_THAT(IsFalse(RenderProbeTimeline::IsWholeMultiple(OneSecond, OffGridStepSeconds)));
	}
};

}

#endif
