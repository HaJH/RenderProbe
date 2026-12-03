// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "RenderProbeDiagnostic.generated.h"

UENUM(BlueprintType, meta = (ToolTip = "What went wrong. Job-wide kinds go to the result's top-level diagnostics; per-subject kinds go to that item's diagnostics."))
enum class ERenderProbeDiagnosticKind : uint8
{
	InvalidJob UMETA(ToolTip = "The job is malformed: profile has both or neither of asset and settings, a name breaks the naming rules or is duplicated, a comparison refers to a missing subject or one without a mesh and a Niagara system, a subject without a mesh and a Niagara system has stats off, a resolution axis is not positive, the timeline breaks its rules (a value not finite, a negative start, an end before the start, a step that is not positive or does not divide end - start, a simulation step that is not positive, or a moment that is not a whole multiple of the simulation step), a fitBounds camera's fov is outside (0, 180), or output paths collide. Nothing is rendered."),
	Nondeterministic UMETA(ToolTip = "Two captures for a comparison were not similar under that comparison's tolerance. Only that comparison and camera get no verdict; detail names both."),
	StatsUnavailable UMETA(ToolTip = "In a process that can render, the statistics of one slot could not be measured: the slot has no material, or that material's resource or shader map does not exist. Reported on that subject's slot."),
	OutputFailed UMETA(ToolTip = "An output could not be produced. Reading the render target or writing a PNG is reported on that subject; writing a difference image is reported at the top level; writing result.json is reported at the top level and appears only in the returned result. detail holds the path and the failed step."),
	MissingAsset UMETA(ToolTip = "A mesh, material, level or profile path does not resolve to an asset."),
	CompileError UMETA(ToolTip = "Shader compilation failed. detail holds the compiler errors."),
	DefaultMaterial UMETA(ToolTip = "After waiting, a slot still renders with the engine default material."),
	Timeout UMETA(ToolTip = "Waiting for shader compilation or streaming passed the time limit."),
	UnsupportedLevel UMETA(ToolTip = "An environment level is a world partition map."),
	RenderingUnavailable UMETA(ToolTip = "The process cannot render, which captures and statistics both need. Captures: the job has subjects to capture but the process is a commandlet started without -AllowCommandletRendering, or its preview world has no render scene (no RHI); no subject is captured. Statistics: an item has stats on but the process never renders (a commandlet without -AllowCommandletRendering, or no RHI), so no material resources exist; no statistics are measured. Each case is reported once at the top level."),
	UnresolvedExposure UMETA(ToolTip = "The exposure of a capture could not be decided, so that subject is not captured. Either the profile does not set the auto exposure method and the world's exposure volumes form a combination that does not fix the exposure, or the profile overrides the minimum or maximum brightness without a method while the world fixes the exposure. detail names the volume and the reason, or the profile's reason."),
	ExposureNotReady UMETA(ToolTip = "Before the final render of a capture, the exposure the GPU computed in the earlier renders had not been read back, so the final render would not use it. That subject is not captured. detail says that the exposure had not arrived although the capture waited for the GPU to finish every earlier render."),
	InvalidNiagaraParameter UMETA(ToolTip = "A Niagara user parameter of a subject names no user parameter of its system, has a value that does not match the parameter's type, has a type a job cannot set, or names an asset that does not load. No parameter is set and the subject is not captured. detail holds the name, the expected type and the JSON value."),
	NiagaraBoundsUnavailable UMETA(ToolTip = "A fitBounds camera cannot frame a subject's Niagara system: the subject gives no niagaraBounds, the system has no fixed bounds, and not every emitter has fixed bounds. That camera does not capture the subject."),
	NiagaraUnavailable UMETA(ToolTip = "The process cannot capture Niagara systems: the world has no FX system, or fx.Niagara.Batcher.TickFlush.Mode is not 1, so GPU ticks cannot be run. A subject with a Niagara system is not captured and gets this diagnostic; when the environment levels hold Niagara systems, the captures go ahead and the result gets one diagnostic at the top level that lists them. detail holds the reason."),
};

USTRUCT(BlueprintType, meta = (ToolTip = "One diagnostic."))
struct RENDERPROBE_API FRenderProbeDiagnostic
{
	GENERATED_BODY()

	static FRenderProbeDiagnostic Make(const ERenderProbeDiagnosticKind InKind, FString InSlot, FString InDetail)
	{
		FRenderProbeDiagnostic Diagnostic;
		Diagnostic.Kind = InKind;
		Diagnostic.Slot = MoveTemp(InSlot);
		Diagnostic.Detail = MoveTemp(InDetail);
		return Diagnostic;
	}

	static FRenderProbeDiagnostic MakeOutputFailed(const FString& Path, const FString& FailedStep)
	{
		static constexpr TCHAR OutputFailedDetailFormat[] = TEXT("%s failed for '%s'");
		return Make(ERenderProbeDiagnosticKind::OutputFailed, FString(), FString::Printf(OutputFailedDetailFormat, *FailedStep, *Path));
	}

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RenderProbe", meta = (ToolTip = "Diagnostic kind."))
	ERenderProbeDiagnosticKind Kind = ERenderProbeDiagnosticKind::InvalidJob;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RenderProbe", meta = (ToolTip = "Material slot key the diagnostic is about (slot index, or label without a mesh). Empty when not about one slot."))
	FString Slot;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RenderProbe", meta = (ToolTip = "Human-readable details: offending names, colliding paths, compiler errors."))
	FString Detail;
};
