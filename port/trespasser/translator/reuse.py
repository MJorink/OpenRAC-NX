# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""reuse: what one translation worked out, kept for the next (hostgen.py).

A unit's generated C depends on its own text, the headers it includes and what the lowering looks
up in the whole program (a callee's signature, an address). The first two are hashed (Texts). The
last is recorded, not guessed: the lowering is given a Program whose tables note every key asked of
them, present or not (watched), and a unit is reused only while each of those answers has the
fingerprint it had. An answer is fingerprinted whole, with everything it holds (spelled).

What cannot be recorded is never reused: a value of a kind spelled does not know, or an attribute
the lowering sets on the program, has the units it touches translated every time.

Not run on its own: hostgen.py imports it.
"""

from __future__ import annotations

import dataclasses
import enum
import hashlib
import os
import pickle
import re
from array import array
from collections.abc import Iterable, Mapping, Set
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from translator.catalogue.program import Program
from translator.links.linkmap import LinkMap


class Of(enum.Enum):
    """What was asked of an attribute other than one of its keys."""
    WHOLE = 1   # all of it
    TRUTH = 2   # whether it has anything
    ABSENT = 3  # whether the program has it


# ---- Fingerprints ----

class Unknown(TypeError):
    """A value of a kind that has no spelling here."""


_PLAIN = (int, float, str, bytes, bool, type(None))
_FIELDS: dict[type, tuple[str, ...]] = {}
_FROZEN: dict = {}


def spelled(v) -> str:
    """V and everything it holds as text: the same for equal values, whatever the hash seed, and
    another for any difference (a dictionary's order counts, a set has none)."""
    t = type(v)
    if t in _PLAIN:
        return repr(v)
    if t is tuple or t is list:
        return ("(" if t is tuple else "[") + ",".join(map(spelled, v)) + ")"
    if t is dict:
        return "{" + ",".join(f"{spelled(k)}:{spelled(x)}" for k, x in v.items()) + "}"
    if t is set or t is frozenset:
        return "<" + ",".join(sorted(map(spelled, v))) + ">"
    if isinstance(v, (set, frozenset)):
        # (hostgen.py's EveryFunction: what such a set has beside its members is in its class, which is code.)
        return t.__qualname__ + spelled(set(v))
    if t is re.Pattern:
        return f"re({v.pattern!r},{v.flags})"
    if t is LinkMap:
        # Each family once: `at` has it for every copy (tens of thousands of places).
        at = {place: (family.name, family.copies[0], column) for place, (family, column) in v.at.items()}
        return "LinkMap(" + ",".join(map(spelled, (v.low, v.complete, v.families, at, v.shapes, v.twin_places))) + ")"
    names = _FIELDS.get(t)
    if names is None:
        if not dataclasses.is_dataclass(t):
            raise Unknown(f"{t.__module__}.{t.__qualname__}")
        names = _FIELDS[t] = tuple(f.name for f in dataclasses.fields(t))
    frozen = t.__dataclass_params__.frozen
    if frozen and (known := _FROZEN.get((t, id(v)))) is not None:
        return known[1]
    held = getattr(v, "__dict__", None)
    # (An attribute set on it that is no field of its class counts as well.)
    more = sorted(held.keys() - set(names)) if held is not None and len(held) != len(names) else ()
    text = f"{t.__qualname__}(" + ",".join(spelled(getattr(v, n)) for n in names)
    text += "".join(f",{n}={spelled(held[n])}" for n in more) + ")"
    if frozen:
        _FROZEN[(t, id(v))] = (v, text)  # with V, so that its id stays its own
    return text


def digest(text: str) -> bytes:
    return hashlib.blake2b(text.encode("utf-8", "surrogatepass"), digest_size=16).digest()


# ---- A program that notes what is read ----

class _Table(Mapping):
    """A dictionary of the program: notes each key asked for, and a walk over it as all of it.
    Mapping, not dict: C code takes a dict's contents without asking its methods."""
    __slots__ = ("_d", "_n", "_seen")

    def __init__(self, d: dict, name: str, seen: set):
        self._d, self._n, self._seen = d, name, seen

    def get(self, key, default=None):
        self._seen.add((self._n, key))
        return self._d.get(key, default)

    def __getitem__(self, key):
        self._seen.add((self._n, key))
        return self._d[key]

    def __contains__(self, key):
        self._seen.add((self._n, key))
        return key in self._d

    def __bool__(self):
        self._seen.add((self._n, Of.TRUTH))
        return bool(self._d)

    def _all(self) -> dict:
        self._seen.add((self._n, Of.WHOLE))
        return self._d

    def __iter__(self):
        return iter(self._all())

    def __len__(self):
        return len(self._all())

    def keys(self):
        return self._all().keys()

    def values(self):
        return self._all().values()

    def items(self):
        return self._all().items()

    def __eq__(self, other):
        return self._all() == other

    __hash__ = None


class _Members(Set):
    """A set of the program, the same way."""
    __slots__ = ("_s", "_n", "_seen")

    def __init__(self, s: set | frozenset, name: str, seen: set):
        self._s, self._n, self._seen = s, name, seen

    @classmethod
    def _from_iterable(cls, it: Iterable) -> set:
        return set(it)

    def __contains__(self, key):
        self._seen.add((self._n, key))
        return key in self._s

    def __bool__(self):
        self._seen.add((self._n, Of.TRUTH))
        return bool(self._s)

    def _all(self):
        self._seen.add((self._n, Of.WHOLE))
        return self._s

    def __iter__(self):
        return iter(self._all())

    def __len__(self):
        return len(self._all())


# What the lowering keeps on the program for itself: each unit starts without it, since what one
# unit found there would be read without the lookups that made it.
SCRATCH = ("folded_cache",)


def index(program: Program) -> None:
    """Works out the tables that Program makes of itself when first asked, so that they are read as
    its other tables are (and once, not in each worker)."""
    program._any_place_owner()
    program._place_owner()
    program.function_at(-1, 0)
    program.run_places("")
    if program.looked_up:
        program.looked_up_number(next(iter(program.looked_up)))


def _attributes(program: Program) -> dict:
    """PROGRAM's attributes, those with their class's value included."""
    names = [f.name for f in dataclasses.fields(Program)]
    return {**{n: getattr(program, n) for n in names}, **vars(program)}


class Watched:
    """PROGRAM as the lowering is given it (program), and what was read there (seen)."""

    def __init__(self, program: Program):
        index(program)
        self.seen: set = set()
        self.loose = False  # an attribute was set that nothing here keeps track of
        seen, watch = self.seen, self

        def whole(name, value):
            def read(_self):
                seen.add((name, Of.WHOLE))
                return value
            return property(read)

        def absent(_self, name):
            if not name.startswith("__"):
                seen.add((name, Of.ABSENT))
            raise AttributeError(name)

        def put(self_, name, value):
            if name not in SCRATCH:
                watch.loose = True
                if isinstance(getattr(type(self_), name, None), property):
                    delattr(type(self_), name)
            object.__setattr__(self_, name, value)

        body: dict = {"__getattr__": absent, "__setattr__": put}
        tables = {}
        for name, value in _attributes(program).items():
            if name in SCRATCH:
                continue
            if type(value) is dict:
                tables[name] = _Table(value, name, seen)
            elif type(value) in (set, frozenset):
                tables[name] = _Members(value, name, seen)
            else:
                body[name] = whole(name, value)
        self.program = object.__new__(type("WatchedProgram", (Program,), body))
        self.program.__dict__.update(tables)

    def start(self) -> None:
        """Before each unit."""
        self.seen.clear()
        for name in SCRATCH:
            self.program.__dict__.pop(name, None)


class Answers:
    """The fingerprint of what PROGRAM answers to a (attribute, key), worked out once each."""

    def __init__(self, program: Program):
        index(program)
        self._at = _attributes(program)
        self._known: dict = {}

    def of(self, asked: tuple) -> bytes | None:
        """None for an answer that has no spelling."""
        if asked not in self._known:
            self._known[asked] = self._work_out(*asked)
        return self._known[asked]

    def _work_out(self, name: str, key) -> bytes | None:
        if name not in self._at:
            return b"absent"
        value = self._at[name]
        if key is Of.ABSENT:
            return b"present"
        if key is Of.TRUTH:
            return b"yes" if value else b"no"
        try:
            if key is Of.WHOLE:
                return digest(spelled(value))
            if isinstance(value, dict):
                return digest("=" + spelled(value[key])) if key in value else b"missing"
            return b"in" if key in value else b"missing"
        except Unknown:
            return None


# ---- The texts a unit is read from ----

def files_below(folder: str) -> list[tuple[str, tuple[int, int]]]:
    """Every file under FOLDER with its size and time, which Windows gives with the listing."""
    out, folders = [], [folder]
    while folders:
        try:
            entries = list(os.scandir(folders.pop()))
        except OSError:
            continue
        for entry in entries:
            if entry.is_dir():
                folders.append(entry.path)
            else:
                st = entry.stat()
                out.append((os.path.normpath(entry.path), (st.st_size, st.st_mtime_ns)))
    return out


def _bytes_of(path: str) -> bytes | None:
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError:
        return None


def read_all(paths: list[str]) -> dict[str, bytes]:
    """What each of PATHS holds, on several threads: opening one is a wait, on Windows most of the time."""
    with ThreadPoolExecutor(16) as pool:
        return {p: data for p, data in zip(paths, pool.map(_bytes_of, paths, chunksize=64)) if data is not None}


_INCLUDE = re.compile(rb'^[ \t]*#[ \t]*include(?:_next)?[ \t]*(?:"([^"\n]+)"|<([^>\n]+)>|(\S))', re.M)


class Texts:
    """Fingerprints of prepared files with everything they include, however conditionally.

    ROOT is the prepared copy, FOLDERS the -I directories (relative to ROOT or absolute), ALWAYS the
    files each unit is read with. A file that an #include could find in several places counts in each."""

    def __init__(self, root: Path, folders: Iterable[str | Path], always: Iterable[str] = (), earlier: Texts | None = None):
        """EARLIER: the files as another Texts read them; read again only where size or time say so."""
        self.root = os.path.normpath(root)
        self.folders = [os.path.normpath(os.path.join(self.root, str(f))) for f in folders]
        # Each file's hash, the names it includes and whether it includes one by a macro.
        self._files: dict[str, tuple[bytes, tuple[str, ...], bool] | None] = {}
        self._included: dict[str, tuple[str, ...]] = {}
        self._places: dict[tuple[str, str | None], list[str]] = {}
        self._stamps = dict(files_below(self.root))
        if earlier is not None:
            self._files = {p: read for p, read in earlier._files.items()
                           if read is not None and earlier._stamps.get(p) == self._stamps.get(p)}
        self._data = read_all([p for p in self._stamps if p not in self._files and p.endswith((".c", ".h", ".inc"))])
        self._always = [p for name in always for p in self._found(name, None)]

    def _read(self, path: str) -> tuple[bytes, tuple[str, ...], bool] | None:
        if path not in self._files:
            data = self._data.pop(path, None)
            if data is None and (data := _bytes_of(path)) is None:
                self._files[path] = None
                return None
            names, by_macro = {}, b"__has_include" in data
            if b"include" in data:
                for quoted, angled, other in _INCLUDE.findall(data):
                    if other:
                        by_macro = True
                    else:
                        names[(quoted or angled).decode("utf-8", "surrogateescape")] = None
            self._files[path] = (hashlib.blake2b(data, digest_size=16).digest(), tuple(names), by_macro)
        return self._files[path]

    def _found(self, name: str, here: str | None) -> list[str]:
        """Every file that NAME, included from the folder HERE, can be."""
        if (name, here) not in self._places:
            places = ([here] if here is not None else []) + self.folders
            paths = dict.fromkeys(os.path.normpath(os.path.join(p, name)) for p in places)
            self._places[name, here] = [p for p in paths if self._read(p) is not None]
        return self._places[name, here]

    def _includes(self, path: str) -> tuple[str, ...]:
        if path not in self._included:
            read, here = self._read(path), os.path.dirname(path)
            self._included[path] = tuple(dict.fromkeys(p for n in (read[1] if read else ()) for p in self._found(n, here)))
        return self._included[path]

    def of(self, rel: str) -> bytes | None:
        """The fingerprint of ROOT/REL; None when what it includes cannot be told from its text."""
        files = self.includes(rel) | {self.path(rel)}
        h = hashlib.blake2b(digest_size=16)
        for path in sorted(files):
            read = self._read(path)
            if read is None or read[2]:
                return None
            h.update(path.encode("utf-8", "surrogateescape") + b"\0" + read[0])
        return h.digest()

    def path(self, rel: str) -> str:
        return os.path.normpath(os.path.join(self.root, rel))

    def includes(self, rel: str) -> set[str]:
        """The files ROOT/REL is read with, itself left out."""
        start = self.path(rel)
        seen, stack = set(), [start, *self._always]
        while stack:
            path = stack.pop()
            if path not in seen:
                seen.add(path)
                stack.extend(self._includes(path))
        return seen - {start}

    def changed(self, after: Texts) -> set[str]:
        """The files read here that AFTER finds different (or gone)."""
        return {p for p, read in self._files.items() if read is not None and (after._read(p) or (None,))[0] != read[0]}


# ---- What is kept ----

def load(path: Path, made_by: bytes) -> dict:
    """What PATH keeps, if the same tool with the same settings (MADE_BY) wrote it."""
    try:
        with open(path, "rb") as f:
            if pickle.load(f) != made_by:
                return {}
            kept = pickle.load(f)
    except (OSError, EOFError, ValueError, TypeError, AttributeError, ImportError, IndexError, pickle.UnpicklingError):
        return {}
    return kept if isinstance(kept, dict) else {}


def save(path: Path, made_by: bytes, kept: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f"{path.name}.{os.getpid()}.tmp")
    with open(tmp, "wb") as f:
        pickle.dump(made_by, f, protocol=4)
        pickle.dump(kept, f, protocol=4)
    os.replace(tmp, path)


class Lookups:
    """Many units' lookups, each distinct one kept once: a unit has the numbers of its own."""

    def __init__(self, asked: Iterable[tuple] = ()):
        self.asked = list(asked)
        self._number = {a: i for i, a in enumerate(self.asked)}

    def numbers(self, asked: Iterable[tuple]) -> array:
        out = array("I")
        for a in asked:
            n = self._number.get(a)
            if n is None:
                n = self._number[a] = len(self.asked)
                self.asked.append(a)
            out.append(n)
        return out


def combined(answers: Iterable[bytes | None]) -> bytes | None:
    """One fingerprint of several ANSWERS in their order, or None when one of them has none."""
    answers = list(answers)
    return None if None in answers else hashlib.blake2b(b"\0".join(answers), digest_size=16).digest()


def stamp(path: Path) -> tuple[int, int] | None:
    """A file's size and time; None when it is not there."""
    try:
        st = os.stat(path)
    except OSError:
        return None
    return st.st_size, st.st_mtime_ns
