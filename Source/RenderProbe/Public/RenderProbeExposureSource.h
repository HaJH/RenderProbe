// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "RenderProbeExposureSource.generated.h"

UENUM(BlueprintType, meta = (ToolTip = "Where the exposure of a capture comes from."))
enum class ERenderProbeExposureSource : uint8
{
	Profile UMETA(ToolTip = "The profile's postProcess sets the auto exposure method, so its post process settings are used as they are."),
	World UMETA(ToolTip = "The volumes of the capture world fix the exposure, so the capture leaves the exposure settings to them."),
	Manual UMETA(ToolTip = "Neither the profile nor the world sets the exposure, so the capture uses the manual method."),
};
