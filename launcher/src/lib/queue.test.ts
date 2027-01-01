import { describe, expect, it } from "vitest";

import { type Job, MAX_LINES, mayRunBeside, Queue } from "./queue";

const repo = { kind: "repository" } as const;

describe("queue", () => {
  it("runs one job at a time, oldest first", () => {
    const q = new Queue();
    const a = q.add(repo, "discs", "Identify discs");
    const b = q.add(repo, "setup", "Place inputs");

    expect(q.next()).toBe(a);
    q.started(a, 7, "python3 tools/openrac.py discs");
    expect(q.next()).toBeUndefined();
    expect(q.pending()).toBe(2);
    q.apply({ type: "output", id: 7, stream: "stdout", line: "missing: ..." });
    q.apply({ type: "exit", id: 7, code: 0, cancelled: false, outputs: [] });
    expect(a.state).toBe("succeeded");
    expect(a.lines).toEqual([{ stream: "stdout", line: "missing: ..." }]);
    expect(q.next()).toBe(b);
  });

  it("counts a game's start among the jobs, but not as set-up", () => {
    const q = new Queue();

    q.add(repo, "overrides-stack", "Put the mods together");
    q.add(repo, "play", "Play");
    expect(q.pending()).toBe(2);
    expect(q.pendingSetUp()).toBe(0);
    q.add(repo, "port-levels", "Get the levels");
    expect(q.pendingSetUp()).toBe(1);
  });

  it("keeps the folders a job wrote, for Open folder", () => {
    const q = new Queue();
    const a = q.add(repo, "editor-pack", "Pack");

    expect(a.outputs).toEqual([]);
    q.started(a, 5, "cmd");
    q.apply({ type: "exit", id: 5, code: 0, cancelled: false, outputs: ["/data/packed/pal"] });
    expect(a.outputs).toEqual(["/data/packed/pal"]);
  });

  it("keeps events that arrive before the job's id is known", () => {
    const q = new Queue();
    const a = q.add(repo, "discs", "Identify discs");

    q.apply({ type: "output", id: 3, stream: "stderr", line: "early" });
    q.apply({ type: "exit", id: 3, code: 2, cancelled: false, outputs: [] });
    q.started(a, 3, "cmd");
    expect(a.lines).toEqual([{ stream: "stderr", line: "early" }]);
    expect(a.state).toBe("failed");
    expect(a.code).toBe(2);
  });

  it("reports the end of a job once, whenever its event arrives", () => {
    const q = new Queue();
    const a = q.add(repo, "play", "Play");

    // The event comes after the start call returned: the end is there to be taken.
    q.started(a, 4, "cmd");
    q.apply({ type: "exit", id: 4, code: 0, cancelled: false, outputs: [] });
    expect(q.takeEnded()).toBe(a);
    expect(q.takeEnded()).toBeUndefined();
  });

  it("reports the end of a job whose event came before its id was known", () => {
    const q = new Queue();
    const a = q.add(repo, "play", "Play");

    // The event comes first: nothing can be reported until the id is known.
    q.apply({ type: "exit", id: 4, code: 0, cancelled: false, outputs: [] });
    expect(q.takeEnded()).toBeUndefined();
    q.started(a, 4, "cmd");
    expect(a.state).toBe("succeeded");
    expect(q.takeEnded()).toBe(a);
    expect(q.takeEnded()).toBeUndefined();
  });

  it("forgets the jobs it is done with", () => {
    const q = new Queue();
    const a = q.add(repo, "a", "A");

    q.started(a, 1, "cmd");
    q.apply({ type: "exit", id: 1, code: 0, cancelled: false, outputs: [] });
    q.clear();
    expect(q.jobs).toEqual([]);
    expect(q.takeEnded()).toBeUndefined();
  });

  it("records refusals, cancellations and dequeues", () => {
    const q = new Queue();
    const a = q.add(repo, "a", "A");
    const b = q.add(repo, "b", "B");
    const c = q.add(repo, "c", "C");

    q.refused(a, "A: needs Python (Settings)");
    expect(a.state).toBe("failed");
    q.started(b, 1, "cmd");
    q.apply({ type: "exit", id: 1, code: null, cancelled: true, outputs: [] });
    expect(b.state).toBe("cancelled");
    q.dequeue(c);
    expect(c.state).toBe("cancelled");
    expect(q.next()).toBeUndefined();
    q.clear();
    expect(q.jobs).toEqual([]);
  });

  it("ends a detached launch at once, so that it holds nothing up", () => {
    const q = new Queue();
    const play = q.add(repo, "play", "Play");
    const next = q.add(repo, "b", "B");

    q.launched(play, "openrac-rac1-pal");
    expect(play.state).toBe("succeeded");
    expect(q.running()).toBeUndefined();
    expect(q.next()).toBe(next);
  });

  it("drops the oldest lines of a chatty job", () => {
    const q = new Queue();
    const a = q.add(repo, "a", "A");

    q.started(a, 1, "cmd");
    for (let i = 0; i < MAX_LINES + 10; i++)
      q.apply({ type: "output", id: 1, stream: "stdout", line: String(i) });
    expect(a.lines.length).toBe(MAX_LINES);
    expect(a.lines[0]?.line).toBe("10");
  });

  it("applies a batch of lines and an exit in order", () => {
    const q = new Queue();
    const a = q.add(repo, "a", "A");

    q.started(a, 1, "cmd");
    const lines = Array.from({ length: MAX_LINES + 10 }, (_, i) => ({
      type: "output" as const,
      id: 1,
      stream: "stdout" as const,
      line: String(i),
    }));

    q.applyAll([...lines, { type: "exit", id: 1, code: 0, cancelled: false, outputs: [] }]);
    expect(a.lines.length).toBe(MAX_LINES);
    expect(a.lines[0]?.line).toBe("10");
    expect(a.lines.at(-1)?.line).toBe(String(MAX_LINES + 9));
    expect(a.state).toBe("succeeded");
    expect(q.takeEnded()).toBe(a);
  });

  it("keeps a batch's early lines until the job's start returns", () => {
    const q = new Queue();
    const a = q.add(repo, "a", "A");

    q.applyAll([
      { type: "output", id: 4, stream: "stdout", line: "first" },
      { type: "output", id: 4, stream: "stderr", line: "second" },
    ]);
    expect(a.lines).toEqual([]);
    q.started(a, 4, "cmd");
    expect(a.lines.map((l) => l.line)).toEqual(["first", "second"]);
  });

  describe("a game beside other jobs", () => {
    const version = (key: string) => ({ kind: "version", key }) as const;
    const uya = version("rac3/pal");
    const deadlocked = version("rac4/ntsc");
    let id = 0;
    const start = (q: Queue, job: Job) => {
      q.started(job, ++id, "cmd");
    };

    it("starts while another game is built, and that build's next step does not wait for it", () => {
      const q = new Queue();
      const build = q.add(uya, "port-build", "Build");

      start(q, build);
      const stack = q.add(deadlocked, "overrides-stack", "Mods");

      expect(q.next()).toBe(stack);
      start(q, stack);
      q.apply({ type: "exit", id, code: 0, cancelled: false, outputs: [] });
      const play = q.add(deadlocked, "play-edited", "Play with mods");

      expect(q.next()).toBe(play);
      start(q, play);
      // The header shows the build, which has progress to show.
      expect(q.running()).toBe(build);
      q.launched(build, "cmd");
      expect(q.running()).toBe(play);
      const levels = q.add(uya, "port-levels", "Levels");

      expect(q.next()).toBe(levels);
    });

    it("waits for its own game's jobs, running or asked for before it", () => {
      const q = new Queue();

      start(q, q.add(uya, "port-build", "Build"));
      q.add(uya, "play", "Play");
      expect(q.next()).toBeUndefined();
      // Another version of the same game, and its set-up from the disc.
      q.add(version("rac3/ntsc"), "play", "Play");
      expect(q.next()).toBeUndefined();
      q.add(deadlocked, "port-build", "Build");
      q.add(deadlocked, "play", "Play");
      expect(q.next()).toBeUndefined();
      expect(
        mayRunBeside({ scope: repo, actionId: "install:rac3" }, { scope: uya, actionId: "play" }),
      ).toBe(false);
      expect(
        mayRunBeside(
          { scope: repo, actionId: "install:rac3" },
          { scope: deadlocked, actionId: "play" },
        ),
      ).toBe(true);
    });

    it("waits for another game, a Rebuild and a job of the whole checkout", () => {
      for (const other of [
        { scope: uya, actionId: "play" },
        { scope: uya, actionId: "port-rebuild" },
        { scope: repo, actionId: "setup" },
      ]) {
        expect(mayRunBeside({ scope: deadlocked, actionId: "play" }, other)).toBe(false);
        expect(mayRunBeside(other, { scope: deadlocked, actionId: "play" })).toBe(false);
      }

      // Two builds share the build folder.
      expect(
        mayRunBeside(
          { scope: uya, actionId: "port-build" },
          { scope: deadlocked, actionId: "port-build" },
        ),
      ).toBe(false);
    });

    it("starts while the lighting is baked, but no bake begins under a game", () => {
      const q = new Queue();
      const bake = q.add(uya, "probe-bake", "Lighting");

      start(q, bake);
      const play = q.add(deadlocked, "play", "Play");

      expect(q.next()).toBe(play);
      start(q, play);
      q.launched(bake, "cmd");
      const again = q.add(uya, "probe-bake", "Lighting");

      expect(q.next()).toBeUndefined();
      q.launched(play, "cmd");
      expect(q.next()).toBe(again);
    });
  });

  it("finds the live job a second request would repeat", () => {
    const q = new Queue();
    const pal = { kind: "version", key: "rac1/pal" } as const;
    const ntsc = { kind: "version", key: "rac1/ntsc" } as const;
    const groups = [["play", "play-edited"]];
    const play = q.add(pal, "play", "Play");

    // The same action, or another of its group, in the same scope.
    expect(q.live(pal, "play", "", groups)).toBe(play);
    expect(q.live(pal, "play-edited", "", groups)).toBe(play);
    // Another version, or an action of no group, is another request.
    expect(q.live(ntsc, "play", "", groups)).toBeUndefined();
    expect(q.live(pal, "port-build", "", groups)).toBeUndefined();
    // An action with other inputs is another job; with the same ones, the same.
    const level = q.add(pal, "editor-open", "Open level 3", 0, '{"level":3}');

    expect(q.live(pal, "editor-open", '{"level":3}', groups)).toBe(level);
    expect(q.live(pal, "editor-open", '{"level":4}', groups)).toBeUndefined();
    // Once it has ended, asking again starts it again.
    q.started(play, 9, "openrac");
    expect(q.live(pal, "play", "", groups)).toBe(play);
    q.apply({ type: "exit", id: 9, code: 0, cancelled: false, outputs: [] });
    expect(q.live(pal, "play", "", groups)).toBeUndefined();
  });
});
