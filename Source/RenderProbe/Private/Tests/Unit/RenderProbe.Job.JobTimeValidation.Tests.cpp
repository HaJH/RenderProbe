// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Algo/AnyOf.h"
#include "RenderProbeDiagnostic.h"
#include "RenderProbeJob.h"
#include "RenderProbeJobValidation.h"

#include <limits>

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeJobTimeValidationTests
{

static constexpr const TCHAR* OutputDir = TEXT("C:/RenderProbeOut");
static constexpr const TCHAR* TimeSecondsDetail = TEXT("timeSeconds");
static constexpr double NegativeTimeSeconds = -0.5;
static constexpr double PositiveTimeSeconds = 3.25;

static bool IsTimeRejected(const TArray<FRenderProbeDiagnostic>& Diagnostics)
{
	return Algo::AnyOf(Diagnostics, [](const FRenderProbeDiagnostic& Diagnostic)
	{
		return Diagnostic.Kind == ERenderProbeDiagnosticKind::InvalidJob && Diagnostic.Detail.Contains(TimeSecondsDetail, ESearchCase::CaseSensitive);
	});
}

TEST_CLASS(RenderProbeJobTimeValidation, "RenderProbe.Unit.Job")
{
	FRenderProbeJob Job;

	BEFORE_EACH()
	{
		Job.Profile.Settings.Emplace();
		Job.OutputDir = OutputDir;
	}

	TEST_METHOD(NegativeTimeIsRejectedAsInvalidJob)
	{
		Job.TimeSeconds = NegativeTimeSeconds;
		ASSERT_THAT(IsTrue(IsTimeRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(NonFiniteTimeIsRejectedAsInvalidJob)
	{
		Job.TimeSeconds = std::numeric_limits<double>::infinity();
		ASSERT_THAT(IsTrue(IsTimeRejected(RenderProbeJobValidation::Validate(Job))));
	}

	TEST_METHOD(ZeroTimePasses)
	{
		Job.TimeSeconds = 0.0;
		ASSERT_THAT(IsTrue(RenderProbeJobValidation::Validate(Job).IsEmpty()));
	}

	TEST_METHOD(PositiveTimePasses)
	{
		Job.TimeSeconds = PositiveTimeSeconds;
		ASSERT_THAT(IsTrue(RenderProbeJobValidation::Validate(Job).IsEmpty()));
	}
};

}

#endif
