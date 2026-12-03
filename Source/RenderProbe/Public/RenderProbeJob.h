// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "JsonObjectWrapper.h"
#include "Math/Box.h"
#include "Math/IntPoint.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/Optional.h"
#include "RenderProbeProfileSettings.h"
#include "RenderProbeTransform.h"

#include "RenderProbeJob.generated.h"

UENUM(BlueprintType, meta = (ToolTip = "How a camera is positioned."))
enum class ERenderProbeCameraMode : uint8
{
	FitBounds UMETA(ToolTip = "The camera looks at the subject from yaw and pitch, at the distance where the subject's bounding sphere fills the view. A skeletal mesh uses the mesh asset's reference-pose bounds, not its physics asset bodies."),
	Explicit UMETA(ToolTip = "The camera uses location and rotation as given."),
};

UENUM(BlueprintType, meta = (ToolTip = "Tolerance preset of an image comparison."))
enum class ERenderProbeTolerance : uint8
{
	Zero UMETA(ToolTip = "Any pixel difference counts."),
	Low UMETA(ToolTip = "Small per-channel and brightness differences are ignored."),
	AntiAliasing UMETA(ToolTip = "Differences along anti-aliased edges are ignored."),
	Colors UMETA(ToolTip = "Color differences are ignored; only brightness counts."),
};

USTRUCT(BlueprintType, meta = (ToolTip = "Where the scene profile of a job comes from. Exactly one of asset and settings must be given."))
struct RENDERPROBE_API FRenderProbeProfileSource
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Asset path of a RenderProbeProfile data asset. Empty means not given."))
	FString Asset;

	UPROPERTY(EditAnywhere, Category = "RenderProbe", meta = (ToolTip = "Inline scene profile settings. Absent means not given."))
	TOptional<FRenderProbeProfileSettings> Settings;
};

UENUM(BlueprintType, meta = (ToolTip = "How the captures of a subject draw Niagara systems: the subject's own and those of the environment levels."))
enum class ERenderProbeNiagaraVisibility : uint8
{
	Include UMETA(ToolTip = "Niagara systems are drawn with the rest of the scene."),
	Exclude UMETA(ToolTip = "Niagara systems are not drawn."),
	Only UMETA(ToolTip = "Only Niagara systems are drawn among the scene's primitives. The sky atmosphere, lights and sky light are not primitives, so the sky and the lighting stay."),
};

USTRUCT(BlueprintType, meta = (ToolTip = "The moments a job captures: from startSeconds to endSeconds (both included) every stepSeconds. Niagara systems advance from 0 in ticks of simulationStepSeconds, and materials read the same time."))
struct RENDERPROBE_API FRenderProbeTimeline
{
	GENERATED_BODY()

	static constexpr double DefaultSimulationStepSeconds = 1.0 / 60.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ClampMin = "0", ToolTip = "First moment in seconds. Must be finite, not negative, and a whole multiple of simulationStepSeconds."))
	double StartSeconds = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ClampMin = "0", ToolTip = "Last moment in seconds. Must not be less than startSeconds. Equal to startSeconds means one moment, and stepSeconds is not read."))
	double EndSeconds = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ClampMin = "0", ToolTip = "Seconds between moments. When endSeconds is greater than startSeconds, must be positive, endSeconds - startSeconds must be a whole multiple of it, and every moment must be a whole multiple of simulationStepSeconds."))
	double StepSeconds = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ClampMin = "0", ToolTip = "Seconds of one Niagara simulation tick. Must be positive. Defaults to 1/60."))
	double SimulationStepSeconds = DefaultSimulationStepSeconds;
};

USTRUCT(BlueprintType, meta = (ToolTip = "A camera every subject with a mesh or a Niagara system is captured from."))
struct RENDERPROBE_API FRenderProbeCamera
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Camera name. Only A-Z, a-z, 0-9, '_' and '-'; must not contain '__'; unique among cameras. Used in output file names."))
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "How the camera is positioned."))
	ERenderProbeCameraMode Mode = ERenderProbeCameraMode::FitBounds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "FitBounds mode: yaw in degrees around the subject."))
	float Yaw = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "FitBounds mode: pitch in degrees; negative looks down at the subject."))
	float Pitch = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Horizontal field of view in degrees."))
	float Fov = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Explicit mode: camera location, as {x, y, z}."))
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Explicit mode: camera rotation in degrees, as {pitch, yaw, roll}."))
	FRotator Rotation = FRotator::ZeroRotator;
};

USTRUCT(BlueprintType, meta = (ToolTip = "A subject: a mesh with material overrides, a Niagara system, both, or materials alone for statistics."))
struct RENDERPROBE_API FRenderProbeItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Subject name. Only A-Z, a-z, 0-9, '_' and '-'; must not contain '__'; unique among items. Captures are written to <outputDir>/<item>__<camera>__f<moment index>.png, and with more than one moment the sheet to <outputDir>/<item>__<camera>__sheet.png."))
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Static or skeletal mesh asset path. Skeletal meshes are shown in reference pose. Empty means no mesh. Without a mesh and a Niagara system nothing is rendered, stats must be true, and the item cannot be a compare target."))
	FString Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Niagara system asset path, placed like the mesh. Empty means no Niagara system."))
	FString Niagara;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Any JSON object: Niagara user parameter name (with or without 'User.') to value. Numbers for float and int (whole), true or false for bool, arrays of numbers for vec2, vec3, vec4, position (3) and color (linear RGB or RGBA), an entry name or a number for an enum, and an asset path for material, static mesh, texture and object parameters. A missing name or a value of the wrong type leaves the subject uncaptured with an InvalidNiagaraParameter diagnostic."))
	FJsonObjectWrapper NiagaraParameters;

	UPROPERTY(EditAnywhere, Category = "RenderProbe", meta = (ToolTip = "Box a fitBounds camera frames for the Niagara system, as {min, max} in centimeters relative to the subject's placement. Absent means the system's fixed bounds, or else the union of its emitters' fixed bounds when every emitter has them."))
	TOptional<FBox> NiagaraBounds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "How this subject's captures draw Niagara systems, the subject's own and those of the environment levels."))
	ERenderProbeNiagaraVisibility NiagaraVisibility = ERenderProbeNiagaraVisibility::Include;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Material asset paths. With a mesh, the key is a slot index or slot name and the material overrides that slot. Without a mesh, the key is a label used in the result."))
	TMap<FString, FString> Materials;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Mesh transform relative to the profile's subject placement."))
	FRenderProbeTransform Transform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Whether the result reports shader statistics for the material of every slot (or every label without a mesh)."))
	bool bStats = false;
};

USTRUCT(BlueprintType, meta = (ToolTip = "A comparison of two subjects' captures, per camera and moment."))
struct RENDERPROBE_API FRenderProbeCompare
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Comparison name. Only A-Z, a-z, 0-9, '_' and '-'; must not contain '__'; unique among comparisons. Difference images are written to <outputDir>/diff/<compare>__<camera>__f<moment index>.png."))
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Name of the first subject. Must be an item with a mesh or a Niagara system."))
	FString A;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Name of the second subject. Must be an item with a mesh or a Niagara system."))
	FString B;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Tolerance preset used for this comparison and for its determinism check."))
	ERenderProbeTolerance Tolerance = ERenderProbeTolerance::Low;
};

USTRUCT(BlueprintType, meta = (ToolTip = "A render job: scene profile, cameras, subjects and comparisons."))
struct RENDERPROBE_API FRenderProbeJob
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Scene profile source."))
	FRenderProbeProfileSource Profile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Absolute output directory. Captures, difference images and result.json are written here."))
	FString OutputDir;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Capture resolution in pixels, as {x, y}."))
	FIntPoint Resolution = FIntPoint(1024, 1024);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ClampMin = "0", ToolTip = "Upper limit in seconds for waiting on shader compilation and streaming. Past it, the affected work is skipped with a timeout diagnostic."))
	double WaitTimeoutSeconds = 600.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Moments every subject is captured at. Defaults to one moment at 0 seconds."))
	FRenderProbeTimeline Timeline;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Cameras every subject with a mesh or a Niagara system is captured from."))
	TArray<FRenderProbeCamera> Cameras;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Subjects."))
	TArray<FRenderProbeItem> Items;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RenderProbe", meta = (ToolTip = "Comparisons between subjects."))
	TArray<FRenderProbeCompare> Compare;
};
