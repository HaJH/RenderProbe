// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "ImageCore.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "RenderProbeContactSheet.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeContactSheetTests
{

static constexpr int32 FrameSize = 8;
static constexpr int32 SheetWidth = 60;
static constexpr int32 SheetHeight = 40;

static FImage MakeSolidFrame(const FColor& Color)
{
	FImage Frame;
	Frame.Init(FrameSize, FrameSize, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	for (FColor& Pixel : Frame.AsBGRA8())
	{
		Pixel = Color;
	}
	return Frame;
}

static FColor PixelAt(const FImage& Image, const FIntPoint Point)
{
	return Image.AsBGRA8()[static_cast<int64>(Point.Y) * Image.SizeX + Point.X];
}

TEST_CLASS(RenderProbeContactSheetLayout, "RenderProbe.Unit.Output")
{
	TEST_METHOD(GridHasSquareRootColumnsAndEnoughRows)
	{
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetGrid(1) == FIntPoint(1, 1)));
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetGrid(2) == FIntPoint(2, 1)));
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetGrid(3) == FIntPoint(2, 2)));
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetGrid(4) == FIntPoint(2, 2)));
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetGrid(5) == FIntPoint(3, 2)));
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetGrid(10) == FIntPoint(4, 3)));
	}

	TEST_METHOD(CellsGoRowByRowWithEqualSize)
	{
		const FIntPoint SheetSize(SheetWidth, SheetHeight);
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetCell(0, 5, SheetSize) == FIntRect(0, 0, 20, 20)));
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetCell(2, 5, SheetSize) == FIntRect(40, 0, 60, 20)));
		ASSERT_THAT(IsTrue(RenderProbeContactSheet::GetCell(3, 5, SheetSize) == FIntRect(0, 20, 20, 40)));
	}

	TEST_METHOD(SheetPlacesFramesInTimeOrderAndLeavesRestBlack)
	{
		const FIntPoint SheetSize(SheetWidth, SheetHeight);
		const TArray<FImage> Frames = { MakeSolidFrame(FColor::Red), MakeSolidFrame(FColor::Green), MakeSolidFrame(FColor::Blue) };

		const FImage Sheet = RenderProbeContactSheet::Make(Frames, SheetSize);

		ASSERT_THAT(AreEqual(SheetWidth, static_cast<int32>(Sheet.SizeX)));
		ASSERT_THAT(AreEqual(SheetHeight, static_cast<int32>(Sheet.SizeY)));
		ASSERT_THAT(IsTrue(PixelAt(Sheet, FIntPoint(15, 10)) == FColor::Red));
		ASSERT_THAT(IsTrue(PixelAt(Sheet, FIntPoint(45, 10)) == FColor::Green));
		ASSERT_THAT(IsTrue(PixelAt(Sheet, FIntPoint(15, 30)) == FColor::Blue));
		ASSERT_THAT(IsTrue(PixelAt(Sheet, FIntPoint(45, 30)) == FColor::Black));
	}
};

}

#endif
