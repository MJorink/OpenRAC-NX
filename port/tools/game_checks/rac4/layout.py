#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Looks for faults in the layout of Deadlocked's screens, from what a run drew and from its pictures.

    python3 port/tools/game_checks/rac4/layout.py RUN [RUN ...] [--picture W:H] [--boxes FRAME]

RUN is the folder of one hidden run (hidden_run.py) made with OPENRAC_RAC4_MENU_LOG=RUN/menu.log (every
string, and how many glyphs it drew) and OPENRAC_DUMP_DRAWS=N-M (every text, picture and box of those
frames where it ended up in the window, HUD placement and wide picture included). For each of those
frames this fails when:

- off-screen   a string or a picture lies partly past the window's edge;
- out-of-box   a string starts in a panel and runs past its side;
- cut          a string is drawn past what the game cuts it to;
- overlap      two strings lie over each other;
- apart        the glyphs of one string have a gap that no space of it explains;
- empty-box    something with a size of nothing is drawn (a selection box nobody placed);
- left-out     a quad was not drawn because its image is not known;
- black        a menu stands on black: a large part of the picture is pure black and it has text.

What the disc does by design is in layout_allow.tsv beside this file: check, a part of the string (or
* for any), page (a string the frame must print, * for any), and the reason. A row that no run needs
is not an error, as a run shows only some pages. Places are parts of the game's own 4:3 picture, 0 to 1 from its top
left; a wider window goes below 0 and past 1. Exit status 0 when nothing but allowed faults is found;
a run without its logs or without a dumped frame is not checked, and fails.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

ALLOW = Path(__file__).with_name("layout_allow.tsv")
FRAME = re.compile(r"frame (\d+): the 2D path's draws")
DRAWN = re.compile(
    r"drawn (\w+) \((-?[\d.]+),(-?[\d.]+)\)-\((-?[\d.]+),(-?[\d.]+)\) "
    r"cut \((-?[\d.]+),(-?[\d.]+)\)-\((-?[\d.]+),(-?[\d.]+)\) "
    r"rgba ([0-9a-f]{8}) flags (0x[0-9a-f]+) image ([0-9a-f]+) place (\d+)( whole)?")
LEFT_OUT = re.compile(r"a quad at (\S+) left out: no image (\w+)")
MASK = 0x40               # only marks where what follows shows
PIXEL = 1 / 448           # one line of the game's picture
SLACK = 2.5 * PIXEL       # rounding, and a letter's own overhang
FAINT = 0x08              # alpha up to here is not seen
SOLID = 0x78              # alpha from here on hides what is behind
PANEL = (0.06, 0.03)      # the smallest box that counts as a panel, across and down
LIGHT = 0x60              # each colour of a selection box's edge, 0x80 full
OVERLAP = 0.35            # of the smaller string's area
BLACK_SHARE = 0.25        # of the picture
SHOWN = 32                # printable characters of a string in a report


@dataclass
class Box:
    """A rectangle, in parts of the game's picture."""

    x0: float
    y0: float
    x1: float
    y1: float

    def meets(self, other: Box) -> Box | None:
        """What both cover, or None."""
        b = Box(max(self.x0, other.x0), max(self.y0, other.y0), min(self.x1, other.x1), min(self.y1, other.y1))
        return b if b.x1 > b.x0 and b.y1 > b.y0 else None

    def joined(self, other: Box) -> Box:
        """The box round both."""
        return Box(min(self.x0, other.x0), min(self.y0, other.y0), max(self.x1, other.x1), max(self.y1, other.y1))

    @property
    def area(self) -> float:
        """Its size."""
        return max(0.0, self.x1 - self.x0) * max(0.0, self.y1 - self.y0)

    def __str__(self) -> str:
        return f"({self.x0:.3f},{self.y0:.3f})-({self.x1:.3f},{self.y1:.3f})"


@dataclass
class Item:
    """One thing drawn."""

    kind: str
    box: Box
    cut: Box
    rgba: int
    flags: int
    image: str
    place: int
    whole: bool

    @property
    def alpha(self) -> int:
        """How much of it shows, 0x80 all."""
        return self.rgba >> 24


@dataclass
class Text:
    """One string and its glyphs."""

    text: str
    glyphs: list[Item]

    @property
    def box(self) -> Box:
        """The box round its glyphs."""
        b = self.glyphs[0].box
        for g in self.glyphs[1:]:
            b = b.joined(g.box)
        return b

    @property
    def alpha(self) -> int:
        """The strongest glyph's."""
        return max(g.alpha for g in self.glyphs)

    @property
    def shadow(self) -> bool:
        """Whether it is black: the shadow the game prints under a string."""
        return all(g.rgba & 0xFFFFFF == 0 for g in self.glyphs)


@dataclass
class Frame:
    """What one frame drew, in order."""

    number: int
    items: list[Item] = field(default_factory=list)
    texts: list[Text] = field(default_factory=list)
    prints: list[str] = field(default_factory=list)
    lost: int = 0


def read_draws(path: Path) -> dict[int, Frame]:
    """Each dumped frame's items. The part before the world and the one after it make one frame; one
    drawn twice (a picture between two ticks) counts once."""
    frames: dict[int, Frame] = {}
    now: Frame | None = None
    for line in path.read_text(errors="replace").splitlines() if path.exists() else []:
        if m := FRAME.search(line):
            number = int(m[1])
            now = frames.setdefault(number, Frame(number))
            now.items.clear()
        elif now is not None and (m := DRAWN.search(line)):
            v = [float(x) for x in m.groups()[1:9]]
            now.items.append(Item(m[1], Box(*v[:4]), Box(*v[4:]), int(m[10], 16), int(m[11], 16), m[12], int(m[13]),
                                  bool(m[14])))
    return frames


def read_prints(path: Path) -> dict[int, tuple[list[tuple[str, int]], int]]:
    """Each frame's strings with their glyphs' numbers, and how many quads it left out."""
    out = {}
    for line in path.read_text(errors="replace").splitlines() if path.exists() else []:
        first, *rest = line.split("\t")
        if not first.isdigit():
            continue
        prints: list[list] = []
        lost = 0
        for part in rest:
            place, bar, text = part.partition("|")
            if bar and "," in place:
                prints.append([text, None])
            elif part.startswith("glyphs=") and prints and prints[-1][1] is None:
                prints[-1][1] = int(part[7:])
            elif part.startswith("out="):
                lost = int(part[4:])
        out[int(first)] = ([(t, n or 0) for t, n in prints], lost)
    return out


def join(frame: Frame, prints: dict[int, tuple[list[tuple[str, int]], int]]) -> None:
    """Gives the frame its strings. The window shows a frame of the game one or two of its own later,
    so the nearest one before it with as many glyphs is taken."""
    glyphs = [i for i in frame.items if i.kind == "text"]
    for number in range(frame.number + 1, frame.number - 5, -1):
        wanted, lost = prints.get(number, ([], 0))
        if not wanted and glyphs or sum(n for _, n in wanted) != len(glyphs):
            continue
        at = 0
        for text, count in wanted:
            if count:
                frame.texts.append(Text(text, glyphs[at:at + count]))
            at += count
        frame.prints = [t for t, _ in wanted]
        frame.lost = lost
        return
    # The port's own screens are not in that log, nor is a page that changed meanwhile: glyphs side by side
    # make a string without its letters.
    row: list[Item] = []
    for g in glyphs:
        if row and not follows(row[-1], g):
            frame.texts.append(Text("", row))
            row = []
        row.append(g)
    if row:
        frame.texts.append(Text("", row))


def follows(a: Item, b: Item) -> bool:
    """Whether glyph B is the next of A's string: a letter or a space further on the same line, in the same colour."""
    high = max(a.box.y1 - a.box.y0, b.box.y1 - b.box.y0)
    return -0.2 * high < b.box.x0 - a.box.x1 < 0.8 * high and abs(b.box.y1 - a.box.y1) < 0.5 * high \
        and a.rgba == b.rgba and a.place == b.place


def seen(item: Item) -> Box | None:
    """The part of ITEM the player sees, or None."""
    if item.alpha <= FAINT or item.flags & MASK:
        return None
    # A cut as wide as the picture is the window's own: it reaches the sides of a wider one.
    cut = item.cut
    if cut.x0 <= 0 and cut.x1 >= 1:
        cut = Box(-99, cut.y0, 99, cut.y1)
    return item.box.meets(cut)


def panels(frame: Frame) -> list[Box]:
    """The boxes a string can stand in: what is drawn in colour or as a picture, large enough and not the
    whole screen's."""
    out = []
    for i in frame.items:
        b = i.box
        if i.kind not in ("text", "area") and i.alpha > 0x10 and not i.whole and not i.flags & MASK \
                and b.x1 - b.x0 >= PANEL[0] and b.y1 - b.y0 >= PANEL[1] and b.area < 0.9 \
                and (b.x1 - b.x0) * (b.y1 - b.y0) >= 0.002:
            out.append(b)
    return out


def shown(text: str) -> str:
    """A string as a report has it."""
    return repr(text if len(text) <= SHOWN else text[:SHOWN] + "...")


def check_frame(frame: Frame, half: float) -> list[tuple[str, str, str]]:
    """The faults of FRAME as (check, string, what is wrong). `half`: half the window's width, in
    pictures of the game's."""
    out = []
    window = Box(0.5 - half, 0.0, 0.5 + half, 1.0)
    boxes = panels(frame)
    for t in frame.texts:
        if t.alpha <= FAINT or t.shadow:
            continue
        b = t.box
        if b.x0 < window.x0 - SLACK or b.x1 > window.x1 + SLACK or b.y0 < -SLACK or b.y1 > 1 + SLACK:
            out.append(("off-screen", t.text, f"at {b}, the window is {window}"))
        lost = [g for g in t.glyphs if (v := seen(g)) is None or v.area < 0.6 * g.box.area]
        if lost and len(lost) < len(t.glyphs):
            out.append(("cut", t.text, f"{len(lost)} of {len(t.glyphs)} letters are cut off at {b}"))
        out += out_of_box(t, boxes)
        out += apart(t)
    out += overlaps(frame)
    for i in frame.items:
        w, h = i.box.x1 - i.box.x0, i.box.y1 - i.box.y0
        # A light triangle in the picture's very corner is what is left of a selection box with no size;
        # the dark red ones are a frame's ornament on its way in.
        if i.kind != "text" and i.alpha > FAINT and not i.flags & MASK and w > 0 and h > 0 \
                and min(i.rgba & 0xFF, i.rgba >> 8 & 0xFF, i.rgba >> 16 & 0xFF) >= LIGHT \
                and abs(i.box.x0) < 0.03 and abs(i.box.y0) < 0.03 and max(i.box.x1, i.box.y1) < 0.028:
            out.append(("empty-box", "", f"a bit of a box at {i.box}, colour {i.rgba:08x}"))
    if frame.lost:
        out.append(("left-out", "", f"{frame.lost} quads have no image"))
    return out


def out_of_box(t: Text, boxes: list[Box]) -> list[tuple[str, str, str]]:
    """A string whose start or end is in a panel and whose other end is past its side."""
    b = t.box
    middle = (b.y0 + b.y1) / 2
    held = [p for p in boxes if p.y0 <= middle <= p.y1 and p.x0 <= (b.x0 + b.x1) / 2 <= p.x1]
    if not held:
        return []
    # One panel that has all of it is enough: rows lie on frames and frames on pictures.
    if any(p.x0 - SLACK <= b.x0 and b.x1 <= p.x1 + SLACK and p.y0 - SLACK <= b.y0 and b.y1 <= p.y1 + 2 * SLACK
           for p in held):
        return []
    p = max(held, key=lambda p: p.area)
    return [("out-of-box", t.text, f"at {b}, its panel is {p}")]


def apart(t: Text) -> list[tuple[str, str, str]]:
    """A gap between two neighbouring glyphs wider than the string's own spaces can be."""
    row = [g.box for g in t.glyphs]
    if len(row) < 3:
        return []
    high = max(g.y1 - g.y0 for g in row)
    for a, b in zip(row, row[1:]):
        # The next line of a wrapped string, or its shadow, starts to the left.
        if b.x0 < a.x0 or abs(b.y0 - a.y0) > high:
            continue
        gap = (b.x0 - a.x1) / high
        # High is in parts of the picture's height, 3/4 of its width; a space is about half a letter.
        if gap > 1.6:
            return [("apart", t.text, f"a gap of {gap:.1f} letters' height at x {a.x1:.3f}")]
    return []


def overlaps(frame: Frame) -> list[tuple[str, str, str]]:
    """Strings over each other, a string's own shadow left aside, and one under a pop-up's panel too."""
    out = []
    order = {id(i): n for n, i in enumerate(frame.items)}
    solid = [(n, i.box) for n, i in enumerate(frame.items)
             if i.kind not in ("text", "area") and i.alpha >= SOLID and not i.flags & MASK]
    rows = [t for t in frame.texts if t.alpha > 0x20 and not t.shadow and (t.text.strip() or not t.text)]
    for n, a in enumerate(rows):
        for b in rows[n + 1:]:
            if a.text == b.text and a.text:
                continue
            both = a.box.meets(b.box)
            if both and both.area > OVERLAP * min(a.box.area, b.box.area) and letters_meet(a, b) \
                    and not hidden(a, b, both, order, solid):
                out.append(("overlap", a.text, f"with {shown(b.text)} at {both}"))
    return out


def hidden(a: Text, b: Text, both: Box, order: dict[int, int], solid: list[tuple[int, Box]]) -> bool:
    """Whether something solid was drawn between the two strings, where they meet."""
    first, last = sorted((order[id(a.glyphs[-1])], order[id(b.glyphs[-1])]))
    return any(first < n < last and (m := box.meets(both)) and m.area > 0.95 * both.area for n, box in solid)


def letters_meet(a: Text, b: Text) -> bool:
    """Whether glyphs of both lie over each other, not only the boxes round the two strings."""
    return any((m := g.box.meets(h.box)) and m.area > 0.3 * min(g.box.area, h.box.area)
               for g in a.glyphs for h in b.glyphs)


def black_share(picture: Path) -> float | None:
    """The part of the picture that is pure black in blocks of 16 by 16, or None without a picture reader."""
    try:
        from PIL import Image
    except ImportError:
        return None
    image = Image.open(picture).convert("RGB")
    w, h = image.size
    # A block's brightest pixel: the noise of a dark picture is not black.
    small = image.convert("L")
    black = total = 0
    for y in range(0, h - 15, 16):
        for x in range(0, w - 15, 16):
            total += 1
            black += small.crop((x, y, x + 16, y + 16)).getextrema()[1] <= 1
    return black / total if total else 0.0


def read_allowed(path: Path = ALLOW) -> list[tuple[str, str, str, str]]:
    """The faults the disc has by design: (check, string, page, reason)."""
    out = []
    for n, line in enumerate(path.read_text().splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) != 4 or not parts[3].strip():
            raise SystemExit(f"{path}:{n}: check, string, page and reason, with tabs between")
        out.append(tuple(parts))
    return out


def is_allowed(check: str, text: str, prints: list[str], allowed: list[tuple[str, str, str, str]]) -> bool:
    """Whether a row of the list has this fault on this page."""
    return any(c == check and (s == "*" or s in text) and (p == "*" or any(p in t for t in prints))
               for c, s, p, _ in allowed)


def check_run(run: Path, picture: float | None, allowed: list, only: set[int] | None = None,
              measured: Counter | None = None) -> list[dict]:
    """The faults of one run, each once, with the frames that have it; `only` those frames are looked at.
    `measured` gets how many "frames" and "strings" were."""
    if picture is None:
        settings = dict(line.replace(" ", "").split("=", 1) for line in (run / "settings.ini").read_text().splitlines()
                        if "=" in line)
        if "window_size" not in settings:
            raise SystemExit(f"{run}: settings.ini has no window_size; give the window's shape with --picture W:H")
        w, h = settings["window_size"].split("x")
        picture = int(w) / int(h)
    frames = read_draws(run / "run.log")
    prints = read_prints(run / "menu.log")
    found: dict[tuple[str, str, str], dict] = {}

    def add(number: int, page: list[str], check: str, text: str, what: str) -> None:
        """Keeps a fault; its place may differ a little from frame to frame."""
        key = (check, text, re.sub(r"[\d.-]+", "#", what))
        row = found.setdefault(key, {"check": check, "text": text, "what": what, "frames": [],
                                     "allowed": is_allowed(check, text, page, allowed)})
        row["frames"].append(number)

    for frame in frames.values():
        if only is not None and frame.number not in only:
            continue
        join(frame, prints)
        if measured is not None:
            measured["frames"] += 1
            measured["strings"] += len(frame.texts)
        for check, text, what in check_frame(frame, picture / (4 / 3) / 2):
            add(frame.number, frame.prints, check, text, what)
    for shot in sorted((run / "shots").glob("f*.png")):
        number = int(shot.stem[1:])
        if only is not None and number not in only:
            continue
        texts = [t for t, _ in prints.get(number, ([], 0))[0]]
        share = black_share(shot)
        if texts and share is not None and share > BLACK_SHARE:
            add(number, texts, "black", "", f"{share:.0%} of the picture is black, with text on it")
    return list(found.values())


def print_boxes(run: Path, number: int) -> None:
    """Lists what frame NUMBER drew, for reading a fault."""
    frame = read_draws(run / "run.log")[number]
    join(frame, read_prints(run / "menu.log"))
    for i in frame.items:
        if i.kind != "text":
            print(f"{i.kind:8} {i.box} {i.rgba:08x} {i.flags:#x} {i.image}{' whole' if i.whole else ''}")
    for t in frame.texts:
        print(f"text     {t.box} {t.glyphs[0].rgba:08x} {t.text!r}")


def main(argv: list[str] | None = None) -> int:
    """Checks the runs named and prints what is wrong."""
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("runs", type=Path, nargs="+")
    p.add_argument("--picture", help="the window's shape, W:H; without it the run's window_size")
    p.add_argument("--boxes", type=int, metavar="FRAME", help="only list what that frame drew")
    p.add_argument("--allowed", action="store_true", help="list the faults the disc has by design too")
    p.add_argument("--json", type=Path)
    a = p.parse_args(argv)
    if a.boxes is not None:
        print_boxes(a.runs[0], a.boxes)
        return 0
    shape = None
    if a.picture:
        w, h = a.picture.split(":")
        shape = float(w) / float(h)
    allowed = read_allowed()
    failed = 0
    every = {}
    for run in a.runs:
        lost = [name for name in ("run.log", "menu.log") if not (run / name).exists()]
        if lost:
            print(f"{run}: NOT CHECKED, no {' and no '.join(lost)}")
            failed += 1
            continue
        measured: Counter = Counter()
        rows = check_run(run, shape, allowed, measured=measured)
        if not measured["frames"]:
            print(f"{run}: NOT CHECKED, no frame was dumped (OPENRAC_DUMP_DRAWS)")
            failed += 1
            continue
        every[str(run)] = rows
        bad = [r for r in rows if not r["allowed"]]
        failed += len(bad)
        kinds = Counter(r["check"] for r in bad)
        print(f"{run}: " + (", ".join(f"{n} {k}" for k, n in sorted(kinds.items())) or "ok")
              + (f" ({len(rows) - len(bad)} by design)" if len(rows) != len(bad) else "")
              + f", {measured['frames']} frames and {measured['strings']} strings measured")
        for r in rows if a.allowed else bad:
            at = f"{r['frames'][0]}" + (f" and {len(r['frames']) - 1} more" if len(r["frames"]) > 1 else "")
            print(f"  {'(by design) ' if r['allowed'] else ''}{r['check']}: "
                  + (f"{shown(r['text'])} " if r["text"] else "") + f"{r['what']}; frame {at}")
    if a.json:
        a.json.write_text(json.dumps(every, indent=1) + "\n")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
