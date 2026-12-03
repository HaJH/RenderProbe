// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeOutputPaths.h"

#include "Misc/Paths.h"

namespace RenderProbeOutputPaths
{
	static constexpr const TCHAR* ImageExtension = TEXT(".png");
	static constexpr const TCHAR* DiffDirectoryName = TEXT("diff");
	static constexpr const TCHAR* ResultFileName = TEXT("result.json");
	static constexpr const TCHAR* TimeIndexPrefix = TEXT("f");
	static constexpr const TCHAR* SheetSuffix = TEXT("sheet");
	static constexpr TCHAR PaddingDigit = TEXT('0');

	static FString TimeLabel(const int32 TimeIndex, const int32 TimeCount)
	{
		const int32 Digits = FString::FromInt(TimeCount).Len();
		FString Index = FString::FromInt(TimeIndex);
		while (Index.Len() < Digits)
		{
			Index.InsertAt(0, PaddingDigit);
		}
		return TimeIndexPrefix + Index;
	}

	static FString ImageFileName(const FString& SubjectName, const FString& CameraName, const FString& Suffix)
	{
		return SubjectName + NameSeparator + CameraName + NameSeparator + Suffix + ImageExtension;
	}

	FString CapturePath(const FString& OutputDir, const FString& ItemName, const FString& CameraName, const int32 TimeIndex, const int32 TimeCount)
	{
		return FPaths::Combine(OutputDir, ImageFileName(ItemName, CameraName, TimeLabel(TimeIndex, TimeCount)));
	}

	FString DiffPath(const FString& OutputDir, const FString& CompareName, const FString& CameraName, const int32 TimeIndex, const int32 TimeCount)
	{
		return FPaths::Combine(OutputDir, DiffDirectoryName, ImageFileName(CompareName, CameraName, TimeLabel(TimeIndex, TimeCount)));
	}

	FString SheetPath(const FString& OutputDir, const FString& ItemName, const FString& CameraName)
	{
		return FPaths::Combine(OutputDir, ImageFileName(ItemName, CameraName, SheetSuffix));
	}

	FString ResultPath(const FString& OutputDir)
	{
		return FPaths::Combine(OutputDir, ResultFileName);
	}
}
