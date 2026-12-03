// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NiagaraTypes.h"
#include "NiagaraVariant.h"
#include "RenderProbeDiagnostic.h"
#include "Templates/Function.h"
#include "Templates/ValueOrError.h"

class FJsonObject;
class FJsonValue;
class UNiagaraComponent;
class UNiagaraSystem;

struct FRenderProbeNiagaraParameterValue
{
	FNiagaraVariableBase Variable;
	FNiagaraVariant Value;
};

namespace RenderProbeNiagaraParameters
{
	using FResolveAsset = TFunctionRef<UObject*(const FString& Path)>;

	TValueOrError<FNiagaraVariant, FString> ToVariant(const FNiagaraTypeDefinition& Type, const FJsonValue& Value, FResolveAsset ResolveAsset);

	TValueOrError<TArray<FRenderProbeNiagaraParameterValue>, FRenderProbeDiagnostic> Resolve(const UNiagaraSystem& System, const FJsonObject& Parameters,
		FResolveAsset ResolveAsset);

	void Apply(UNiagaraComponent& Component, const TArray<FRenderProbeNiagaraParameterValue>& Values);
}
