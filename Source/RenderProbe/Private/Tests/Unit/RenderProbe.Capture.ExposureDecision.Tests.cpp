// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Engine/Scene.h"
#include "Misc/Optional.h"
#include "RenderProbeCaptureSetup.h"
#include "RenderProbeExposureSource.h"
#include "Templates/ValueOrError.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeExposureDecisionTests
{

static constexpr float StageBrightness = 9.5f;
static constexpr float OtherBrightness = 11.f;
static constexpr float PartialWeight = 0.5f;
static constexpr int32 CheckedVolumeIndex = 1;
static constexpr float ProfileBias = 2.f;

static FRenderProbeVolumeExposure MakeFixedVolume(const float Brightness)
{
	FRenderProbeVolumeExposure Volume;
	Volume.bUnbound = true;
	Volume.BlendWeight = 1.f;
	Volume.bOverridesMinBrightness = true;
	Volume.MinBrightness = Brightness;
	Volume.bOverridesMaxBrightness = true;
	Volume.MaxBrightness = Brightness;
	return Volume;
}

static FRenderProbeVolumeExposure MakeVolumeWithoutExposure()
{
	FRenderProbeVolumeExposure Volume;
	Volume.bUnbound = false;
	Volume.BlendWeight = PartialWeight;
	return Volume;
}

TEST_CLASS(RenderProbeWorldExposureClassification, "RenderProbe.Unit.Capture")
{
	TArray<FRenderProbeVolumeExposure> Volumes;

	BEFORE_EACH()
	{
		Volumes.Add(MakeVolumeWithoutExposure());
	}

	void AssertUnsupportedAt(const FRenderProbeWorldExposureClassification& Classification, const ERenderProbeUnsupportedWorldExposure Reason, const int32 VolumeIndex)
	{
		ASSERT_THAT(IsTrue(Classification.Exposure == ERenderProbeWorldExposure::Unsupported));
		ASSERT_THAT(IsTrue(Classification.Reason == Reason));
		ASSERT_THAT(IsTrue(Classification.VolumeIndex.IsSet()));
		ASSERT_THAT(AreEqual(VolumeIndex, Classification.VolumeIndex.GetValue()));
	}

	TEST_METHOD(NoVolumeSettingTheExposureIsNone)
	{
		const FRenderProbeWorldExposureClassification Classification = RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram);

		ASSERT_THAT(IsTrue(Classification.Exposure == ERenderProbeWorldExposure::None));
	}

	TEST_METHOD(OneVolumeMeetingEveryConditionIsFixed)
	{
		Volumes.Add(MakeFixedVolume(StageBrightness));

		const FRenderProbeWorldExposureClassification Classification = RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram);

		ASSERT_THAT(IsTrue(Classification.Exposure == ERenderProbeWorldExposure::Fixed));
	}

	TEST_METHOD(TwoVolumesWithTheSameBrightnessAreFixed)
	{
		Volumes.Add(MakeFixedVolume(StageBrightness));
		FRenderProbeVolumeExposure Second = MakeFixedVolume(StageBrightness);
		Second.bOverridesMethod = true;
		Second.Method = AEM_Basic;
		Volumes.Add(Second);

		const FRenderProbeWorldExposureClassification Classification = RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram);

		ASSERT_THAT(IsTrue(Classification.Exposure == ERenderProbeWorldExposure::Fixed));
	}

	TEST_METHOD(BoundedVolumeIsUnsupported)
	{
		FRenderProbeVolumeExposure Volume = MakeFixedVolume(StageBrightness);
		Volume.bUnbound = false;
		Volumes.Add(Volume);

		AssertUnsupportedAt(RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram),
			ERenderProbeUnsupportedWorldExposure::BoundedVolume, CheckedVolumeIndex);
	}

	TEST_METHOD(VolumeWithBlendWeightBelowOneIsUnsupported)
	{
		FRenderProbeVolumeExposure Volume = MakeFixedVolume(StageBrightness);
		Volume.BlendWeight = PartialWeight;
		Volumes.Add(Volume);

		AssertUnsupportedAt(RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram),
			ERenderProbeUnsupportedWorldExposure::PartialBlendWeight, CheckedVolumeIndex);
	}

	TEST_METHOD(VolumeOverridingOnlyOneBrightnessBoundIsUnsupported)
	{
		FRenderProbeVolumeExposure Volume = MakeFixedVolume(StageBrightness);
		Volume.bOverridesMaxBrightness = false;
		Volumes.Add(Volume);

		AssertUnsupportedAt(RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram),
			ERenderProbeUnsupportedWorldExposure::MissingBrightnessBound, CheckedVolumeIndex);
	}

	TEST_METHOD(VolumeWithDifferentMinimumAndMaximumIsUnsupported)
	{
		FRenderProbeVolumeExposure Volume = MakeFixedVolume(StageBrightness);
		Volume.MaxBrightness = OtherBrightness;
		Volumes.Add(Volume);

		AssertUnsupportedAt(RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram),
			ERenderProbeUnsupportedWorldExposure::UnequalBrightnessBounds, CheckedVolumeIndex);
	}

	TEST_METHOD(VolumesWithDifferentBrightnessAreUnsupported)
	{
		Volumes.Add(MakeFixedVolume(StageBrightness));
		Volumes.Add(MakeFixedVolume(OtherBrightness));
		const int32 SecondVolumeIndex = CheckedVolumeIndex + 1;

		AssertUnsupportedAt(RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram),
			ERenderProbeUnsupportedWorldExposure::VolumesDisagree, SecondVolumeIndex);
	}

	TEST_METHOD(VolumeOverridingTheManualMethodIsUnsupported)
	{
		FRenderProbeVolumeExposure Volume = MakeFixedVolume(StageBrightness);
		Volume.bOverridesMethod = true;
		Volume.Method = AEM_Manual;
		Volumes.Add(Volume);

		AssertUnsupportedAt(RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram),
			ERenderProbeUnsupportedWorldExposure::ManualMethodVolume, CheckedVolumeIndex);
	}

	TEST_METHOD(ManualProjectDefaultWithoutVolumeMethodIsUnsupportedWithoutVolume)
	{
		Volumes.Add(MakeFixedVolume(StageBrightness));

		const FRenderProbeWorldExposureClassification Classification = RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Manual);

		ASSERT_THAT(IsTrue(Classification.Exposure == ERenderProbeWorldExposure::Unsupported));
		ASSERT_THAT(IsTrue(Classification.Reason == ERenderProbeUnsupportedWorldExposure::ManualProjectDefault));
		ASSERT_THAT(IsFalse(Classification.VolumeIndex.IsSet()));
	}

	TEST_METHOD(VolumeOverridingOnlyTheMethodIsUnsupported)
	{
		FRenderProbeVolumeExposure Volume;
		Volume.bUnbound = true;
		Volume.BlendWeight = 1.f;
		Volume.bOverridesMethod = true;
		Volume.Method = AEM_Histogram;
		Volumes.Add(Volume);

		AssertUnsupportedAt(RenderProbeCaptureSetup::ClassifyWorldExposure(Volumes, AEM_Histogram),
			ERenderProbeUnsupportedWorldExposure::MissingBrightnessBound, CheckedVolumeIndex);
	}
};

TEST_CLASS(RenderProbeExposureResolution, "RenderProbe.Unit.Capture")
{
	FPostProcessSettings Profile;

	TEST_METHOD(ProfileMethodWinsWhateverTheWorld)
	{
		Profile.bOverride_AutoExposureMethod = true;
		Profile.AutoExposureMethod = AEM_Basic;
		Profile.bOverride_AutoExposureBias = true;
		Profile.AutoExposureBias = ProfileBias;

		for (const ERenderProbeWorldExposure World : { ERenderProbeWorldExposure::None, ERenderProbeWorldExposure::Fixed, ERenderProbeWorldExposure::Unsupported })
		{
			const TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(Profile, World);

			ASSERT_THAT(IsTrue(Resolved.HasValue()));
			ASSERT_THAT(IsTrue(Resolved.GetValue().Source == ERenderProbeExposureSource::Profile));
			ASSERT_THAT(IsTrue(Resolved.GetValue().PostProcess.AutoExposureMethod == AEM_Basic));
			ASSERT_THAT(AreEqual(ProfileBias, Resolved.GetValue().PostProcess.AutoExposureBias));
			ASSERT_THAT(IsFalse(Resolved.GetValue().PostProcess.bOverride_AutoExposureApplyPhysicalCameraExposure));
		}
	}

	TEST_METHOD(FixedWorldLeavesTheExposureSettingsAlone)
	{
		const TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(Profile,
			ERenderProbeWorldExposure::Fixed);

		ASSERT_THAT(IsTrue(Resolved.HasValue()));
		ASSERT_THAT(IsTrue(Resolved.GetValue().Source == ERenderProbeExposureSource::World));
		ASSERT_THAT(IsFalse(Resolved.GetValue().PostProcess.bOverride_AutoExposureMethod));
		ASSERT_THAT(IsFalse(Resolved.GetValue().PostProcess.bOverride_AutoExposureMinBrightness));
		ASSERT_THAT(IsFalse(Resolved.GetValue().PostProcess.bOverride_AutoExposureMaxBrightness));
		ASSERT_THAT(IsFalse(Resolved.GetValue().PostProcess.bOverride_AutoExposureApplyPhysicalCameraExposure));
	}

	TEST_METHOD(ProfileMinimumBrightnessWithoutMethodFailsInFixedWorld)
	{
		Profile.bOverride_AutoExposureMinBrightness = true;

		const TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(Profile,
			ERenderProbeWorldExposure::Fixed);

		ASSERT_THAT(IsTrue(Resolved.HasError()));
		ASSERT_THAT(IsTrue(Resolved.GetError() == ERenderProbeExposureFailure::ProfileBrightnessWithoutMethod));
	}

	TEST_METHOD(ProfileMaximumBrightnessWithoutMethodFailsInFixedWorld)
	{
		Profile.bOverride_AutoExposureMaxBrightness = true;

		const TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(Profile,
			ERenderProbeWorldExposure::Fixed);

		ASSERT_THAT(IsTrue(Resolved.HasError()));
		ASSERT_THAT(IsTrue(Resolved.GetError() == ERenderProbeExposureFailure::ProfileBrightnessWithoutMethod));
	}

	TEST_METHOD(WorldWithoutExposureUsesManualAndTurnsPhysicalCameraExposureOff)
	{
		const TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(Profile,
			ERenderProbeWorldExposure::None);

		ASSERT_THAT(IsTrue(Resolved.HasValue()));
		const FPostProcessSettings& PostProcess = Resolved.GetValue().PostProcess;
		ASSERT_THAT(IsTrue(Resolved.GetValue().Source == ERenderProbeExposureSource::Manual));
		ASSERT_THAT(IsTrue(PostProcess.bOverride_AutoExposureMethod));
		ASSERT_THAT(IsTrue(PostProcess.AutoExposureMethod == AEM_Manual));
		ASSERT_THAT(IsTrue(PostProcess.bOverride_AutoExposureApplyPhysicalCameraExposure));
		ASSERT_THAT(IsFalse(PostProcess.AutoExposureApplyPhysicalCameraExposure));
	}

	TEST_METHOD(WorldWithoutExposureKeepsTheProfilePhysicalCameraExposure)
	{
		Profile.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		Profile.AutoExposureApplyPhysicalCameraExposure = true;

		const TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(Profile,
			ERenderProbeWorldExposure::None);

		ASSERT_THAT(IsTrue(Resolved.HasValue()));
		ASSERT_THAT(IsTrue(Resolved.GetValue().Source == ERenderProbeExposureSource::Manual));
		ASSERT_THAT(IsTrue(Resolved.GetValue().PostProcess.AutoExposureMethod == AEM_Manual));
		ASSERT_THAT(IsTrue(Resolved.GetValue().PostProcess.AutoExposureApplyPhysicalCameraExposure));
	}

	TEST_METHOD(UnsupportedWorldFailsWithoutProfileMethod)
	{
		const TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> Resolved = RenderProbeCaptureSetup::ResolveExposure(Profile,
			ERenderProbeWorldExposure::Unsupported);

		ASSERT_THAT(IsTrue(Resolved.HasError()));
		ASSERT_THAT(IsTrue(Resolved.GetError() == ERenderProbeExposureFailure::UnsupportedWorld));
	}
};

}

#endif
