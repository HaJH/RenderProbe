// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Box.h"
#include "Math/IntPoint.h"
#include "Math/Transform.h"
#include "Misc/Optional.h"
#include "RenderProbeCaptureSetup.h"
#include "RenderProbeDiagnostic.h"
#include "RenderProbeExposureSource.h"
#include "RenderProbeJob.h"
#include "RenderProbeNiagaraParameters.h"
#include "RenderProbeNiagaraSetup.h"
#include "RenderProbeProfileSettings.h"
#include "RenderProbeTransform.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "UObject/StrongObjectPtr.h"

class FPreviewScene;
class ULevelStreamingDynamic;
class UMaterialInterface;
class UMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UStaticMesh;
class UTextureCube;
class UTextureRenderTarget2D;
class UWorld;

struct FRenderProbeStageLevel
{
	UWorld* Level = nullptr;
	FRenderProbePlacement Placement;
};

struct FRenderProbeStageAssets
{
	UTextureCube* SkyCubemap = nullptr;
	UStaticMesh* FloorMesh = nullptr;
	UMaterialInterface* FloorMaterial = nullptr;
	TArray<FRenderProbeStageLevel> Levels;
};

struct FRenderProbeSubjectSource
{
	UObject* Mesh = nullptr;
	TArray<UMaterialInterface*> SlotMaterials;
	UNiagaraSystem* Niagara = nullptr;
	TArray<FRenderProbeNiagaraParameterValue> NiagaraParameters;
	TOptional<FBox> NiagaraBounds;
	ERenderProbeNiagaraVisibility Visibility = ERenderProbeNiagaraVisibility::Include;
	FRenderProbeTransform Transform;
};

struct FRenderProbeSubject
{
	UMeshComponent* Mesh = nullptr;
	UNiagaraComponent* Niagara = nullptr;
	TOptional<FBox> NiagaraBounds;
	ERenderProbeNiagaraVisibility Visibility = ERenderProbeNiagaraVisibility::Include;
};

class FRenderProbeStage
{
public:
	FRenderProbeStage(const FRenderProbeProfileSettings& Settings, const FRenderProbeStageAssets& Assets, FIntPoint Resolution, double SimulationStepSeconds);
	~FRenderProbeStage();

	FRenderProbeStage(const FRenderProbeStage&) = delete;
	FRenderProbeStage& operator=(const FRenderProbeStage&) = delete;
	FRenderProbeStage(FRenderProbeStage&&) = delete;
	FRenderProbeStage& operator=(FRenderProbeStage&&) = delete;

	bool HasRenderScene() const;

	TArray<FString> StreamLevels(const TArray<FRenderProbeStageLevel>& Levels);

	TArray<UMaterialInterface*> CollectSceneMaterials() const;

	/** Captures the sky light and reflection captures from the rig and levels; call before placing any subject. */
	void UpdateEnvironmentCaptures();

	TOptional<ERenderProbeNiagaraUnavailable> GetNiagaraUnavailable() const { return NiagaraUnavailable; }

	TArray<FString> GetEnvironmentNiagaraNames() const;

	FRenderProbeSubject PlaceSubject(const FRenderProbeSubjectSource& Source);

	void RemoveSubject(const FRenderProbeSubject& Subject);

	/** Puts the world time back to 0 and every Niagara system of the stage back to its start; call after placing a subject. */
	void BeginTimeline();

	TArray<const UNiagaraComponent*> WaitForNiagaraActivation(double Deadline);

	void SetTime(double Seconds);

	TValueOrError<ERenderProbeExposureSource, FRenderProbeDiagnostic> Capture(const FRenderProbeSubject& Subject, const FRenderProbeCamera& Camera, const FString& FilePath);

private:
	void AddRig(const FRenderProbeRigSettings& Rig, const FRenderProbeStageAssets& Assets);

	void CollectEnvironmentNiagara();

	void ConfigureNiagara(UNiagaraComponent& Component) const;

	TArray<UNiagaraComponent*> GetAllNiagara() const;

	void SetWorldTime(double Seconds);

	TValueOrError<FRenderProbeResolvedExposure, FString> ResolveExposure() const;

	TValueOrError<FTransform, FRenderProbeDiagnostic> MakeCameraTransform(const FRenderProbeSubject& Subject, const FRenderProbeCamera& Camera) const;

	TUniquePtr<FPreviewScene> Scene;
	TStrongObjectPtr<UTextureRenderTarget2D> RenderTarget;
	TArray<ULevelStreamingDynamic*> StreamedLevels;
	TArray<UNiagaraComponent*> EnvironmentNiagara;
	TArray<UNiagaraComponent*> SubjectNiagara;
	FRenderProbeCaptureSetup CaptureSetup;
	FTransform SubjectTransform;
	FIntPoint Resolution;
	TOptional<ERenderProbeNiagaraUnavailable> NiagaraUnavailable;
	double SimulationStepSeconds = 0.0;
	double CurrentTimeSeconds = 0.0;
};
