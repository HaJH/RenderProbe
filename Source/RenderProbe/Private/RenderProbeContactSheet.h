// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ImageCore.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"

namespace RenderProbeContactSheet
{
	FIntPoint GetGrid(int32 FrameCount);

	FIntRect GetCell(int32 FrameIndex, int32 FrameCount, FIntPoint SheetSize);

	FImage Make(TConstArrayView<FImage> Frames, FIntPoint SheetSize);
}
