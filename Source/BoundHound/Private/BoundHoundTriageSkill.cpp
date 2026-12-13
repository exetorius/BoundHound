// Copyright (c) 2026 exetorius. Released under the MIT License.

#include "BoundHoundTriageSkill.h"

UBoundHoundTriageSkill::UBoundHoundTriageSkill()
{
	// Shown in ListSkills -- keep it one line so the assistant can decide whether to open the skill.
	Description = TEXT(
		"Frame-rate triage & validation with BoundHound: determine whether the game is CPU (game/render/RHI) "
		"or GPU bound BEFORE optimising, gate against an FPS budget, capture standalone runs and explain "
		"their worst frames, and validate the verdict with deliberately forced hitches.");

	// Read via GetSkills -> GetDetails(). This is the strategy the per-tool descriptions can't carry.
	Instructions = FString(
		TEXT("BoundHound answers 'am I CPU- or GPU-bound?' and explains hitches. All tools return a JSON string.\n")
		TEXT("\n")
		TEXT("# Golden rule\n")
		TEXT("Know the `bound` thread BEFORE suggesting a fix. Optimising the GPU is wasted effort if the frame is game-, render- or RHI-thread bound, and vice-versa.\n")
		TEXT("\n")
		TEXT("# 1. Quick verdict in the editor: frame_timing(target_fps=60)\n")
		TEXT("Start PIE first with Epic's EditorAppToolset.StartPIE (it waits for warmup), give it ~10 s more to settle, park in a representative spot. Read:\n")
		TEXT("- `bound`: GameThread | RenderThread | RHIThread | GPU. `bound_confidence`: clear | moderate | marginal | none -- trust `clear`.\n")
		TEXT("- `contested` / `contested_with`: top two threads within ~10%; treat BOTH as bottlenecks.\n")
		TEXT("- `repeat_read: true`: no new frame since your last call -- the SAME frame again. Frames only advance between calls: take each sample in its own Python call / MCP request; sleeping inside one call does nothing.\n")
		TEXT("- `warming: true`: PIE started under ~10 s ago; the frame is shader/PSO-compile noise. Read again later.\n")
		TEXT("- `pie_running: false`: you are reading the EDITOR viewport, not the game.\n")
		TEXT("- `gpu_ms == 0`: GPU timing unavailable, so a CPU verdict is unconfirmed; confirm with 'r.ScreenPercentage 50'.\n")
		TEXT("- `budget`: per-thread headroom + PASS/FAIL against target_fps.\n")
		TEXT("\n")
		TEXT("# 2. Trustworthy numbers: a standalone run\n")
		TEXT("PIE reuses the editor's warm shader/PSO caches and hides real stalls. For numbers you'd act on:\n")
		TEXT("start_standalone(name, '', res_x=1920, res_y=1080) -> let it run 2+ min past the load (cold loads can take 40 s+) -> stop_standalone() -> analyse('both').\n")
		TEXT("Fix the resolution when you'll compare runs. A/B a cvar with extra_args='-dpcvars=r.Foo=0' (never launch the game by hand: a hand launch reads stale PIE scalability). Don't analyse / compare while a capture runs: it loads the CPU under it. Only one play session at a time: after StopPIE/stop_standalone, END the call before starting another (else PLAY_SESSION_ACTIVE).\n")
		TEXT("Near-Shipping numbers: package a Test build, then start_packaged(exe_path, name, '', 1920, 1080, False, '', map) -> play -> stop_packaged() -> analyse(). Same outputs as a standalone run. Editor standalone numbers are Development + uncooked: compare runs with each other, don't read them as what players get.\n")
		TEXT("analyse() on a standalone run returns:\n")
		TEXT("- `bound`, `bound_confidence`, `thread_split` (median/p95 per thread), `bound_share`: the verdict for the WHOLE run. Prefer it over a PIE frame. `ALTERNATING` in `bound_hint` = the bottleneck moves between threads.\n")
		TEXT("- `worst_frames[]`: each with `top_scopes` (game-thread self time), `log_lines` and `causes` (garbage_collection, sync_load, pso_compile, shader_compile, niagara_compile, level_streaming, game_thread_waiting) with a `lever` each. game_thread_waiting means look at WHAT it waited for (the other causes), not game code.\n")
		TEXT("- `spikes.periodic` + `interval_s`: a stall on a fixed beat; ~61 s = garbage collection. `spikes.spike_frames[]` explains each mid-run spike (worst_frames is usually all load frames).\n")
		TEXT("- `frame_cap.capped`: the run is frame-rate limited (t.MaxFPS / VSync), so avg_fps and p95 measure the cap. Judge the game by `bottleneck_median_ms` and `headroom_ms` instead. `csv_events` = the CSV's own events (GC, FlushAsyncLoading).\n")
		TEXT("Memory: frame_timing()'s `memory.pressure` flags VRAM over / near budget, a full streaming pool or low RAM; mem_stats() has the detail (reads the editor process). analyse() on a standalone run adds `memory_over_run` (peak, growth_mb) for the game alone.\n")
		TEXT("Before / after a change: save_baseline(name, scenario) after a capture, re-capture the SAME scenario at the same resolution, then compare_baseline(name). It reports factual deltas only (never causes) and refuses mismatched engine/platform/config/project.\n")
		TEXT("stop_standalone() starts the analysis in the background. If analyse() / compare_baseline() returns ANALYSIS_IN_PROGRESS, call it again; a finished analysis is cached (`cached: true`). compare_baseline warns when scalability or launch cvars differ.\n")
		TEXT("\n")
		TEXT("# 3. Act on the verdict: drill down with Epic's PerfToolset (UE 5.9)\n")
		TEXT("BoundHound decides WHERE to look; Epic's PerfToolset (enabled with BoundHound) fetches the detail. With PIE running:\n")
		TEXT("- GPU: GpuProfilerToolset.TriggerGPUProfile(MinInclusiveMs=0.1) -> per-pass GPU tree. Levers: Virtual Shadow Maps, Lumen, translucency, post-process, ScreenPercentage.\n")
		TEXT("- RenderThread: StatsToolset.GetStatCounters('STATGROUP_SceneRendering') -> draw calls / primitives / lights. Levers: merge/instance, Nanite, fewer dynamic shadowed lights.\n")
		TEXT("- RHIThread: StatsToolset.GetStatCounters('STATGROUP_RHI') (+ SceneRendering). Levers: fewer draw calls and state changes (instancing / HISM / Nanite).\n")
		TEXT("- GameThread: StatsToolset.GetFrameTree(MinInclusiveMs=0.5, PathFilter='GameThread') -> the fattest scopes. Levers: throttle Tick, fewer ticking actors/AI, trim Blueprint tick logic. In PIE the game thread is shared with the editor, so editor scopes (STAT_SlateTickTime, Slate prepass/draw) appear in the tree too: skip them and judge the game by STAT_WorldTickTime and below, or use a standalone run for game-only numbers.\n")
		TEXT("Lowering r.ScreenPercentage only helps a GPU-bound frame. Don't take the verdict from StatsToolset.GetFrameTimings: it is the raw stat-unit numbers; frame_timing adds the ranking, contested/confidence and budget.\n")
		TEXT("Deep trace analysis: if the UnrealInsightsMCP server is connected, open the SAME .utrace that stop_standalone/analyse reports (trace_open) and use trace_hitch_analysis, trace_timing_calltree, trace_frame_details(frame_index = a worst_frames index), trace_gpu_frame_summary(budget_ms = 1000/target_fps). It does not detect frame caps: when analyse() reports frame_cap.capped, its fps and hitch counts measure the cap, not the game.\n")
		TEXT("\n")
		TEXT("# 4. Share it: report(title)\n")
		TEXT("Writes a self-contained HTML report (verdict, thread breakdown, explained worst frames, a 'fix in this order' list with commands + doc links) to Saved/BoundHound/. Run it after a standalone capture so it uses the run's verdict (`bound_source: trace`).\n")
		TEXT("\n")
		TEXT("# 5. Validate the verdict: force_hitch\n")
		TEXT("force_hitch stalls a KNOWN thread and measures the stall itself; check `verdict_matched_expect` in the SAME response (no follow-up frame_timing needed):\n")
		TEXT("- force_hitch('game', 250) / ('render', 250) / ('both', 250) / ('rhi', 250; needs RHI-threading on)\n")
		TEXT("- force_hitch('gpu') is the exception: it supersamples via r.ScreenPercentage (auto-restored); call frame_timing in a LATER call and expect bound == GPU.\n")
		TEXT("Use frames>1 to sustain the hitch and reproduce jitter.\n"));
}
