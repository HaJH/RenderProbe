// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Math/Box.h"
#include "Math/Vector.h"
#include "RenderProbeJob.h"
#include "RenderProbeNiagaraSetup.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeNiagaraSetupTests
{

static constexpr int32 StoppedTickFlushMode = 0;

static FBox MakeBox(const double Min, const double Max)
{
	return FBox(FVector(Min), FVector(Max));
}

static bool IsSameBox(const TOptional<FBox>& Box, const FBox& Expected)
{
	return Box.IsSet() && Box->Min.Equals(Expected.Min) && Box->Max.Equals(Expected.Max);
}

TEST_CLASS(RenderProbeNiagaraFitBounds, "RenderProbe.Unit.Niagara")
{
	FRenderProbeNiagaraBoundsSources Sources;

	BEFORE_EACH()
	{
		Sources.Explicit = MakeBox(-1.0, 1.0);
		Sources.SystemFixed = MakeBox(-2.0, 2.0);
		Sources.EmitterFixed = { MakeBox(-3.0, 0.0), MakeBox(0.0, 4.0) };
	}

	TEST_METHOD(ExplicitBoundsComeFirst)
	{
		ASSERT_THAT(IsTrue(IsSameBox(RenderProbeNiagaraSetup::ChooseFitBounds(Sources), MakeBox(-1.0, 1.0))));
	}

	TEST_METHOD(SystemFixedBoundsComeBeforeEmitters)
	{
		Sources.Explicit.Reset();
		ASSERT_THAT(IsTrue(IsSameBox(RenderProbeNiagaraSetup::ChooseFitBounds(Sources), MakeBox(-2.0, 2.0))));
	}

	TEST_METHOD(EmitterFixedBoundsAreUnited)
	{
		Sources.Explicit.Reset();
		Sources.SystemFixed.Reset();
		ASSERT_THAT(IsTrue(IsSameBox(RenderProbeNiagaraSetup::ChooseFitBounds(Sources), MakeBox(-3.0, 4.0))));
	}

	TEST_METHOD(AnyEmitterWithoutFixedBoundsLeavesNone)
	{
		Sources.Explicit.Reset();
		Sources.SystemFixed.Reset();
		Sources.EmitterFixed.Add(TOptional<FBox>());
		ASSERT_THAT(IsFalse(RenderProbeNiagaraSetup::ChooseFitBounds(Sources).IsSet()));
	}

	TEST_METHOD(NoEmittersLeavesNone)
	{
		Sources.Explicit.Reset();
		Sources.SystemFixed.Reset();
		Sources.EmitterFixed.Reset();
		ASSERT_THAT(IsFalse(RenderProbeNiagaraSetup::ChooseFitBounds(Sources).IsSet()));
	}
};

TEST_CLASS(RenderProbeNiagaraCaptureFilter, "RenderProbe.Unit.Niagara")
{
	TEST_METHOD(IncludeShowsNiagaraWithEverythingElse)
	{
		const FRenderProbeNiagaraCaptureFilter Filter = RenderProbeNiagaraSetup::MakeCaptureFilter(ERenderProbeNiagaraVisibility::Include);
		ASSERT_THAT(IsTrue(Filter.bShowNiagara));
		ASSERT_THAT(IsFalse(Filter.bShowOnlyNiagara));
	}

	TEST_METHOD(ExcludeHidesNiagara)
	{
		const FRenderProbeNiagaraCaptureFilter Filter = RenderProbeNiagaraSetup::MakeCaptureFilter(ERenderProbeNiagaraVisibility::Exclude);
		ASSERT_THAT(IsFalse(Filter.bShowNiagara));
		ASSERT_THAT(IsFalse(Filter.bShowOnlyNiagara));
	}

	TEST_METHOD(OnlyShowsNiagaraAlone)
	{
		const FRenderProbeNiagaraCaptureFilter Filter = RenderProbeNiagaraSetup::MakeCaptureFilter(ERenderProbeNiagaraVisibility::Only);
		ASSERT_THAT(IsTrue(Filter.bShowNiagara));
		ASSERT_THAT(IsTrue(Filter.bShowOnlyNiagara));
	}
};

TEST_CLASS(RenderProbeNiagaraAvailability, "RenderProbe.Unit.Niagara")
{
	TEST_METHOD(MissingFXSystemIsTheReason)
	{
		const TOptional<ERenderProbeNiagaraUnavailable> Unavailable = RenderProbeNiagaraSetup::FindUnavailable(false, RenderProbeNiagaraSetup::RunningTickFlushMode);
		ASSERT_THAT(IsTrue(Unavailable.IsSet() && Unavailable.GetValue() == ERenderProbeNiagaraUnavailable::NoFXSystem));
	}

	TEST_METHOD(StoppedTickFlushIsTheReason)
	{
		const TOptional<ERenderProbeNiagaraUnavailable> Unavailable = RenderProbeNiagaraSetup::FindUnavailable(true, StoppedTickFlushMode);
		ASSERT_THAT(IsTrue(Unavailable.IsSet() && Unavailable.GetValue() == ERenderProbeNiagaraUnavailable::TickFlushNotRunning));
	}

	TEST_METHOD(FXSystemWithRunningTickFlushIsAvailable)
	{
		ASSERT_THAT(IsFalse(RenderProbeNiagaraSetup::FindUnavailable(true, RenderProbeNiagaraSetup::RunningTickFlushMode).IsSet()));
	}
};

}

#endif
