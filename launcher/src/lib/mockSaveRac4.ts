// Two planets and two weapons for the launcher preview, without a memory card.
import type { Rac4SaveFields, Rac4SaveView, Rac4WriteResult } from "./api";
import { nanotech } from "./saveEditRac4";

const saved = new Map<string, Rac4SaveFields>();
const previous = new Map<string, Rac4SaveFields>();

export function mockSaveRac4(serial: string, slot: number, party: boolean): Rac4SaveView {
  const key = JSON.stringify([serial, slot, party]);
  const fields: Rac4SaveFields = saved.get(key) ?? {
    bolts: party ? 4200 : slot ? 4890 : 1250,
    xp: 244,
    dreadPoints: 3500,
    medals: [0, 0, 1, 0, 0],
    wearing: [0, 5],
    skins: [
      false,
      false,
      false,
      false,
      true,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
      false,
    ],
    options: {
      stereo: true,
      subtitles: true,
      widescreen: true,
      helpText: true,
      volumes: [768, 1024, 1024],
    },
    inventory: {
      weapons: [
        { id: 2, level: 2, ammo: 138, omega: 3, alpha: [3, 1, 0, 0, 0, 0, 0, 0, 0, 0] },
        { id: 4, level: 0, ammo: 0, omega: 0, alpha: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0] },
      ],
      spares: [0, 2, 0, 0, 0, 0, 0, 0],
      unlocked: [false, false, true, false, false, false, false, false],
    },
    planets: [
      { id: 1, wins: [1, 0], best: [2, 0], skills: [true, false] },
      { id: 2, wins: [0], best: [0], skills: [false, false] },
    ],
  };
  const thresholds = [0, 200, 400, 600, 850, 1100, 1350];

  return {
    serial,
    slot,
    fingerprint: key,
    planetName: slot ? "Catacrom Four" : "DreadZone Station",
    savedAt: "2026-10-09 17:01:21",
    playSeconds: 3723,
    coop: party,
    challenge: slot,
    thresholds,
    nanotech: 9 + thresholds.filter((n) => n <= fields.xp).length,
    maxBolts: 99999999,
    weapons: [
      {
        name: "Dual Vipers",
        xp: 250,
        baseAmmo: 200,
        ammoPerMod: 20,
        alpha: [1, 2, 3, 4, 6, 7, 8],
        omega: [3, 5, 6, 7, 8],
        rewards: [3, 1, 1, 1, 2, 2, 3, 2, 2, 7],
      },
      {
        name: "The Arbiter",
        xp: 0,
        baseAmmo: 8,
        ammoPerMod: 2,
        alpha: [1, 2, 3, 4, 5, 6, 7, 8],
        omega: [1, 2, 3, 4, 5, 6, 7, 8],
        rewards: [3, 5, 2, 1, 2, 3, 1, 1, 5, 2],
      },
    ],
    planets: [
      {
        id: 1,
        name: "DreadZone Station",
        missions: [
          { name: "The Tower of Power", number: 9 },
          { name: "Grist for the Mill", number: 10 },
        ],
        skills: ["Skillful", "Fiver"],
      },
      {
        id: 2,
        name: "Catacrom Four",
        missions: [{ name: "Valley of Heroes", number: 0 }],
        skills: ["Piece Meal", "Nap Time"],
      },
    ],
    fields: structuredClone(fields),
  };
}

export function mockWriteRac4(view: Rac4SaveView, fields: Rac4SaveFields): Rac4WriteResult {
  previous.set(view.fingerprint, view.fields);
  saved.set(view.fingerprint, structuredClone(fields));
  const backup = {
    name: ".backup_preview",
    note: "Before editing",
    path: "preview",
    createdMillis: Date.now(),
    totalSize: 49080,
  };

  return { backup, view: { ...view, nanotech: nanotech(view, fields.xp), fields } };
}

export function mockUndoRac4(view: Rac4SaveView) {
  const before = previous.get(view.fingerprint);

  if (before) saved.set(view.fingerprint, before);
}
