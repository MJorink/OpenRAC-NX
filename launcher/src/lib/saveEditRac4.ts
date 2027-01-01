// Deadlocked's campaign editor. The core supplies the XP goals, item compatibility and
// mission numbers (docs/RAC4_SAVE_FORMAT.md). A draft owns only editable values.
import type { Rac4SaveFields, Rac4SaveView } from "$lib/api";

type Gun = Rac4SaveFields["inventory"]["weapons"][number];
type GunInfo = Rac4SaveView["weapons"][number];

// func_004E6048 indexes the skin names at 0x003D2D70 by id, not by shop position.
export const skins = [
  "Marauder",
  "Avenger",
  "Crusader",
  "Vindicator",
  "Liberator",
  "Alpha Clank",
  "Squidzor",
  "LandShark",
  "“The Muscle”",
  "W3RM",
  "Starshield",
  "King Claude",
  "Vernon",
  "Kid Nova",
  "Venus",
  "Jak",
];

// func_004C12F0 and func_004FBF90 (type 0). No campaign mission gives a red medal.
export const medals = ["Blue", "Red", "Green", "Gold", "Black"];

export const medalLimits = [2, 0, 4, 2, 2];

// Mod IDs are one-based (the project's Deadlocked mods.tsv). Zero leaves a slot empty.
export const alphaMods = [
  "Empty",
  "Speed",
  "Ammo",
  "Aiming",
  "Impact",
  "Area",
  "XP",
  "Jackpot",
  "Healing",
];

export const omegaMods = [
  "None",
  "Napalm",
  "Time Bomb",
  "Freeze",
  "Mini-bomb",
  "Morphing",
  "Brainwash",
  "Acid",
  "Shock",
];

export function maxAmmo(gun: Gun, info: GunInfo): number {
  return info.baseAmmo + info.ammoPerMod * gun.alpha.filter((mod) => mod === 2).length;
}

/** func_00548DF8 gives the first mod and full ammo. func_00549100 adds the next mod
 * through V10 and tops a low magazine up to 34 percent. */
export function levelUp(gun: Gun, info: GunInfo, challenge: number): void {
  if (gun.level >= (challenge ? 99 : 10)) return;
  const reward = info.rewards[gun.level];

  gun.level++;
  const slot = gun.alpha.indexOf(0);

  if (reward && slot >= 0 && slot < gun.level) gun.alpha[slot] = reward;
  const capacity = maxAmmo(gun, info);

  gun.ammo = gun.level === 1 ? capacity : Math.max(gun.ammo, Math.trunc(capacity * 0.34));
}

/** Keep spare counts in step with the fitted mods. */
export function fitAlpha(
  fields: Rac4SaveFields,
  gun: Gun,
  info: GunInfo,
  slot: number,
  mod: number,
): void {
  const old = gun.alpha[slot];
  const spares = fields.inventory.spares;

  if (old === undefined || slot >= gun.level || old === mod) return;
  if (mod && (!info.alpha.includes(mod) || !spares[mod - 1])) return;
  if (old && (spares[old - 1] ?? 255) >= 255) return;
  if (old) spares[old - 1] = (spares[old - 1] ?? 0) + 1;
  if (mod) spares[mod - 1] = (spares[mod - 1] ?? 0) - 1;
  gun.alpha[slot] = mod;
  gun.ammo = Math.min(gun.ammo, maxAmmo(gun, info));
}

export function nanotech(view: Rac4SaveView, xp: number): number {
  if (xp === view.fields.xp) return view.nanotech;

  return 9 + view.thresholds.filter((goal) => goal <= xp).length;
}

function differs(a: unknown, b: unknown): boolean {
  return JSON.stringify(a) !== JSON.stringify(b);
}

export function changedRac4(view: Rac4SaveView, fields: Rac4SaveFields): boolean {
  return differs(view.fields, fields);
}

export function tabsRac4(view: Rac4SaveView, f: Rac4SaveFields) {
  const was = view.fields;
  const count = (values: unknown[]) =>
    `${String(values.filter(Boolean).length)}/${String(values.length)}`;
  const completed = (fields: Rac4SaveFields) => fields.planets.map((p) => [p.wins, p.best]);
  const skills = (fields: Rac4SaveFields) => fields.planets.flatMap((p) => p.skills);
  const ratchet = (fields: Rac4SaveFields) => [
    fields.bolts,
    fields.xp,
    fields.dreadPoints,
    fields.medals,
  ];

  return [
    { key: "ratchet", label: "Ratchet", edited: differs(ratchet(f), ratchet(was)) },
    {
      key: "weapons",
      label: "Weapons",
      detail: count(f.inventory.weapons.map((w) => w.level)),
      edited: differs(f.inventory, was.inventory),
    },
    {
      key: "skins",
      label: "Skins",
      edited: differs(f.skins, was.skins) || differs(f.wearing, was.wearing),
    },
    {
      key: "missions",
      label: "Missions",
      detail: count(f.planets.flatMap((p) => p.wins)),
      edited: differs(completed(f), completed(was)),
    },
    {
      key: "skills",
      label: "Skill points",
      detail: count(skills(f)),
      edited: differs(skills(f), skills(was)),
    },
    { key: "options", label: "Options", edited: differs(f.options, was.options) },
  ];
}

/** Reject blank, fractional and out-of-range drafts before a write. */
export function fieldErrorsRac4(view: Rac4SaveView, f: Rac4SaveFields): Record<string, string> {
  const errors: Record<string, string> = {};

  function check(key: string, value: number, max: number) {
    if (!Number.isInteger(value) || value < 0 || value > max)
      errors[key] = `0 to ${max.toLocaleString("en-US")}`;
  }

  if (f.bolts !== view.fields.bolts) check("bolts", f.bolts, view.maxBolts);
  if (f.xp !== view.fields.xp) check("xp", f.xp, view.thresholds.at(-1) ?? 0);
  check("dreadPoints", f.dreadPoints, 2_147_483_647);
  f.medals.forEach((value, i) => {
    if (value !== view.fields.medals[i]) check(`medal${String(i)}`, value, medalLimits[i] ?? 0);
  });
  f.inventory.spares.forEach((value, i) => {
    check(`spare${String(i)}`, value, 255);
  });
  f.inventory.weapons.forEach((w, i) => {
    const info = view.weapons[i];
    const old = view.fields.inventory.weapons[i];

    if (!info || !old) return;
    if (w.ammo !== old.ammo || differs(w.alpha, old.alpha))
      check(`ammo${String(i)}`, w.ammo, w.level ? maxAmmo(w, info) : 0);
    if (w.omega && !f.inventory.unlocked[w.omega - 1])
      errors.omega = "Unequip that Omega Mod first.";
  });
  f.planets.forEach((planet, i) => {
    planet.wins.forEach((n, j) => {
      check(`wins${String(i)}-${String(j)}`, n, 255);
    });
  });

  return errors;
}
