// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeNiagaraSetup.h"

#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraSystem.h"

namespace RenderProbeNiagaraSetup
{
	static constexpr const TCHAR* TickFlushModeVariable = TEXT("fx.Niagara.Batcher.TickFlush.Mode");
	static constexpr const TCHAR* NoFXSystemReason = TEXT("the world has no FX system, so Niagara systems never activate (commandlets do not create one)");
	static constexpr const TCHAR* TickFlushNotRunningReason = TEXT("fx.Niagara.Batcher.TickFlush.Mode is not 1, so queued GPU ticks cannot be run before a capture");

	FRenderProbeNiagaraBoundsSources ReadBoundsSources(const TOptional<FBox>& Explicit, const UNiagaraSystem& System)
	{
		FRenderProbeNiagaraBoundsSources Sources;
		if (Explicit.IsSet())
		{
			Sources.Explicit = FBox(Explicit->Min, Explicit->Max);
		}
		if (System.bFixedBounds)
		{
			Sources.SystemFixed = System.GetFixedBounds();
		}
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			if (!Handle.GetIsEnabled())
			{
				continue;
			}
			const FVersionedNiagaraEmitterData* EmitterData = Handle.GetEmitterData();
			const bool bFixed = EmitterData && EmitterData->CalculateBoundsMode == ENiagaraEmitterCalculateBoundMode::Fixed;
			Sources.EmitterFixed.Add(bFixed ? TOptional<FBox>(EmitterData->FixedBounds) : TOptional<FBox>());
		}
		return Sources;
	}

	TOptional<FBox> ChooseFitBounds(const FRenderProbeNiagaraBoundsSources& Sources)
	{
		if (Sources.Explicit.IsSet())
		{
			return Sources.Explicit;
		}
		if (Sources.SystemFixed.IsSet())
		{
			return Sources.SystemFixed;
		}
		if (Sources.EmitterFixed.IsEmpty())
		{
			return {};
		}
		FBox Union(ForceInit);
		for (const TOptional<FBox>& EmitterBounds : Sources.EmitterFixed)
		{
			if (!EmitterBounds.IsSet())
			{
				return {};
			}
			Union += EmitterBounds.GetValue();
		}
		return Union;
	}

	FRenderProbeNiagaraCaptureFilter MakeCaptureFilter(const ERenderProbeNiagaraVisibility Visibility)
	{
		FRenderProbeNiagaraCaptureFilter Filter;
		Filter.bShowNiagara = Visibility != ERenderProbeNiagaraVisibility::Exclude;
		Filter.bShowOnlyNiagara = Visibility == ERenderProbeNiagaraVisibility::Only;
		return Filter;
	}

	TOptional<ERenderProbeNiagaraUnavailable> FindUnavailable(const bool bWorldHasFXSystem, const int32 TickFlushMode)
	{
		if (!bWorldHasFXSystem)
		{
			return ERenderProbeNiagaraUnavailable::NoFXSystem;
		}
		if (TickFlushMode != RunningTickFlushMode)
		{
			return ERenderProbeNiagaraUnavailable::TickFlushNotRunning;
		}
		return {};
	}

	const TCHAR* Describe(const ERenderProbeNiagaraUnavailable Unavailable)
	{
		switch (Unavailable)
		{
		case ERenderProbeNiagaraUnavailable::NoFXSystem:
			return NoFXSystemReason;
		case ERenderProbeNiagaraUnavailable::TickFlushNotRunning:
			return TickFlushNotRunningReason;
		}
		checkNoEntry();
		return nullptr;
	}

	int32 GetTickFlushMode()
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TickFlushModeVariable);
		check(Variable);
		return Variable->GetInt();
	}

	TArray<UMaterialInterface*> CollectMaterials(const UNiagaraSystem& System)
	{
		TArray<UMaterialInterface*> Materials;
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			const FVersionedNiagaraEmitterData* EmitterData = Handle.GetIsEnabled() ? Handle.GetEmitterData() : nullptr;
			if (!EmitterData)
			{
				continue;
			}
			EmitterData->ForEachEnabledRenderer([&Materials](const UNiagaraRendererProperties* Renderer)
			{
				TArray<UMaterialInterface*> RendererMaterials;
				Renderer->GetUsedMaterials(nullptr, RendererMaterials);
				for (UMaterialInterface* Material : RendererMaterials)
				{
					if (Material)
					{
						Materials.AddUnique(Material);
					}
				}
			});
		}
		return Materials;
	}
}
