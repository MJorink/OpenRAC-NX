# Switch performance bench

**Goal:** 60 fps with a completely flat frame-time graph, at the Quality preset (1280x720, 2x MSAA, 16x
anisotropy, 2x draw distance), at clocks as close to stock as possible.

Starting a session: read this page and the game's status page, nothing more, then go on with its next step:
[SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) for Ratchet & Clank,
[SWITCH_BENCH_STATUS_RAC2.md](SWITCH_BENCH_STATUS_RAC2.md) for Going Commando. `git log` has the reasons for past changes. The
session notes of October and November 2026 are out of the tree; v0.3.0's `docs/port` still has them.

## Commands

`port/tools/switch/bench` (the console on, in sphaira; it returns there by itself):

| Command | What |
|---|---|
| `bench build [--game rac2]` | the deko3d NRO, incremental, in the devkitA64 container; `rac2` is Going Commando, without it Ratchet & Clank |
| `bench run veldin --clocks C [--repeat N] [--env K=V ...] [--set K=V ...] [--label TEXT]` | replays a route and prints its report; `--set` changes a line of `bench-settings.ini` for the run |
| `bench verify veldin` | replays and compares the hero's path; not a timing run |
| `bench report RUN RUN ...` | saved runs side by side (folder names in `temp-logs/bench`) |
| `bench record NAME --level N [--game rac2]` | the player records a route; L+R+Minus ends it (`--again` replaces one) |
| `bench clean` | after a crash, once the console is back in sphaira |

- Routes: `veldin` and `novalis` (the player's), `smoke-veldin` and `smoke-novalis` (15 s, by hand; for
  checking that a build runs). Going Commando: `aranos` (the player's) and `smoke-aranos`, both level 0. They are in `port/tools/switch/routes`;
  a route's first line names its game, so `run` and `verify` need no `--game`.
- **Clocks** `C`: `stock` (handheld 1020/307/1331), `raised` (1785/768/1600) or CPU/GPU/MEMORY in MHz. The bench writes
  them into horizon-oc's config and puts the player's config back after the run; horizon-oc now and then does not apply it, so the game requests
  them too (not a handheld GPU clock between 460 and 768). The game reads the clocks every
  5 s and ends a run whose clocks are wrong, so a report's clocks are proven. Never ask the user to set clocks.
- One run at a time: there is one console. Whatever runs in the background or waits for something else goes through `port/tools/switch/job`:
  `job run build7 -- port/tools/switch/bench build`, `job run time7 --after build7 --console --limit 15 -- port/tools/switch/bench run veldin ...`,
  `job status [NAME]`, `job stop NAME`. It fails at once, with the reason, when what it waits for failed, died or was never there, and after its
  limit. No wait loops by hand, no `pgrep -f` or `pkill -f`: they find the shell that calls them (an hour lost on 2027-01-01).
- Never leave `env.txt` on the card or the clock config changed: `bench clean` if a run broke off.

## Reading a report

Milliseconds, from 1 s after control. `even`: swaps within 1 ms of a tick; `over 1.25/1.5/2`: swaps longer than
that many ticks; `lost`: pictures never shown; `tick`: the game code's end after the tick was due (game thread);
`record`: the render worker's CPU time a picture; `gpu`: the GPU's command span, not its busy time. The last lines
say at which ticks after control the uneven swaps are: a replay has them at the same ticks, so compare those.

- Compare two builds at the same clocks with `--repeat 3` each: single runs differ.
- To find what a spike is: `--env OPENRAC_TICK_PHASES=300` (game thread and worker by phase),
  `OPENRAC_DK_PASS_TIMING=300` (GPU by pass), `OPENRAC_PC_SAMPLES=10` (functions; see `function_order.py`).
  Both the first and the last: each `long tick` with its call stacks (`tools/stacks.py NM run.log [FIRST TICK]` names them).
  They cost time: do not compare a run with them to one without. The rest is in [DEBUGGING.md](DEBUGGING.md).
- Read logs with `grep`, not whole: `temp-logs/bench/RUN/run.log` holds every tick.
- The frame-time graph is on screen in every run and recording (`OPENRAC_FRAME_GRAPH`); its cost is in all numbers.
- Runs are silent (`OPENRAC_AUDIO_TICKED`, so that they repeat): the sound is mixed on the game thread, in the numbers. A line of speech is
  read there too when it starts (9 ms, one uneven swap); in play a thread of its own does that.

## Rules for a change

1. Measure before, change one thing, measure after, at the same clocks.
2. `bench verify` on the game's routes (both games' for shared code): the path must be identical. Pictures must not change (`OPENRAC_SHOT`).
3. No gain outside the runs' spread: take it out again, and note it under "Tried" in the status page.
4. Once a change is done (tested and kept), commit that change on the current branch.

## Ending a session

A hook (`.claude/hooks/context-guard.sh`) says when the context passes 330k tokens; auto-compact comes at about
400k. Then finish the experiment at hand, update the status page (replace old numbers, keep it under 80 lines),
and ask the user to `/clear`. Do the same at a natural end before that.
