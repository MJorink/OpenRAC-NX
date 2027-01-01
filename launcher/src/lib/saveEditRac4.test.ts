import { describe, expect, it } from "vitest";

import { mockSaveRac4, mockUndoRac4, mockWriteRac4 } from "$lib/mockSaveRac4";
import {
  changedRac4,
  fieldErrorsRac4,
  fitAlpha,
  levelUp,
  maxAmmo,
  nanotech,
  tabsRac4,
} from "$lib/saveEditRac4";

function draft() {
  const view = mockSaveRac4("SCUS_974.65", 0, false);
  const fields = structuredClone(view.fields);
  const gun = fields.inventory.weapons[0];
  const info = view.weapons[0];
  const planet = fields.planets[0];

  if (!gun || !info || !planet) throw new Error("missing preview fields");

  return { view, fields, gun, info, planet };
}

describe("Deadlocked save editor", () => {
  it("marks only tabs with unsaved changes", () => {
    const { view, fields, planet } = draft();

    expect(changedRac4(view, fields)).toBe(false);
    planet.skills[0] = false;
    fields.options.stereo = false;
    expect(changedRac4(view, fields)).toBe(true);
    expect(
      tabsRac4(view, fields)
        .filter((p) => p.edited)
        .map((p) => p.key),
    ).toEqual(["skills", "options"]);
    planet.wins[1] = 2;
    expect(tabsRac4(view, fields).find((p) => p.key === "missions")?.detail).toBe("2/3");
  });
  it("uses XP thresholds for max nanotech", () => {
    const { view } = draft();

    expect([0, 199, 200, 600].map((xp) => nanotech(view, xp))).toEqual([10, 10, 11, 13]);
  });
  it("fits only spare, compatible Alpha Mods and adjusts ammo", () => {
    const { fields, gun, info } = draft();

    fields.inventory.spares[4] = 1;
    fitAlpha(fields, gun, info, 0, 5);
    fitAlpha(fields, gun, info, 0, 7);
    fitAlpha(fields, gun, info, 2, 2);
    expect(gun.alpha.slice(0, 3)).toEqual([3, 1, 0]);
    fitAlpha(fields, gun, info, 0, 2);
    expect(fields.inventory.spares.slice(1, 3)).toEqual([1, 1]);
    expect(maxAmmo(gun, info)).toBe(220);
    gun.ammo = 220;
    fitAlpha(fields, gun, info, 0, 0);
    expect(gun.ammo).toBe(200);
    expect(fields.inventory.spares[1]).toBe(2);
  });
  it("gives a weapon its first mod and stops at the campaign cap", () => {
    const { gun, info } = draft();

    gun.level = 0;
    gun.alpha.fill(0);
    levelUp(gun, info, 0);
    expect(gun.ammo).toBe(200);
    expect(gun.alpha[0]).toBe(3);
    for (let i = 0; i < 15; i++) levelUp(gun, info, 0);
    expect(gun.level).toBe(10);
    expect(gun.alpha).toEqual(info.rewards);
    levelUp(gun, info, 1);
    expect(gun.level).toBe(11);
  });
  it("blocks bad counts and locked Omega Mods", () => {
    const { view, fields, gun, planet } = draft();

    expect(fieldErrorsRac4(view, fields)).toEqual({});
    gun.ammo = 201;
    fields.bolts = 0.5;
    fields.xp = -1;
    fields.inventory.unlocked[2] = false;
    fields.medals[2] = 5;
    planet.wins[1] = 256;
    expect(Object.keys(fieldErrorsRac4(view, fields)).sort()).toEqual([
      "ammo0",
      "bolts",
      "medal2",
      "omega",
      "wins0-1",
      "xp",
    ]);
  });
  it("saves and undoes a party slot independently", () => {
    const view = mockSaveRac4("SCES_532.85", 0, true);
    const result = mockWriteRac4(view, { ...view.fields, bolts: 99 });

    expect(mockSaveRac4(view.serial, 0, true).fields.bolts).toBe(99);
    expect(mockSaveRac4(view.serial, 0, false).fields.bolts).toBe(1250);
    mockUndoRac4(result.view);
    expect(mockSaveRac4(view.serial, 0, true).fields).toEqual(view.fields);
  });
});
