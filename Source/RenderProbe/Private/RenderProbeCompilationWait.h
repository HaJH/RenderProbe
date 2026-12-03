// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

class FMaterialResource;
class UNiagaraSystem;

namespace RenderProbeCompilationWait
{
	/** Returns the resources still compiling when Deadline (in FPlatformTime::Seconds) passed. */
	TSet<const FMaterialResource*> WaitForMaterials(const TArray<FMaterialResource*>& Resources, double Deadline);

	/** Returns whether every asset compilation, shaders included, finished before Deadline (in FPlatformTime::Seconds). */
	bool WaitForAllAssets(double Deadline);

	bool WaitForNiagaraSystem(UNiagaraSystem& System, double Deadline);

	bool WaitUntil(TFunctionRef<bool()> IsDone, double Deadline);
}
