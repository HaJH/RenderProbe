// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeCaptureSetup.h"

#include "RenderProbeProfileSettings.h"

namespace RenderProbeCaptureSetup
{
	static constexpr float FullBlendWeight = 1.f;

	static bool UsesLumen(const FRenderProbeProfileSettings& Settings)
	{
		const FPostProcessSettings& PostProcess = Settings.PostProcess;
		const bool bLumenGlobalIllumination = PostProcess.bOverride_DynamicGlobalIlluminationMethod
			? PostProcess.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::Lumen
			: Settings.Lumen.bEnabled;
		const bool bLumenReflections = PostProcess.bOverride_ReflectionMethod
			? PostProcess.ReflectionMethod == EReflectionMethod::Lumen
			: Settings.Lumen.bEnabled;
		return bLumenGlobalIllumination || bLumenReflections;
	}

	static FPostProcessSettings MakeLumenPostProcess(const FPostProcessSettings& Source, const bool bUsesLumen)
	{
		FPostProcessSettings PostProcess = Source;
		if (!PostProcess.bOverride_DynamicGlobalIlluminationMethod)
		{
			PostProcess.bOverride_DynamicGlobalIlluminationMethod = true;
			PostProcess.DynamicGlobalIlluminationMethod = bUsesLumen ? EDynamicGlobalIlluminationMethod::Lumen : EDynamicGlobalIlluminationMethod::None;
		}
		if (!PostProcess.bOverride_ReflectionMethod)
		{
			PostProcess.bOverride_ReflectionMethod = true;
			PostProcess.ReflectionMethod = bUsesLumen ? EReflectionMethod::Lumen : EReflectionMethod::None;
		}
		return PostProcess;
	}

	static FPostProcessSettings MakeManualExposurePostProcess(const FPostProcessSettings& Source)
	{
		FPostProcessSettings PostProcess = Source;
		PostProcess.bOverride_AutoExposureMethod = true;
		PostProcess.AutoExposureMethod = AEM_Manual;
		if (!PostProcess.bOverride_AutoExposureApplyPhysicalCameraExposure)
		{
			PostProcess.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
			PostProcess.AutoExposureApplyPhysicalCameraExposure = false;
		}
		return PostProcess;
	}

	static bool OverridesExposure(const FRenderProbeVolumeExposure& Volume)
	{
		return Volume.bOverridesMethod || Volume.bOverridesMinBrightness || Volume.bOverridesMaxBrightness;
	}

	static TOptional<ERenderProbeUnsupportedWorldExposure> FindUnsupportedVolumeExposure(const FRenderProbeVolumeExposure& Volume)
	{
		if (!Volume.bUnbound)
		{
			return ERenderProbeUnsupportedWorldExposure::BoundedVolume;
		}
		if (Volume.BlendWeight < FullBlendWeight)
		{
			return ERenderProbeUnsupportedWorldExposure::PartialBlendWeight;
		}
		if (!Volume.bOverridesMinBrightness || !Volume.bOverridesMaxBrightness)
		{
			return ERenderProbeUnsupportedWorldExposure::MissingBrightnessBound;
		}
		if (Volume.MinBrightness != Volume.MaxBrightness)
		{
			return ERenderProbeUnsupportedWorldExposure::UnequalBrightnessBounds;
		}
		if (Volume.bOverridesMethod && Volume.Method == AEM_Manual)
		{
			return ERenderProbeUnsupportedWorldExposure::ManualMethodVolume;
		}
		return {};
	}

	static FRenderProbeWorldExposureClassification MakeUnsupported(const ERenderProbeUnsupportedWorldExposure Reason, const TOptional<int32> VolumeIndex)
	{
		FRenderProbeWorldExposureClassification Classification;
		Classification.Exposure = ERenderProbeWorldExposure::Unsupported;
		Classification.Reason = Reason;
		Classification.VolumeIndex = VolumeIndex;
		return Classification;
	}

	FRenderProbeCaptureSetup Make(const FRenderProbeProfileSettings& Settings)
	{
		FRenderProbeCaptureSetup Setup;
		Setup.bUsesLumen = UsesLumen(Settings);
		Setup.CaptureCount = FMath::Max(MinimumCaptureCount, (Setup.bUsesLumen ? Settings.Lumen.ConvergenceCaptures : 0) + 1);
		Setup.PostProcess = MakeLumenPostProcess(Settings.PostProcess, Setup.bUsesLumen);
		return Setup;
	}

	FRenderProbeWorldExposureClassification ClassifyWorldExposure(const TArray<FRenderProbeVolumeExposure>& Volumes, const EAutoExposureMethod ProjectDefaultMethod)
	{
		TOptional<int32> FirstExposureVolumeIndex;
		bool bAnyVolumeOverridesMethod = false;
		for (int32 Index = 0; Index < Volumes.Num(); ++Index)
		{
			const FRenderProbeVolumeExposure& Volume = Volumes[Index];
			if (!OverridesExposure(Volume))
			{
				continue;
			}
			if (const TOptional<ERenderProbeUnsupportedWorldExposure> Reason = FindUnsupportedVolumeExposure(Volume))
			{
				return MakeUnsupported(Reason.GetValue(), Index);
			}
			if (!FirstExposureVolumeIndex.IsSet())
			{
				FirstExposureVolumeIndex = Index;
			}
			else if (Volume.MinBrightness != Volumes[FirstExposureVolumeIndex.GetValue()].MinBrightness)
			{
				return MakeUnsupported(ERenderProbeUnsupportedWorldExposure::VolumesDisagree, Index);
			}
			bAnyVolumeOverridesMethod |= Volume.bOverridesMethod;
		}

		if (!FirstExposureVolumeIndex.IsSet())
		{
			return FRenderProbeWorldExposureClassification();
		}
		if (!bAnyVolumeOverridesMethod && ProjectDefaultMethod == AEM_Manual)
		{
			return MakeUnsupported(ERenderProbeUnsupportedWorldExposure::ManualProjectDefault, {});
		}
		FRenderProbeWorldExposureClassification Classification;
		Classification.Exposure = ERenderProbeWorldExposure::Fixed;
		return Classification;
	}

	TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> ResolveExposure(const FPostProcessSettings& ProfilePostProcess,
		const ERenderProbeWorldExposure WorldExposure)
	{
		if (ProfilePostProcess.bOverride_AutoExposureMethod)
		{
			return MakeValue(FRenderProbeResolvedExposure{ ProfilePostProcess, ERenderProbeExposureSource::Profile });
		}
		if (WorldExposure == ERenderProbeWorldExposure::Unsupported)
		{
			return MakeError(ERenderProbeExposureFailure::UnsupportedWorld);
		}
		if (WorldExposure == ERenderProbeWorldExposure::Fixed)
		{
			if (ProfilePostProcess.bOverride_AutoExposureMinBrightness || ProfilePostProcess.bOverride_AutoExposureMaxBrightness)
			{
				return MakeError(ERenderProbeExposureFailure::ProfileBrightnessWithoutMethod);
			}
			return MakeValue(FRenderProbeResolvedExposure{ ProfilePostProcess, ERenderProbeExposureSource::World });
		}
		return MakeValue(FRenderProbeResolvedExposure{ MakeManualExposurePostProcess(ProfilePostProcess), ERenderProbeExposureSource::Manual });
	}
}
