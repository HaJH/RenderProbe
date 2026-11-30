// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_AUTOMATION_TESTS

#include "Engine/StaticMesh.h"
#include "Math/Vector.h"
#include "RenderProbeProfileSettings.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"

namespace RenderProbeTestFloor
{
	inline constexpr const TCHAR* PlaneMeshPath = TEXT("/Engine/BasicShapes/Plane.Plane");
	/** Half the edge of the engine's basic cube, so the plane touches the bottom of a cube placed at the origin. */
	inline constexpr double Height = -50.0;
	inline constexpr double Scale = 20.0;

	inline void PlacePlaneUnderCube(FRenderProbeRigSettings& Rig)
	{
		Rig.Floor.bEnabled = true;
		Rig.Floor.Mesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(PlaneMeshPath));
		Rig.Floor.Transform.Location = FVector(0.0, 0.0, Height);
		Rig.Floor.Transform.Scale = FVector(Scale, Scale, 1.0);
	}
}

#endif
