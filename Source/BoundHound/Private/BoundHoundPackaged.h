// Copyright (c) 2026 exetorius. Released under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Paths.h"

// Capturing a packaged build (a Test build: Shipping-like code, but trace, the CSV profiler and logging are
// still compiled in). The editor launches the game's exe with the same capture switches a standalone run
// gets, then gathers its files so analyse() pairs them as usual. Pure, so the rules are unit-testable.
namespace BoundHoundPackaged
{
	// The packaged exe's build configuration from its name: "Corvus-Win64-Test.exe" -> "Test". A bare
	// "Corvus.exe" is the Development build (or the root launcher stub, see ResolveGameExe).
	inline FString ConfigFromExe(const FString& ExePath)
	{
		const FString Base = FPaths::GetBaseFilename(ExePath);
		for (const TCHAR* C : { TEXT("Test"), TEXT("Shipping"), TEXT("DebugGame"), TEXT("Debug") })
		{
			if (Base.EndsWith(FString(TEXT("-")) + C, ESearchCase::IgnoreCase)) return C;
		}
		return TEXT("Development");
	}

	// The project name a packaged exe belongs to: "Corvus-Win64-Test.exe" -> "Corvus".
	inline FString ProjectFromExe(const FString& ExePath)
	{
		FString Base = FPaths::GetBaseFilename(ExePath);
		FString Left;
		return Base.Split(TEXT("-"), &Left, nullptr) ? Left : Base;
	}

	// The configuration a run really was, from its log ("LogInit: Build Configuration: Shipping"). The exe
	// name can't be trusted: a project can stage its Shipping exe undecorated (Corvus.exe). Empty if absent.
	inline FString ConfigFromLog(const FString& LogText)
	{
		static const TCHAR* Marker = TEXT("Build Configuration: ");
		const int32 At = LogText.Find(Marker);
		if (At == INDEX_NONE) return FString();
		int32 I = At + FCString::Strlen(Marker), End = I;
		while (End < LogText.Len() && FChar::IsAlnum(LogText[End])) ++End;
		return LogText.Mid(I, End - I);
	}

	// What a configuration can capture. Shipping compiles trace, the CSV profiler and logging out unless
	// the target opts back in (bEnableTrace, CSV_PROFILER_ENABLE_IN_SHIPPING, bUseLoggingInShipping).
	inline FString ConfigWarning(const FString& Config)
	{
		if (Config == TEXT("Shipping"))
			return TEXT("Shipping builds compile out trace, the CSV profiler and logging unless the Target.cs opts back in (bEnableTrace = true, bUseLoggingInShipping = true, GlobalDefinitions CSV_PROFILER_ENABLE_IN_SHIPPING=1). Package a Test build instead: it runs like Shipping but keeps all three.");
		if (Config == TEXT("Debug") || Config == TEXT("DebugGame"))
			return TEXT("A Debug / DebugGame build is unoptimised: its timings don't represent the game. Package a Test build for numbers you'd act on.");
		if (Config == TEXT("Development"))
			return TEXT("A Development build keeps extra checks and stats, so it runs slower than Shipping. Package a Test build for near-Shipping numbers.");
		return FString();
	}

	// The capture switches every BoundHound-launched run gets: trace to a named file, its own log, a CSV
	// capture named after the trace, and a known -InstanceId so UnrealInsightsMCP's trace_targets finds it.
	// bMessaging adds -messaging (the editor's standalone launch already passes it; a packaged exe needs it).
	inline FString CaptureArgs(const FString& Channels, const FString& TracePath, const FString& LogFilePath,
	                           const FString& CsvName, const FString& InstanceId, bool bMessaging)
	{
		FString Args = FString::Printf(
			TEXT("-trace=%s -tracefile=\"%s\" -abslog=\"%s\" -ExecCmds=\"CsvProfile StartFile=%s, CsvProfile Start\" -InstanceId=%s"),
			*Channels, *TracePath, *LogFilePath, *CsvName, *InstanceId);
		if (bMessaging) Args += TEXT(" -messaging");
		return Args;
	}

	// A packaged Windows game is "<Root>/Corvus.exe" (a small launcher stub that starts the real exe and
	// exits or waits) plus "<Root>/Corvus/Binaries/Win64/Corvus[-Win64-Test].exe". Tracking the stub would
	// track the wrong process, so launch the real exe. Given the candidates under <Root>/*/Binaries/Win64/,
	// pick the one belonging to the stub's project. Returns the input when it already is the real exe.
	inline FString ResolveGameExe(const FString& ExePath, const TArray<FString>& InnerExes)
	{
		if (FPaths::GetPath(ExePath).EndsWith(TEXT("Binaries/Win64"), ESearchCase::IgnoreCase)
			|| FPaths::GetPath(ExePath).EndsWith(TEXT("Binaries\\Win64"), ESearchCase::IgnoreCase))
		{
			return ExePath;
		}
		const FString Project = ProjectFromExe(ExePath);
		for (const FString& Inner : InnerExes)
		{
			const FString Base = FPaths::GetBaseFilename(Inner);
			if (Base.StartsWith(TEXT("CrashReportClient"), ESearchCase::IgnoreCase)) continue;
			if (ProjectFromExe(Inner).Equals(Project, ESearchCase::IgnoreCase)) return Inner;
		}
		return ExePath;
	}

	// Where a packaged game's CSV capture can land: its Saved folder is next to the game
	// (<Root>/<Project>/Saved) unless it saves to the user dir (installed builds, -SaveToUserDir):
	// <UserSettingsDir>/<Project>/Saved. Ordered most likely first.
	inline TArray<FString> CsvSearchDirs(const FString& GameExe, const FString& UserSettingsDir)
	{
		TArray<FString> Dirs;
		const FString Project = ProjectFromExe(GameExe);
		FString Dir = FPaths::GetPath(GameExe);
		// <Root>/<Project>/Binaries/Win64/x.exe -> <Root>/<Project>
		for (int32 I = 0; I < 2 && !Dir.IsEmpty(); ++I) // .../<Project>/Binaries/Win64 -> .../<Project>
		{
			FString Parent = FPaths::GetPath(Dir);
			if (Parent == Dir) break;
			Dir = Parent;
		}
		if (!Dir.IsEmpty()) Dirs.Add(Dir / TEXT("Saved/Profiling/CSV"));
		if (!UserSettingsDir.IsEmpty() && !Project.IsEmpty()) Dirs.Add(UserSettingsDir / Project / TEXT("Saved/Profiling/CSV"));
		return Dirs;
	}
}
