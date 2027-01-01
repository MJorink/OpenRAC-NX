import { describe, expect, it } from "vitest";

import type { Library } from "./api";
import { clickCount, lockedGames, LOGO_PAUSE_MS } from "./unlock";

describe("clickCount", () => {
  it("is true on every fifth click, however long they take", () => {
    const click = clickCount();

    expect([0, 9e3, 5e5, 6e5, 9e9, 9e9, 9e9, 9e9, 9e9, 9e9].map(click)).toEqual([
      ...[false, false, false, false, true],
      ...[false, false, false, false, true],
    ]);
  });

  it("starts again after a pause that is too long", () => {
    const click = clickCount(LOGO_PAUSE_MS);

    expect([0, 300, 600, 900, 2500, 2800, 3100, 3400].map(click)).not.toContain(true);
    expect(click(3700)).toBe(true);
  });
});

describe("lockedGames", () => {
  it("names a game once, and none that is open", () => {
    const library = {
      games: [
        { id: "rac1", title: "Ratchet & Clank", versions: [{ locked: false }] },
        { id: "rac5", title: "Size Matters", versions: [{ locked: true }, { locked: true }] },
      ],
    } as unknown as Library;

    expect(lockedGames(library)).toEqual([{ id: "rac5", title: "Size Matters" }]);
    expect(lockedGames(null)).toEqual([]);
  });
});
