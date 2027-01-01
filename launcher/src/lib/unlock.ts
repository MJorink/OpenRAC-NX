// A game there to be found (game.json, "locked"): it is in the launcher, and not playable until the
// player clicks five times on the Christmas lights along the top, any of them in any order, or five
// times quickly on the logo, which is there without the Christmas theme too. The core holds the
// game back until then (core/src/actions.rs, lock); the settings keep what was unlocked.
import type { Library } from "./api";

/** How many clicks it takes. */
export const CLICKS = 5;

/** The longest pause between two clicks on the logo: it is also the way to the games, so clicks
 *  through the day do not count together. */
export const LOGO_PAUSE_MS = 1000;

/** Counts clicks no more than `pause` ms apart: true on every fifth, which starts it again. */
export function clickCount(pause = Infinity): (now: number) => boolean {
  let clicks = 0;
  let last = -Infinity;

  return (now) => {
    clicks = now - last <= pause ? clicks + 1 : 1;
    last = now;
    if (clicks < CLICKS) return false;
    clicks = 0;

    return true;
  };
}

/** The games still locked: their ids and titles. */
export function lockedGames(library: Library | null): { id: string; title: string }[] {
  return (library?.games ?? [])
    .filter((g) => g.versions.some((v) => v.locked))
    .map(({ id, title }) => ({ id, title }));
}
