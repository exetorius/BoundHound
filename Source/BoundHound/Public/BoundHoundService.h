// Copyright (c) 2026 exetorius. Released under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "BoundHoundService.generated.h"

/**
 * Performance & tracing service -- frame-timing triage, Unreal Insights trace capture, trace+log
 * analysis, and trace-attached standalone play.
 *
 * Built for UE 5.9 (UE 5.8 users: the `ue5.8` branch). UE 5.9 ships raw perf data tools -- PerfToolset
 * (stat-unit numbers, the stat frame tree, stat counters, per-pass GPU profile) and the UnrealInsightsMCP
 * trace server -- but no answer to "which thread is the frame bound by?". BoundHound is that judgement
 * layer: the bound verdict + budget gate, frame-cap aware run verdicts, explained hitches, identity-checked
 * baselines, standalone capture and a shareable report. For drill-down below the verdict it routes the
 * agent to Epic's tools rather than duplicating them.
 *
 * Recommended flow: FrameTiming() FIRST (CPU vs GPU bound verdict) -> StartStandalone -> reproduce the
 * workload -> StopStandalone -> Analyse. For a quick in-editor reading start PIE with Epic's
 * EditorAppToolset.StartPIE, not the bare editor viewport. Methods return a JSON string.
 */
UCLASS(BlueprintType)
class BOUNDHOUND_API UBoundHoundService : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Report Game/Render/GPU/RHI thread ms + a CPU-vs-GPU bound verdict and hint for the most recently
	 * rendered frame (the same data as the on-screen "stat unit"). RUN THIS FIRST in any frame-rate
	 * investigation -- optimising the GPU does nothing if the frame is game- or render-thread bound.
	 *
	 * The verdict is robust: when the top two threads are within a small margin it reports the frame as
	 * "contested" with a confidence level rather than declaring a false winner, and it flags when GPU
	 * timing is unavailable (gpu_ms == 0) so you don't trust a CPU verdict that GPU could overturn.
	 *
	 * Also reports a per-thread budget breakdown against a target frame rate: each thread's headroom
	 * against the per-frame budget and a pass/fail gate, so the same call that triages can also guard.
	 * @param TargetFPS Frame-rate budget to gate against (e.g. 60, 120). Defaults to 60.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "BoundHound|Performance")
	static FString FrameTiming(float TargetFPS = 60.0f);

	/**
	 * TEST/VALIDATION HELPER -- deliberately induce a frame hitch on a chosen thread to verify that
	 * FrameTiming's verdict, budget gate and contested detection fire correctly against a KNOWN ground truth.
	 *
	 *   Thread = "game"   -> stall the game thread   `Milliseconds` ms/frame  (expect bound=GameThread)
	 *   Thread = "render" -> stall the render thread `Milliseconds` ms/frame  (expect bound=RenderThread)
	 *   Thread = "both"   -> stall game AND render by the same amount         (expect contested=true)
	 *   Thread = "gpu"    -> supersample via r.ScreenPercentage to force GPU cost, auto-restored after
	 *                        `Frames` frames (scene-dependent best-effort; `Milliseconds` is ignored).
	 *
	 * The CPU paths (game/render/both) are SELF-MEASURING and race-free (issue #17): the stall is applied
	 * synchronously inside the call and timed directly, so the response carries `observed_peak_game_ms` /
	 * `observed_peak_render_ms` and a `verdict_matched_expect` bool. Validate from THIS single response --
	 * do NOT follow up with FrameTiming, whose read runs on the game thread the stall blocks and reliably
	 * lands on a clean frame. The gpu path is async (cost persists across frames), so for it alone read
	 * FrameTiming on a following frame and confirm `expect`. Total CPU blocking is capped (~10 s) for safety.
	 *
	 * @param Thread       "game" (default), "render", "both", or "gpu".
	 * @param Milliseconds Stall size per frame for the CPU threads. Clamped to [1, 5000]. Ignored for gpu.
	 * @param Frames       Consecutive frames to sustain the hitch. Clamped to [1, 600]; CPU frames further
	 *                     capped so total synchronous stall stays under ~10 s. Use >1 to simulate jitter.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString ForceHitch(const FString& Thread = TEXT("game"), float Milliseconds = 250.0f, int32 Frames = 1);

	/**
	 * Render a self-contained HTML performance report from the current verdict and the most recent capture,
	 * and write it to <Project>/Saved/BoundHound/report_<timestamp>.html -- a shareable "printout" you can
	 * open in any browser, screenshot, or hand to the team. Pulls the live FrameTiming verdict + budget and
	 * (when a trace/log is available) the Analyse frame stats, worst frames and PSO hitches, then builds a
	 * data-driven "fix in this order" list -- each fix carries the concrete stat/console commands to run and
	 * a link to the matching Unreal Engine docs. No external assets (CSS is inlined), so the file is portable.
	 *
	 * @param Title  Heading for the report. Defaults to "BoundHound Performance Report".
	 * @param Source "trace", "logs", or "both" (default) -- which capture to summarise, same as Analyse.
	 * @param File   Optional trace/log override; empty uses the last trace started/stopped.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Write"), Category = "BoundHound|Performance")
	static FString Report(const FString& Title = TEXT("BoundHound Performance Report"),
	                      const FString& Source = TEXT("both"), const FString& File = TEXT(""));

	/**
	 * Start an Unreal Insights trace to file.
	 * @param Name Trace file name (without extension).
	 * @param Channels Comma-separated trace channels; empty uses the default set (frame,cpu,gpu,log,...).
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString StartTrace(const FString& Name = TEXT("mcp_capture"), const FString& Channels = TEXT(""));

	/** Stop the active trace. Returns the trace file path and size. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString StopTrace();

	/** Report whether a trace is active and which channels are enabled. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "BoundHound|Performance")
	static FString GetTraceStatus();

	/** Drop a named bookmark in the active trace. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString Bookmark(const FString& Name);

	/** Begin a named region in the active trace. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString RegionStart(const FString& Name);

	/** End a named region in the active trace. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString RegionEnd(const FString& Name);

	/**
	 * Read back a trace and/or the log and return a perf summary (frame stats, worst frames, notable
	 * log lines, hitches).
	 * @param Source "trace", "logs", or "both" (default).
	 * @param File Optional override path; empty uses the last trace started/stopped.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "BoundHound|Performance")
	static FString Analyse(const FString& Source = TEXT("both"), const FString& File = TEXT(""));

	/**
	 * Launch the game as a separate standalone process with a trace attached (representative readings
	 * that the editor viewport can't give). Writes the trace, its own log and a CSV capture of per-frame
	 * thread times, all named <Name>_<timestamp>.
	 * @param Name Run name (spaces/commas become '_').
	 * @param Channels Trace channels; empty uses the default set.
	 * @param ResX Window/screen width; 0 keeps the editor's Play settings. Fix it to compare runs.
	 * @param ResY Window/screen height; 0 derives it from ResX at 16:9 (or keeps the editor's if both are 0).
	 * @param bFullscreen true launches fullscreen (r.FullScreenMode decides exclusive vs windowed-fullscreen).
	 * @param ExtraArgs Extra launch switches on the same launch path, for an A/B: "-dpcvars=r.Foo=0,r.Bar=1".
	 *                  Switches BoundHound sets itself (-tracefile, -abslog, -ExecCmds, -ResX...) are refused.
	 * Returns instance_id: the run's -InstanceId, so UnrealInsightsMCP's trace_targets can find it live.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString StartStandalone(const FString& Name = TEXT("standalone_capture"), const FString& Channels = TEXT(""),
		int32 ResX = 0, int32 ResY = 0, bool bFullscreen = false, const FString& ExtraArgs = TEXT(""));

	/** Stop the standalone process and finalise its trace/log. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString StopStandalone();

	/**
	 * Launch a PACKAGED build of the game with a capture attached: the same trace, log and CSV a standalone
	 * run gets, plus -messaging and a known -InstanceId. Package a Test build: it runs like Shipping (same
	 * optimisations, no editor) but keeps trace, the CSV profiler and logging, which Shipping compiles out.
	 * @param ExePath   The packaged game's .exe (the root launcher or the one under <Project>/Binaries/Win64).
	 * @param Name      Run name (spaces/commas become '_').
	 * @param Channels  Trace channels; empty uses the default set.
	 * @param ResX      Window/screen width; 0 keeps the game's own settings.
	 * @param ResY      Window/screen height; 0 derives it from ResX at 16:9.
	 * @param bFullscreen true launches fullscreen.
	 * @param ExtraArgs Extra switches, e.g. "-dpcvars=r.Foo=0" for an A/B (BoundHound's own are refused).
	 * @param Map       Optional map to open, e.g. "/Game/Maps/FirstEncounter/Rendlesham"; empty = the game's default.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString StartPackaged(const FString& ExePath, const FString& Name = TEXT("packaged_capture"), const FString& Channels = TEXT(""),
		int32 ResX = 0, int32 ResY = 0, bool bFullscreen = false, const FString& ExtraArgs = TEXT(""), const FString& Map = TEXT(""));

	/** Close the packaged game (as closing its window does; killed after 15 s), copy its CSV next to the trace, start the analysis. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Execute"), Category = "BoundHound|Performance")
	static FString StopPackaged();

	/** Report whether a standalone session is running and which trace/log it is writing. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "BoundHound|Performance")
	static FString GetStandaloneStatus();

	/**
	 * Save a run as a named baseline (<Project>/Saved/BoundHound/baselines/<Name>.json): its numbers (frame
	 * stats, per-thread medians / p95, spikes, PSO hitches) and what it ran on (engine, platform, config,
	 * GPU, resolution, map, frame cap), so a later run can be compared against it with CompareBaseline.
	 * @param Name     Baseline name (letters, digits, - _ .). Saving again overwrites it.
	 * @param Scenario Your label for the workload ("arena wave 3, 2 min"). BoundHound can't verify two runs
	 *                 did the same work, so it reports this label as your claim and warns when they differ.
	 * @param Source   "capture" (default): a standalone run's analysis (File, or the last trace).
	 *                 "live": the current FrameTiming frame (one frame, noisy).
	 * @param File     For "capture": the trace or log to use; empty = the last trace.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Write"), Category = "BoundHound|Performance")
	static FString SaveBaseline(const FString& Name = TEXT("default"), const FString& Scenario = TEXT(""),
	                            const FString& Source = TEXT("capture"), const FString& File = TEXT(""));

	/**
	 * Compare a run against a saved baseline: per metric baseline / current / delta / delta %, which ones
	 * changed beyond noise, and whether the bound verdict changed. Factual deltas only, no causes. Refuses
	 * (BASELINE_MISMATCH) when the engine version, platform, build config, project or kind differ, unless
	 * Force; warns when the GPU, resolution, map, frame cap or scenario label differ.
	 * @param Name   Baseline to compare against.
	 * @param Source "capture" (default) or "live", as in SaveBaseline. Must match the baseline's kind.
	 * @param File   For "capture": the trace or log of the run to compare; empty = the last trace.
	 * @param bForce Compare even across a hard mismatch (the deltas then compare different setups).
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "BoundHound|Performance")
	static FString CompareBaseline(const FString& Name = TEXT("default"), const FString& Source = TEXT("capture"),
	                               const FString& File = TEXT(""), bool bForce = false);

	/**
	 * Memory / VRAM reading to go with the compute verdict: system RAM and this process, VRAM used vs the
	 * OS/driver budget (and anything demoted to system memory), the texture streaming pool, and a pressure
	 * verdict ("none" / "warn" / "critical") with an issue + lever for each problem found. Reads the editor
	 * process (PIE included); for the game alone use a standalone capture (analyse() memory_over_run).
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "BoundHound|Performance")
	static FString MemStats();

	/** List the saved baselines: name, kind, scenario, created, verdict. */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Read"), Category = "BoundHound|Performance")
	static FString ListBaselines();
};
