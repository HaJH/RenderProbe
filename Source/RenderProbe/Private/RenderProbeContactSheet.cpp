// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeContactSheet.h"

#include "Math/Color.h"

namespace RenderProbeContactSheet
{
	FIntPoint GetGrid(const int32 FrameCount)
	{
		check(FrameCount > 0);
		const int32 Columns = FMath::CeilToInt32(FMath::Sqrt(static_cast<double>(FrameCount)));
		const int32 Rows = FMath::DivideAndRoundUp(FrameCount, Columns);
		return FIntPoint(Columns, Rows);
	}

	FIntRect GetCell(const int32 FrameIndex, const int32 FrameCount, const FIntPoint SheetSize)
	{
		const FIntPoint Grid = GetGrid(FrameCount);
		const FIntPoint CellSize(SheetSize.X / Grid.X, SheetSize.Y / Grid.Y);
		const FIntPoint Min((FrameIndex % Grid.X) * CellSize.X, (FrameIndex / Grid.X) * CellSize.Y);
		return FIntRect(Min, Min + CellSize);
	}

	FImage Make(const TConstArrayView<FImage> Frames, const FIntPoint SheetSize)
	{
		FImage Sheet;
		Sheet.Init(SheetSize.X, SheetSize.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		TArrayView64<FColor> SheetPixels = Sheet.AsBGRA8();
		for (FColor& Pixel : SheetPixels)
		{
			Pixel = FColor::Black;
		}

		for (int32 FrameIndex = 0; FrameIndex < Frames.Num(); ++FrameIndex)
		{
			const FIntRect Cell = GetCell(FrameIndex, Frames.Num(), SheetSize);
			checkf(Cell.Width() > 0 && Cell.Height() > 0, TEXT("sheet size %dx%d is too small for %d frames"), SheetSize.X, SheetSize.Y, Frames.Num());
			FImage Scaled;
			FImageCore::ResizeImageAllocDest(Frames[FrameIndex], Scaled, Cell.Width(), Cell.Height(), ERawImageFormat::BGRA8, EGammaSpace::sRGB,
				FImageCore::EResizeImageFilter::Box);
			const TArrayView64<FColor> ScaledPixels = Scaled.AsBGRA8();
			for (int32 Y = 0; Y < Cell.Height(); ++Y)
			{
				for (int32 X = 0; X < Cell.Width(); ++X)
				{
					SheetPixels[static_cast<int64>(Cell.Min.Y + Y) * SheetSize.X + Cell.Min.X + X] = ScaledPixels[static_cast<int64>(Y) * Cell.Width() + X];
				}
			}
		}
		return Sheet;
	}
}
