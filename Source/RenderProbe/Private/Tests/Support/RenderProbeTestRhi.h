// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_AUTOMATION_TESTS

#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RHIGlobals.h"

namespace RenderProbeTestRhi
{
	inline constexpr const TCHAR* NoRhiWarning = TEXT("Skipped without a verdict: this test judges rendering and the process runs without an RHI (-nullrhi). Run it in an editor that renders.");
	inline constexpr const TCHAR* CanRenderWarning = TEXT("Skipped without a verdict: this test judges a process that never renders and this process can render. Run it with -nullrhi.");

	inline bool CanNeverRender(FAutomationTestBase& Test)
	{
		if (!FApp::CanEverRender())
		{
			return true;
		}
		Test.AddWarning(CanRenderWarning);
		return false;
	}

	inline bool CanRender(FAutomationTestBase& Test)
	{
		if (!GUsingNullRHI)
		{
			return true;
		}
		Test.AddWarning(NoRhiWarning);
		return false;
	}
}

#endif
