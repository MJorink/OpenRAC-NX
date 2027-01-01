// The order prepare() gets a game ready in when an update waits: the build before the levels it reads.
import { beforeEach, describe, expect, it, vi } from "vitest";

import type { ActionView, Library, VersionView } from "./api";
import { app } from "./app.svelte";
import { prepare } from "./player.svelte";

const ran: string[] = [];
let fails = "";

/** The version as the launcher sees it once the steps in `ran` have run. */
function version(outdated: boolean): VersionView {
  const built = ran.includes("port-rebuild");
  const read = ran.includes("port-levels");
  const checked = ran.includes("port-levels-check");
  const step = (id: string, more: Partial<ActionView>) =>
    ({ id, thisPlatform: true, runnable: true, done: false, blockers: [], ...more }) as ActionView;

  return {
    key: "rac1/pal",
    game: "rac1",
    portOutdated: outdated && !built,
    portCleanReason: null,
    actions: [
      step("port-build", { done: true }),
      step("port-rebuild", {}),
      step("port-levels", { done: read }),
      step("port-levels-check", { done: checked, runnable: read }),
      step("play", { done: true, runnable: checked }),
    ],
  } as unknown as VersionView;
}

let outdated = true;

vi.mock("./app.svelte", async (original) => {
  const real = await original<typeof import("./app.svelte")>();

  return {
    ...real,
    runChain: (_scope: unknown, steps: ActionView[]) => {
      ran.push(...steps.map((s) => s.id));

      return Promise.resolve(!steps.some((s) => s.id === fails));
    },
    refresh: () => {
      real.app.library = { games: [{ versions: [version(outdated)] }] } as unknown as Library;

      return Promise.resolve();
    },
  };
});

describe("prepare with an update waiting", () => {
  beforeEach(() => {
    ran.length = 0;
    fails = "";
    outdated = true;
    app.library = null;
  });

  it("builds the update before it reads and checks the levels", async () => {
    expect(await prepare(version(true))).toBe(true);
    expect(ran).toEqual(["port-rebuild", "port-levels", "port-levels-check"]);
  });

  it("goes no further when the update does not build", async () => {
    fails = "port-rebuild";
    expect(await prepare(version(true))).toBe(false);
    expect(ran).toEqual(["port-rebuild"]);
  });

  it("does not build a game that is up to date", async () => {
    outdated = false;
    expect(await prepare(version(false))).toBe(true);
    expect(ran).toEqual(["port-levels", "port-levels-check"]);
  });
});
