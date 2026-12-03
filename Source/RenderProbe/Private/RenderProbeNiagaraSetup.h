// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Box.h"
#include "Misc/Optional.h"
#include "RenderProbeJob.h"

class UMaterialInterface;
class UNiagaraSystem;

struct FRenderProbeNiagaraBoundsSources
{
	TOptional<FBox> Explicit;
	TOptional<FBox> SystemFixed;
	TArray<TOptional<FBox>> EmitterFixed;
};

struct FRenderProbeNiagaraCaptureFilter
{
	bool bShowNiagara = true;
	bool bShowOnlyNiagara = false;
};

enum class ERenderProbeNiagaraUnavailable : uint8
{
	NoFXSystem,
	TickFlushNotRunning,
};

namespace RenderProbeNiagaraSetup
{
	inline constexpr int32 RunningTickFlushMode = 1;

	FRenderProbeNiagaraBoundsSources ReadBoundsSources(const TOptional<FBox>& Explicit, const UNiagaraSystem& System);

	TOptional<FBox> ChooseFitBounds(const FRenderProbeNiagaraBoundsSources& Sources);

	FRenderProbeNiagaraCaptureFilter MakeCaptureFilter(ERenderProbeNiagaraVisibility Visibility);

	TOptional<ERenderProbeNiagaraUnavailable> FindUnavailable(bool bWorldHasFXSystem, int32 TickFlushMode);

	const TCHAR* Describe(ERenderProbeNiagaraUnavailable Unavailable);

	int32 GetTickFlushMode();

	TArray<UMaterialInterface*> CollectMaterials(const UNiagaraSystem& System);
}
