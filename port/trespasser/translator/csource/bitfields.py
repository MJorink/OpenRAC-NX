"""Bit-fields where the console's compiler put them, on Windows too.

GCC packs bit-fields: one starts at the next free bit unless it would cross a boundary of its declared
type, and what follows them starts after the last byte used. Microsoft's layout, which Clang uses when it
targets Windows and cannot be told not to, gives them whole units of their declared type, and a new unit
whenever that type's size changes. `unsigned long flag : 1; Vec3 v;` puts v 4 bytes after the flag's
start on the console and 8 on Windows.

A field's declared type only says how big its unit is: a bit-field no wider than an int is promoted by its
width and sign alone. So a run of bit-fields the two layouts place differently is written with the types
whose units end where the console's run does, which both layouts place alike.
"""

from __future__ import annotations

from dataclasses import dataclass, field

UNITS = {1: "char", 2: "short", 4: "int", 8: "long long"}


@dataclass(frozen=True)
class Bits:
    """One bit-field: its declaration's id, its first bit in the record, its width, its type's size."""
    id: str
    start: int
    width: int
    size: int


@dataclass
class Placed:
    types: dict[str, int] = field(default_factory=dict)  # a field's id -> its unit's size, when it changes
    least: int = 1                                       # the alignment the declared types gave the record
    wrong: bool = False                                  # a run no choice of units places


def microsoft(run: list[Bits]) -> tuple[list[int], int]:
    """Where Microsoft's layout starts each field of a run, and the byte after its last unit."""
    starts, size, at, end = [], 0, 0, run[0].start // 8
    for b in run:
        if b.size != size or at + b.width > end * 8:
            size, at = b.size, (end + b.size - 1) // b.size * b.size * 8
            end = at // 8 + size
        starts.append(at)
        at += b.width
    return starts, end


def units(run: list[Bits], limit: int, packed: bool) -> dict[str, int] | None:
    """A unit size for each field of a run that ends by the byte LIMIT; None when there is none."""
    if not run:
        return {}
    first = run[0]
    if first.start % 8:
        return None
    base = first.start // 8
    for size in [first.size, *(s for s in (8, 4, 2, 1) if s != first.size)]:
        end = (base + size) * 8
        if base + size > limit or (base % size and not packed):
            continue
        inside = [b for b in run if b.start < end]
        ends = [first.start] + [b.start + b.width for b in inside]
        if ends[-1] > end or any(b.start != e for b, e in zip(inside, ends)):
            continue  # a field crosses the unit's end, or the console left bits free in it
        rest = units(run[len(inside):], limit, packed)
        if rest is not None:
            return {**{b.id: size for b in inside}, **rest}
    return None


def place(runs: list[tuple[list[Bits], int]], packed: bool, least: int) -> Placed:
    """The runs of one record, each with the byte the next member (or the record's end) is at."""
    out = Placed(least=least)
    for run, limit in runs:
        starts, end = microsoft(run)
        if starts == [b.start for b in run] and end <= limit:
            continue
        found = units(run, limit, packed)
        if found is None:
            out.wrong = True
            continue
        out.types.update({b.id: found[b.id] for b in run if found[b.id] != b.size})
    return out
