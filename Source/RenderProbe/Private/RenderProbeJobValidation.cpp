// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeJobValidation.h"

#include "Misc/Optional.h"
#include "RenderProbeContactSheet.h"
#include "RenderProbeJob.h"
#include "RenderProbeOutputPaths.h"
#include "RenderProbeTimeline.h"

namespace RenderProbeJobValidation
{
	static constexpr double MinFitBoundsFov = 0.0;
	static constexpr double MaxFitBoundsFov = 180.0;

	static void AddInvalidJob(TArray<FRenderProbeDiagnostic>& OutDiagnostics, FString Detail)
	{
		OutDiagnostics.Add(FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::InvalidJob, FString(), MoveTemp(Detail)));
	}

	static bool IsAllowedNameCharacter(const TCHAR Character)
	{
		return (Character >= TEXT('A') && Character <= TEXT('Z'))
			|| (Character >= TEXT('a') && Character <= TEXT('z'))
			|| (Character >= TEXT('0') && Character <= TEXT('9'))
			|| Character == TEXT('_')
			|| Character == TEXT('-');
	}

	static bool UsesOnlyAllowedCharacters(const FString& Name)
	{
		for (const TCHAR Character : Name)
		{
			if (!IsAllowedNameCharacter(Character))
			{
				return false;
			}
		}
		return true;
	}

	template <typename EntryType>
	static void ValidateListNames(const TCHAR* ListName, const TArray<EntryType>& Entries, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		TArray<FString> SeenNames;
		for (const EntryType& Entry : Entries)
		{
			const FString& Name = Entry.Name;
			if (Name.IsEmpty())
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("%s has an entry with an empty name"), ListName));
				continue;
			}
			if (!UsesOnlyAllowedCharacters(Name))
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("%s name '%s' uses characters other than A-Z, a-z, 0-9, '_' and '-'"), ListName, *Name));
			}
			if (Name.Contains(RenderProbeOutputPaths::NameSeparator, ESearchCase::CaseSensitive))
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("%s name '%s' contains '%s'"), ListName, *Name, RenderProbeOutputPaths::NameSeparator));
			}
			const bool bDuplicate = SeenNames.ContainsByPredicate([&Name](const FString& Seen)
			{
				return Seen.Equals(Name, ESearchCase::CaseSensitive);
			});
			if (bDuplicate)
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("%s name '%s' is used more than once"), ListName, *Name));
			}
			SeenNames.Add(Name);
		}
	}

	static void ValidateProfile(const FRenderProbeProfileSource& Profile, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		const bool bHasAsset = !Profile.Asset.IsEmpty();
		const bool bHasSettings = Profile.Settings.IsSet();
		if (bHasAsset && bHasSettings)
		{
			AddInvalidJob(OutDiagnostics, TEXT("profile has both asset and settings; give exactly one"));
		}
		else if (!bHasAsset && !bHasSettings)
		{
			AddInvalidJob(OutDiagnostics, TEXT("profile has neither asset nor settings; give exactly one"));
		}
	}

	static void ValidateResolution(const FIntPoint& Resolution, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		if (Resolution.X <= 0 || Resolution.Y <= 0)
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("resolution %dx%d is not positive on both axes"), Resolution.X, Resolution.Y));
		}
	}

	static bool ValidateTimelineValues(const FRenderProbeTimeline& Timeline, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		const int32 DiagnosticCount = OutDiagnostics.Num();
		const bool bFinite = FMath::IsFinite(Timeline.StartSeconds) && FMath::IsFinite(Timeline.EndSeconds) && FMath::IsFinite(Timeline.StepSeconds)
			&& FMath::IsFinite(Timeline.SimulationStepSeconds);
		if (!bFinite)
		{
			AddInvalidJob(OutDiagnostics, TEXT("timeline has a value that is not finite"));
			return false;
		}
		if (Timeline.StartSeconds < 0.0)
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("timeline startSeconds %g is negative"), Timeline.StartSeconds));
		}
		if (Timeline.EndSeconds < Timeline.StartSeconds)
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("timeline endSeconds %g is less than startSeconds %g"), Timeline.EndSeconds, Timeline.StartSeconds));
		}
		if (Timeline.SimulationStepSeconds <= 0.0)
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("timeline simulationStepSeconds %g is not positive"), Timeline.SimulationStepSeconds));
		}
		if (Timeline.StartSeconds < Timeline.EndSeconds)
		{
			if (Timeline.StepSeconds <= 0.0)
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("timeline stepSeconds %g is not positive while endSeconds is greater than startSeconds"), Timeline.StepSeconds));
			}
			else if (!RenderProbeTimeline::IsWholeMultiple(Timeline.EndSeconds - Timeline.StartSeconds, Timeline.StepSeconds))
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("timeline endSeconds - startSeconds (%g) is not a whole multiple of stepSeconds %g"),
					Timeline.EndSeconds - Timeline.StartSeconds, Timeline.StepSeconds));
			}
		}
		return OutDiagnostics.Num() == DiagnosticCount;
	}

	static TOptional<int32> ValidateTimeline(const FRenderProbeTimeline& Timeline, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		if (!ValidateTimelineValues(Timeline, OutDiagnostics))
		{
			return {};
		}
		const TArray<double> Times = RenderProbeTimeline::GetTimes(Timeline);
		for (const double Time : Times)
		{
			if (!RenderProbeTimeline::IsWholeMultiple(Time, Timeline.SimulationStepSeconds))
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("timeline moment %g is not a whole multiple of simulationStepSeconds %g"),
					Time, Timeline.SimulationStepSeconds));
				return {};
			}
		}
		return Times.Num();
	}

	static void ValidateSheetResolution(const FIntPoint& Resolution, const int32 TimeCount, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		if (TimeCount <= 1 || Resolution.X <= 0 || Resolution.Y <= 0)
		{
			return;
		}
		const FIntPoint Grid = RenderProbeContactSheet::GetGrid(TimeCount);
		if (Resolution.X < Grid.X || Resolution.Y < Grid.Y)
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("resolution %dx%d is smaller than the %dx%d contact sheet grid of %d timeline moments"),
				Resolution.X, Resolution.Y, Grid.X, Grid.Y, TimeCount));
		}
	}

	static bool IsCapturedItem(const FRenderProbeItem& Item)
	{
		return !Item.Mesh.IsEmpty() || !Item.Niagara.IsEmpty();
	}

	static void ValidateCameraFovs(const TArray<FRenderProbeCamera>& Cameras, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		for (const FRenderProbeCamera& Camera : Cameras)
		{
			if (Camera.Mode == ERenderProbeCameraMode::FitBounds && (Camera.Fov <= MinFitBoundsFov || Camera.Fov >= MaxFitBoundsFov))
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("camera '%s' fov %g is outside (%g, %g) for fitBounds"),
					*Camera.Name, Camera.Fov, MinFitBoundsFov, MaxFitBoundsFov));
			}
		}
	}

	static const FRenderProbeItem* FindItem(const FRenderProbeJob& Job, const FString& ItemName)
	{
		return Job.Items.FindByPredicate([&ItemName](const FRenderProbeItem& Item)
		{
			return Item.Name.Equals(ItemName, ESearchCase::CaseSensitive);
		});
	}

	static void ValidateCompareTarget(const FRenderProbeJob& Job, const FRenderProbeCompare& Compare, const FString& TargetName, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		const FRenderProbeItem* Target = FindItem(Job, TargetName);
		if (!Target)
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("compare '%s' refers to item '%s', which is not in items"), *Compare.Name, *TargetName));
		}
		else if (!IsCapturedItem(*Target))
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("compare '%s' refers to item '%s', which has no mesh and no Niagara system"), *Compare.Name, *TargetName));
		}
	}

	static void ValidateItemsAndCompares(const FRenderProbeJob& Job, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		for (const FRenderProbeItem& Item : Job.Items)
		{
			if (!IsCapturedItem(Item) && !Item.bStats)
			{
				AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("item '%s' has no mesh, no Niagara system and stats is false, so it would produce nothing"), *Item.Name));
			}
		}

		for (const FRenderProbeCompare& Compare : Job.Compare)
		{
			ValidateCompareTarget(Job, Compare, Compare.A, OutDiagnostics);
			ValidateCompareTarget(Job, Compare, Compare.B, OutDiagnostics);
		}
	}

	static void AddOutputPath(TMap<FString, FString>& PathsByLowerCase, const FString& Path, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		const FString LowerCasePath = Path.ToLower();
		if (const FString* Existing = PathsByLowerCase.Find(LowerCasePath))
		{
			AddInvalidJob(OutDiagnostics, FString::Printf(TEXT("output paths collide ignoring case: '%s' and '%s'"), **Existing, *Path));
			return;
		}
		PathsByLowerCase.Add(LowerCasePath, Path);
	}

	static void ValidateOutputPaths(const FRenderProbeJob& Job, const int32 TimeCount, TArray<FRenderProbeDiagnostic>& OutDiagnostics)
	{
		static constexpr int32 FirstTimeIndex = 0;
		TMap<FString, FString> PathsByLowerCase;
		for (const FRenderProbeItem& Item : Job.Items)
		{
			if (!IsCapturedItem(Item))
			{
				continue;
			}
			for (const FRenderProbeCamera& Camera : Job.Cameras)
			{
				AddOutputPath(PathsByLowerCase, RenderProbeOutputPaths::CapturePath(Job.OutputDir, Item.Name, Camera.Name, FirstTimeIndex, TimeCount), OutDiagnostics);
				if (TimeCount > 1)
				{
					AddOutputPath(PathsByLowerCase, RenderProbeOutputPaths::SheetPath(Job.OutputDir, Item.Name, Camera.Name), OutDiagnostics);
				}
			}
		}
		for (const FRenderProbeCompare& Compare : Job.Compare)
		{
			for (const FRenderProbeCamera& Camera : Job.Cameras)
			{
				AddOutputPath(PathsByLowerCase, RenderProbeOutputPaths::DiffPath(Job.OutputDir, Compare.Name, Camera.Name, FirstTimeIndex, TimeCount), OutDiagnostics);
			}
		}
	}

	TArray<FRenderProbeDiagnostic> Validate(const FRenderProbeJob& Job)
	{
		TArray<FRenderProbeDiagnostic> Diagnostics;

		ValidateProfile(Job.Profile, Diagnostics);
		if (Job.OutputDir.IsEmpty())
		{
			AddInvalidJob(Diagnostics, TEXT("outputDir is empty"));
		}
		ValidateResolution(Job.Resolution, Diagnostics);
		const TOptional<int32> TimeCount = ValidateTimeline(Job.Timeline, Diagnostics);
		ValidateCameraFovs(Job.Cameras, Diagnostics);
		ValidateListNames(TEXT("items"), Job.Items, Diagnostics);
		ValidateListNames(TEXT("cameras"), Job.Cameras, Diagnostics);
		ValidateListNames(TEXT("compare"), Job.Compare, Diagnostics);
		ValidateItemsAndCompares(Job, Diagnostics);
		if (TimeCount.IsSet())
		{
			ValidateSheetResolution(Job.Resolution, TimeCount.GetValue(), Diagnostics);
			ValidateOutputPaths(Job, TimeCount.GetValue(), Diagnostics);
		}

		return Diagnostics;
	}
}
