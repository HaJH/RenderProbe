// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Scene.h"
#include "Misc/Optional.h"
#include "RenderProbeExposureSource.h"
#include "Templates/ValueOrError.h"

struct FRenderProbeProfileSettings;

struct FRenderProbeCaptureSetup
{
	bool bUsesLumen = false;
	int32 CaptureCount = 1;
	FPostProcessSettings PostProcess;
};

struct FRenderProbeVolumeExposure
{
	bool bUnbound = false;
	float BlendWeight = 1.f;
	bool bOverridesMethod = false;
	EAutoExposureMethod Method = AEM_Histogram;
	bool bOverridesMinBrightness = false;
	float MinBrightness = 0.f;
	bool bOverridesMaxBrightness = false;
	float MaxBrightness = 0.f;
};

enum class ERenderProbeWorldExposure : uint8
{
	None,
	Fixed,
	Unsupported,
};

enum class ERenderProbeUnsupportedWorldExposure : uint8
{
	BoundedVolume,
	PartialBlendWeight,
	MissingBrightnessBound,
	UnequalBrightnessBounds,
	VolumesDisagree,
	ManualMethodVolume,
	ManualProjectDefault,
};

struct FRenderProbeWorldExposureClassification
{
	ERenderProbeWorldExposure Exposure = ERenderProbeWorldExposure::None;
	ERenderProbeUnsupportedWorldExposure Reason = ERenderProbeUnsupportedWorldExposure::BoundedVolume;
	TOptional<int32> VolumeIndex;
};

enum class ERenderProbeExposureFailure : uint8
{
	UnsupportedWorld,
	ProfileBrightnessWithoutMethod,
};

struct FRenderProbeResolvedExposure
{
	FPostProcessSettings PostProcess;
	ERenderProbeExposureSource Source = ERenderProbeExposureSource::Manual;
};

namespace RenderProbeCaptureSetup
{
	inline constexpr int32 MinimumCaptureCount = 2;

	FRenderProbeCaptureSetup Make(const FRenderProbeProfileSettings& Settings);

	FRenderProbeWorldExposureClassification ClassifyWorldExposure(const TArray<FRenderProbeVolumeExposure>& Volumes, EAutoExposureMethod ProjectDefaultMethod);

	TValueOrError<FRenderProbeResolvedExposure, ERenderProbeExposureFailure> ResolveExposure(const FPostProcessSettings& ProfilePostProcess,
		ERenderProbeWorldExposure WorldExposure);
}
