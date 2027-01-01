// The main button on Android, where the game runs beside the launcher and only one runs at a time.
import { beforeEach, describe, expect, it, vi } from "vitest";

import type { ActionView, GameView, VersionView } from "./api";

const calls: string[] = [];
let stopFails = false;

vi.mock("./api", async (original) => {
  const real = await original<typeof import("./api")>();

  return {
    ...real,
    onAndroid: true,
    api: {
      ...real.api,
      gameStatus: vi.fn(() => Promise.resolve({ running: true, library: "openrac-rac1-pal" })),
      gameWindow: vi.fn((stop: boolean) => {
        calls.push(stop ? "stop" : "return");

        return stopFails ? Promise.reject(new Error("no")) : Promise.resolve(null);
      }),
    },
  };
});

const { app, gameWindow, jobs, otherGameRuns, readGame, runningGame } =
  await import("./app.svelte");
const { isPlaying, playerState } = await import("./player.svelte");

function ready(id: string): { game: GameView; v: VersionView } {
  const play = {
    id: "play",
    thisPlatform: true,
    runnable: true,
    done: true,
    blockers: [],
    state: "unverified",
  } as unknown as ActionView;
  const v = { key: `${id}/pal`, game: id, title: id, actions: [play] } as unknown as VersionView;
  const game = {
    id,
    title: id,
    versions: [v],
    install: {
      compiled: true,
      extracted: { version: v.key },
      place: { place: null, missing: false },
    },
  } as unknown as GameView;

  return { game, v };
}

const one = ready("rac1");
const two = ready("rac2");

beforeEach(() => {
  jobs.list.length = 0;
  calls.length = 0;
  stopFails = false;
  app.game = null;
});

describe("a game running beside the launcher", () => {
  it("is the only one to resume; Play is greyed out for the others", () => {
    app.game = { running: true, library: "openrac-rac1-pal" };

    expect(playerState(one.game, one.v)).toMatchObject({ kind: "return", label: "Resume" });
    expect(playerState(two.game, two.v)).toMatchObject({
      kind: "waiting",
      label: "Play",
      disabled: true,
      primary: false,
    });
  });

  it("resumes no game when its name is not known", () => {
    app.game = { running: true, library: null };

    expect(runningGame()).toBeNull();
    expect(playerState(one.game, one.v).kind).toBe("waiting");
    expect(playerState(two.game, two.v).kind).toBe("waiting");
    // Any game's files may be in use then.
    expect(isPlaying(one.v)).toBe(true);
  });

  it("can be resumed with its SD card out", () => {
    app.game = { running: true, library: "openrac-rac1-pal" };
    const out = {
      ...one.game,
      install: { ...one.game.install, place: { place: "/sd", missing: true } },
    } as GameView;

    expect(playerState(out, one.v).kind).toBe("return");
  });

  it("holds its own files and no other game's", () => {
    app.game = { running: true, library: "openrac-rac1-pal" };

    expect(isPlaying(one.v)).toBe(true);
    expect(isPlaying(two.v)).toBe(false);
  });

  it("frees every game once it is over", () => {
    app.game = { running: false, library: null };

    expect(otherGameRuns("rac2")).toBe(false);
    expect(playerState(two.game, two.v).kind).toBe("play");
  });
});

describe("quitting it from the launcher", () => {
  it("reads its saves and logs again", async () => {
    await readGame();
    const { savesChanged, reportsChanged } = app;

    await gameWindow(true);
    expect(calls).toEqual(["stop"]);
    expect(app.game?.running).toBe(false);
    expect(app.savesChanged).toBe(savesChanged + 1);
    expect(app.reportsChanged).toBe(reportsChanged + 1);
  });

  it("still shows it running when it could not be quit", async () => {
    await readGame();
    stopFails = true;
    await gameWindow(true);
    expect(app.game?.running).toBe(true);
  });
});
