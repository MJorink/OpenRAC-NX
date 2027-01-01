# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Clang reads one translation unit as the console's C and gives its AST.

The unit is read for a 32-bit little-endian MIPS target, so every type has
the console's size and layout, in GNU C89 as GCC 2.95 accepted it. What
Clang refuses that GCC 2.95 accepted is fixed in the prepared copy, driven
by Clang's own diagnostics (fix_from_diagnostics), and recorded.

Not run on its own: hostgen.py and versionmap's carry_functions.py and xcheck.py import it.
"""

from __future__ import annotations

import contextlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

# Clang's JSON AST nests one level per operand, so a long chain of `else if`s or a
# long sum in matched C goes past Python's default 1,000 frames in the recursive
# walkers here and in the translators. Python 3.12+ keeps pure-Python frames off
# the C stack, so a higher limit is safe.
sys.setrecursionlimit(max(sys.getrecursionlimit(), 100_000))

# GCC 2.95 accepted these; Clang makes them errors unless told otherwise.
RELAXED = [
    "-Wno-error=implicit-function-declaration",
    "-Wno-error=implicit-int",
    "-Wno-error=int-conversion",
    "-Wno-error=incompatible-pointer-types",
    "-Wno-error=incompatible-function-pointer-types",
    "-Wno-error=return-type",
    "-Wno-error=return-mismatch",
    "-Wno-error=int-to-pointer-cast",
]


# The C library's functions that take a va_list (prep.py _VA_BUILTINS).
VA_FUNCTIONS = ("vfprintf", "vprintf", "vsprintf", "vsnprintf", "vfscanf", "vscanf", "vsscanf")


def clang_binary() -> str:
    """The Clang to run: OPENRAC_CLANG, else the first clang on PATH (exits when there is none)."""
    if os.environ.get("OPENRAC_CLANG"):
        return os.environ["OPENRAC_CLANG"]
    for name in ("clang", "clang-18", "clang-17", "clang-19", "clang-20"):
        path = shutil.which(name)
        if path:
            return path
    raise SystemExit("hostgen needs Clang (clang on PATH) to read the decompilation's C")


@dataclass
class Unit:
    """One prepared C file and its Clang AST."""
    path: Path                      # the prepared copy, relative paths inside
    ast: dict
    fixes: list[str] = field(default_factory=list)


# Clang's internal aliases for the target's size_t and ptrdiff_t (mipsel: 32-bit).
_TARGET_TYPES = {"__size_t": "unsigned int", "__ptrdiff_t": "int"}
_CLANG_ALIASES = re.compile(r"\b(?:__size_t|__ptrdiff_t)\b")


# Set for hostgen.json "vu0_state": "program" (hostgen.py): asm_strings reads continued macros.
SHARED_VU0 = "-DOPENRAC_VU0_STATE_PROGRAM"


def base_flags(includes: list[Path], defines: list[str]) -> list[str]:
    """The Clang flags that read the decompilation's C as the PS2 build does, with its includes and
    defines."""
    flags = [
        "--target=mipsel-linux-gnu", "-std=gnu89", "-fsyntax-only", "-w", "-ferror-limit=50",
        "-fsigned-char", "-nostdinc",
        # include_asm.h: no file-scope asm when M2CTX is set; INCLUDE_ASM marks the
        # function as one that is still assembly, which hostgen reads back.
        "-DM2CTX", "-DOPENRAC_HOSTGEN",
        "-DINCLUDE_ASM(FOLDER,NAME)=extern int openrac_asm_##NAME",
        "-DINCLUDE_RODATA(FOLDER,NAME)=",
    ] + RELAXED
    for inc in includes:
        flags += ["-I", str(inc)]
    flags += ["-include", "openrac_hostgen.h"]
    # A game function of one of these names takes the console's va_list, a game pointer: Clang must not
    # give it the C library's own type (prep.rename_va_builtins does it for the labelled ones).
    flags += [f"-fno-builtin-{name}" for name in VA_FUNCTIONS]
    for d in defines:
        flags.append(f"-D{d}")
    return flags


def run(clang: str, path: Path, cwd: Path, flags: list[str], json_out: bool) -> subprocess.CompletedProcess:
    """Run Clang on PATH in CWD (with JSON_OUT, dumping the AST as JSON) and return the process."""
    cmd = [clang, *flags]
    if json_out:
        cmd += ["-Xclang", "-ast-dump=json"]
    # Keep source locations comparable with hostgen's slash-separated unit names,
    # including the locations embedded in Clang's anonymous type names.
    cmd.append(path.as_posix())
    # Never let a compiler cache answer this. hostgen asks about a prepared copy it has just
    # rewritten, and ccache's inode cache can then give the answer to what the file held before
    # (a cache hit kept a conflicting declaration's check quiet, while the AST dump after it
    # failed): `clang` on PATH is ccache's wrapper on Fedora, and the port's build sets one up
    # (cmake/FastBuild.cmake). The AST dumps cannot be cached anyway.
    env = dict(os.environ, CCACHE_DISABLE="1")
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, errors="replace", env=env)


_DIAG = re.compile(r"^(?P<file>(?:[A-Za-z]:)?[^:\n]+):(?P<line>\d+):(?P<col>\d+): (?P<kind>error|note): (?P<msg>.*)$", re.M)


def _move_arrays(lines: list[str], code_lines: set[int], at: int, tag: str, included: int) -> bool:
    """Drops a temporary body when a later header supplies the record and moves its extern arrays with it."""
    body = re.compile(rf"(?:struct|union) {tag} \{{ char openrac_incomplete_{tag}; \}}; ")
    if not body.search(lines[at]):
        return False
    # Later includes can be interleaved with functions that already use the array. Clang's
    # include stack gives the line that brought in the definition, even through another header.
    last = max((n for n in code_lines if n <= included and re.match(r"\s*#\s*include\b", lines[n])), default=-1)
    if last <= at:
        return False
    # Keep the next directive (and any continuation lines) at the start of its line.
    after = last + 1
    while after < len(lines) and (lines[after].lstrip().startswith("#") or lines[after - 1].endswith("\\")):
        after += 1
    # Clang points at the bracket. The declaration can start on another line, share a line
    # with a typedef, or name several arrays. Only the extern declarations move.
    before = body.sub("", "\n".join(lines[:last]))
    names = [tag, *re.findall(rf"\btypedef\s+(?:struct|union)\s+{tag}\s+(\w+)\s*;", before)]
    arrays = re.compile(rf"(?:^|(?<=;))[ \t]*extern\s+(?:const\s+)?(?:(?:struct|union)\s+)?"
                        rf"(?:{'|'.join(names)})\s+(?:const\s+)?\w+\s*\[[^;{{}}#]*;", re.M)
    moved = []

    def take(m: re.Match) -> str:
        if before.count("\n", 0, m.start()) not in code_lines:
            return m[0]
        moved.append(m[0].strip().replace("\n", " "))
        return "\n" * m[0].count("\n")

    before = arrays.sub(take, before)
    if not moved:
        return False
    lines[:last] = before.split("\n")
    if after == len(lines):
        lines.append("")
    lines[after] = " ".join([*moved, lines[after]])
    return True


def fix_from_diagnostics(text: str, stderr: str, rel: str) -> tuple[str, list[str]]:
    """Fixes, in the prepared copy, what Clang refuses and GCC 2.95 took.

    - "conflicting types for 'f'" after an implicit declaration: f is called
      before it is declared or defined in the same file, so GCC 2.95 gave
      that call an implicit `int f()`. The call is renamed to an alias with
      exactly that declaration and f's symbol (an asm label), declared at
      the start of the function that makes the call; f's own declaration
      and definition stay as they are.
    - An inline assembly statement whose constraints or registers Clang
      does not know (VU0 statements on GCC's "j" registers reach Clang as
      "m", prep.py, and lower.py writes them as C, vu0asm.py): replaced by
      a call to openrac_hostgen_asm() (on the same lines), so the function
      becomes a stub that says why.
    - "conflicting types for 'f'" after an earlier declaration or definition
      of f: the later declaration, and the calls after it, use an alias of
      f's symbol. So does a later definition of f that contradicts an
      earlier declaration (a shared header that says `void *` where the
      body takes `float *`): the alias is declared with f's symbol on the
      definition's own line, and the definition is the alias's.
    - A later global declaration that contradicts a function-local extern
      gets its own C name and the same assembler symbol.
    - An asm label Clang refuses (given after the function's first use, or
      a second spelling of one already given): removed from that
      declaration, and the name recorded as an alias of the label's symbol
      ("alias NAME SYMBOL" in the fixes), which hostgen follows.
    - "too few arguments to function call": a call to a K&R function with
      fewer arguments than its definition. The missing ones are passed as
      openrac_hostgen_unset(): 0, or with hostgen.json "unpassed_registers" the
      caller's own arguments in those registers, as on the console (lower.py).

    An array of an incomplete record gets a temporary body. If a later header defines
    that record, the declaration moves below the includes. Line counts stay the same.
    """
    lines = text.split("\n")
    code_lines = _lines_outside_comments(text)
    fixes = []
    diags = list(_DIAG.finditer(stderr))
    # The lines Clang named for a name: the declarations that contradict each other. Renaming
    # one of them must not rename another into its alias (pause.c declares func_001F75D0 twice
    # with other types, and each needs an alias of its own).
    declared: dict[str, set[int]] = {}
    for k, d in enumerate(diags):
        m = re.match(r"(?:conflicting types for|redefinition of) '(\w+)'", d["msg"])
        if not m or d["kind"] != "error":
            continue
        where = declared.setdefault(m.group(1), set())
        where.add(int(d["line"]) - 1)
        note = diags[k + 1] if k + 1 < len(diags) else None
        if note is not None and note["kind"] == "note":
            where.add(int(note["line"]) - 1)
    inserts: dict[int, list[str]] = {}
    incomplete = set()
    cast_lines: set[int] = set()
    for k, d in enumerate(diags):
        note = diags[k + 1] if k + 1 < len(diags) else None
        if (d["kind"] == "error" and d["msg"].startswith("conflicting asm label")
                and not d["file"].replace("\\", "/").endswith(rel) and note is not None and note["kind"] == "note"
                and note["file"].replace("\\", "/").endswith(rel)):
            # A header gives a function another label than a declaration earlier in this file
            # (FUN_001f99c0 there, func_001F99C0 here). GCC kept the first: this file's declaration
            # and its uses take an alias name with its own label, and the header's stands alone.
            at = int(note["line"]) - 1
            lm = re.search(r"\b(\w+)\s*\([^;{]*\)\s*(?:__asm__|asm)\s*\(\s*\"([^\"]+)\"\s*\)", lines[at])
            if lm:
                name = lm.group(1)
                alias = f"{name}__openrac_decl_{at + 1}"
                lines[at] = lines[at][:lm.start(1)] + alias + lines[at][lm.end(1):]
                for j in range(at + 1, len(lines)):
                    lines[j] = re.sub(rf"\b{name}\b", alias, lines[j])
                fixes.append(f"line {at + 1}: {name}, labelled {lm.group(2)} here and otherwise in a header, kept apart")
            continue
        m = re.match(r"redefinition of '(\w+)'", d["msg"])
        if (m and d["kind"] == "error" and note is not None and note["kind"] == "note"
                and note["file"].replace("\\", "/").endswith(rel)):
            at = int(note["line"]) - 1
            stack = re.findall(r"^In file included from (.+):(\d+):$", stderr[:d.start()], re.M)
            included = next((int(n) - 1 for path, n in reversed(stack) if path.replace("\\", "/").endswith(rel)),
                            len(lines))
            if _move_arrays(lines, code_lines, at, m.group(1), included):
                fixes.append(f"line {at + 1}: an array of {m.group(1)} declared after the header that completes it")
                continue
        if d["kind"] != "error" or not d["file"].replace("\\", "/").endswith(rel):
            continue
        msg = d["msg"]
        line = int(d["line"]) - 1
        col = int(d["col"]) - 1
        m = re.match(r"unsupported inline asm: input with type '[^']*'(?: \(aka 'float'\))? matching output with type '[^']*'(?: \(aka '(\w+)'\))?", msg)
        if m and "'float'" in msg:
            # A float in the general register of an integer output (`"=r"(r) : "0"(x)`): its word.
            tie = next((t for t in re.finditer(r'("\d+"\s*\()(\w+)\)', lines[line]) if t.start(1) <= col < t.end()), None)
            if tie is not None:
                kind = "openrac_ti" if m.group(1) == "__int128" else "int"
                lines[line] = (lines[line][:tie.end(1)] + f"({kind})(*(int *)&({tie.group(2)})))" + lines[line][tie.end():])
                fixes.append(f"line {line + 1}: the word of the float {tie.group(2)} in an integer register")
                continue
        m = re.match(r"redeclaration of '(\w+)' with a different type", msg)
        # an extern of a variable: plain, of an anonymous struct ({...}), or with attributes
        if m and re.match(r"^\s*extern\b(?:[^;{}]|\{[^{}]*\})*;\s*$", lines[line]) \
                and not re.search(rf"\b{m.group(1)}\s*\(", lines[line]):
            name = m.group(1)
            alias = f"{name}__openrac_decl_{line + 1}"
            decl = re.sub(rf"\b{name}\b", alias, lines[line], count=1)
            if not re.search(r"\b(?:__asm__|asm|SDATA|SBSS)\b", decl):
                label = f' __asm__("{name}")'
                attrs = re.search(r"((?:[ \t]+(?:__attribute__\s*\(\([^;]*?\)\)|[A-Z][A-Z0-9_]*(?:\([^;()]*\))?))+)\s*;\s*$", decl)
                if attrs:
                    pos = attrs.start(1)
                    decl = decl[:pos] + label + decl[pos:]
                else:
                    decl = re.sub(r";\s*$", label + ";", decl)
            lines[line] = decl
            for j in range(line + 1, len(lines)):
                lines[j] = re.sub(rf"\b{name}\b", alias, lines[j])
            fixes.append(f"line {line + 1}: global declaration of {name} kept apart from a local extern")
            continue
        m = re.match(r"(?:conflicting types for|redefinition of) '(\w+)'", msg)
        if m:
            name = m.group(1)
            note = diags[k + 1] if k + 1 < len(diags) else None
            if note is None or note["kind"] != "note":
                continue
            if note["msg"].startswith(("previous definition is here", "previous declaration is here")):
                # A later declaration that contradicts an earlier one: it and the
                # calls after it use an alias of the same symbol (hostgen matches
                # every call to the definition's parameters anyway).
                alias = f"{name}__openrac_decl_{line + 1}"
                decl = re.sub(rf"\b{name}\b", alias, lines[line], count=1)
                what = "a second declaration"
                # The symbol is the name's own, not an alias an earlier contradiction gave it: a
                # third declaration of func_0038CE20 in Veldin's L01_0035F480.c, after a second one
                # had become func_0038CE20__openrac_decl_140, contradicts that alias and was labelled
                # with it, so its calls went to the executable's code at 0x0038CE20 (another routine)
                # instead of the level's vector scale.
                symbol = re.sub(r"(?:__openrac_decl_\d+)+$", "", name)
                if re.search(r"__asm__\s*\(", decl):
                    # Already labelled with its symbol: the label stays the alias's.
                    n = 1
                elif (re.search(rf"\b{alias}\s*(?:\[[^\]]*\]\s*)*=", decl)
                      or re.fullmatch(rf"[ \t]+(?!extern\b)\w[\w \t*]*\b{alias}\s*(?:\[[^\]]*\]\s*)*;\s*", decl)):
                    # A local that repeats a parameter's name, with an initializer or without (GCC 2.95 only
                    # warned: rac4's func_L01_003CA498 reads `u8 *object = *(u8 **)(object + 0xAC)`).
                    # Its initializer reads the parameter, so the local takes the alias and no
                    # label: an automatic variable has no symbol.
                    n = 1
                    what = "a local that repeats a parameter's name"
                else:
                    decl, n = re.subn(r"\)\s*;", f') __asm__("{symbol}");', decl, count=1)
                if n == 0 and note["msg"].startswith("previous declaration is here"):
                    # Not a declaration but the definition, which says other types than a
                    # declaration before it (a shared header's `void *` where the body takes
                    # `float *`). A definition cannot carry an asm label, so the alias is
                    # declared with it first, from the definition's own heading, on its line.
                    end = line
                    while end < len(lines) - 1 and end - line < 8 and "{" not in lines[end] and ";" not in lines[end]:
                        end += 1
                    heading = " ".join(lines[line:end] + [lines[end].split("{", 1)[0]])
                    if "{" in lines[end] and ";" not in heading:
                        heading = re.sub(rf"\b{name}\b", alias, heading, count=1).strip()
                        decl = f'{heading} __asm__("{symbol}"); {decl}'
                        what = "the definition"
                        n = 1
                if n == 0:
                    continue
                lines[line] = decl
                base = name.split("__openrac_decl_")[0]
                own = lines[line][:1].isspace()  # a declaration inside a function ends with it
                for j in range(line + 1, len(lines)):
                    own = own and not lines[j].startswith("}")
                    if j in declared.get(name, ()):
                        continue  # another declaration of the same name: it is kept apart on its own
                    lines[j] = re.sub(rf"(?<!\")\b{name}\b", alias, lines[j])  # not in another's asm label
                    # In the function a declaration stands in, a call that an earlier contradiction gave
                    # its alias to is this one's: its arguments convert to these types.
                    if own and "__asm__" not in lines[j]:
                        lines[j] = re.sub(rf"\b{base}(?:__openrac_decl_\d+)+\b", alias, lines[j])
                fixes.append(f"line {line + 1}: {what} of {name} that contradicts the first, kept apart")
                continue
            if "implicit declaration" not in note["msg"]:
                continue
            use, use_col = int(note["line"]) - 1, int(note["col"]) - 1
            src = lines[use]
            # The call may spell f through a macro (include/names.h).
            word = re.match(r"\w+", src[use_col:])
            if word is None:
                continue
            alias = f"{name}__openrac_implicit_{use + 1}"
            lines[use] = src[:use_col] + alias + src[use_col + word.end():]
            at = _function_start(lines, code_lines, use)
            inserts.setdefault(at, []).append(f'int {alias}() __asm__("{name}");')
            fixes.append(f"line {use + 1}: {name} called before its declaration, as int {name}()")
            continue
        if msg.startswith(("cannot apply asm label to variable after its first use", "conflicting asm label")):
            # A variable's label: GCC 2.95 kept the first label a name was given (rac1/ntsc's
            # l16 rocket.c reads D_0015ED6C where a later line says D_0015EE6C), and took a label
            # after a use. The label at the error's column goes; when it names another symbol than
            # the variable's own, the name is recorded as an alias of it, which hostgen follows.
            src = lines[line]
            vm = re.compile(r"\b(\w+)(\s*\[[^\]]*\])?\s*(?:__asm__|asm)\s*\(\s*\"([^\"]+)\"\s*\)").search(src, max(col - 1, 0))
            if vm and vm.start() <= col + 1 and not re.match(r"\s*\(", src[vm.end(1):]):
                lines[line] = src[:vm.end(2) if vm.group(2) else vm.end(1)] + src[vm.end():]
                if msg.startswith("conflicting"):
                    fixes.append(f"line {line + 1}: second asm label {vm.group(3)} for {vm.group(1)} removed (GCC kept the first)")
                elif vm.group(3) != vm.group(1):
                    fixes.append(f"alias {vm.group(1)} {vm.group(3)}")
                else:
                    fixes.append(f"line {line + 1}: asm label repeating {vm.group(1)} after its use removed")
                continue
        if msg.startswith(("cannot apply asm label to function after its first use", "conflicting asm label")):
            # The label may be on a declaration that runs over several lines, and for a conflict
            # it may be on the earlier declaration the note points at, not on this line.
            places = [line]
            note = diags[k + 1] if k + 1 < len(diags) else None
            if note is not None and note["kind"] == "note" and note["file"].replace("\\", "/").endswith(rel):
                places.append(int(note["line"]) - 1)
            for at in places:
                end = at
                while end < len(lines) - 1 and end - at < 6 and ";" not in lines[end] and "{" not in lines[end]:
                    end += 1
                window = "\n".join(lines[at:end + 1])
                lm = re.search(r"\b(\w+)\s*\(([^;{]*)\)\s*(__asm__|asm)\s*\(\s*\"([^\"]+)\"\s*\)", window)
                if not lm:
                    continue
                cut = window[:lm.start(3)] + re.sub(r"[^\n]", " ", window[lm.start(3):lm.end()]) + window[lm.end():]
                lines[at:end + 1] = cut.split("\n")
                if msg.startswith("cannot apply") or at != line:
                    fixes.append(f"alias {lm.group(1)} {lm.group(4)}")
                else:
                    fixes.append(f"line {line + 1}: second asm label {lm.group(4)} for {lm.group(1)} removed")
                break
            continue
        m = re.match(r"unknown register name '\$?(v[fi]\d+)' in asm", msg)
        if m and 0 <= line < len(lines) and _drop_vu0_clobber(lines, line, col, m.group(1)):
            # A VU0 register in the statement's clobbers ("vf1", "vf2"), which Clang has no name for. It
            # tells GCC only what the statement writes, and the port keeps none of those registers: the
            # clobber goes and the statement stays, so vu0_assembly sees its instructions and
            # "vu0_assembly_from_retail" translates the function from its assembly. Made a stub, it did
            # nothing: Veldin's func_L01_003AA658 and Annihilation Nation's func_L07_0035CC10.
            fixes.append(f"line {line + 1}: VU0 register {m.group(1)} dropped from the inline assembly's clobbers")
            continue
        if re.match(r"(invalid (output|input) constraint|unknown register name|invalid operand in inline asm"
                    r"|couldn't allocate .* inline asm|invalid lvalue in asm (input|output))", msg):
            replaced = _replace_asm(lines, line, col)
            if replaced:
                fixes.append(f"line {line + 1}: inline assembly Clang cannot read, made a stub")
            continue
        m = re.match(r"array has incomplete element type (?:'[^']*' \(aka )?'(?:const )?(struct|union) (\w+)'", msg)
        if m:
            # `typedef struct L05Glyph L05Glyph; extern L05Glyph D_L05_002A2DB0[];` (rac2-decomp's
            # L05_003008C0.c): GCC 2.95 took an array of a record it never completes, which the
            # unit only passes by address. Clang wants the record complete: it gets a body of its
            # own on that line. Nothing in the unit can index it or take its size, or GCC would
            # have refused too, so the body changes no code.
            kind, tag = m.groups()
            if tag not in incomplete and f"openrac_incomplete_{tag}" not in text:
                incomplete.add(tag)
                # Start before the whole declaration, even if this line ends one and begins another.
                while line and lines[line - 1].strip() and not re.search(r"^\s*#|[;{}]\s*$|\*/\s*$", lines[line - 1]):
                    line -= 1
                inserts.setdefault(line, []).append(f"{kind} {tag} {{ char openrac_incomplete_{tag}; }};")
                fixes.append(f"line {line + 1}: an array of {kind} {tag}, never completed, given a body")
            continue
        m = re.match(r"use of '(\w+)' with tag type that does not match previous declaration", msg)
        if m and note is not None and note["kind"] == "note":
            # GCC 2.95 went by the tag even when a cast used the other record kind.
            found = re.match(rf"(struct|union)\s+{m.group(1)}\b", lines[line][col:])
            if found:
                kind = "union" if found.group(1) == "struct" else "struct"
                lines[line] = lines[line][:col] + kind + lines[line][col + len(found.group(1)):]
                fixes.append(f"line {line + 1}: {m.group(1)} read as the {kind} it is")
            continue
        m = re.match(r"too few arguments to function call, expected (\d+), have (\d+)", msg)
        if m:
            want, have = int(m.group(1)), int(m.group(2))
            src = lines[line]
            pad = ", ".join(["openrac_hostgen_unset()"] * (want - have))
            if have:
                pad = ", " + pad
            if 0 <= col < len(src) and src[col] == ")":
                lines[line] = src[:col] + pad + src[col:]
                fixes.append(f"line {line + 1}: passed {want - have} missing argument(s) as unset")
            continue
        if msg.startswith("assignment to cast is illegal") and line not in cast_lines:
            # One on a line at a time: the change moves the columns after it, and Clang is asked again.
            written = _written_cast(lines[line], col)
            if written:
                lines[line] = written
                cast_lines.add(line)
                fixes.append(f"line {line + 1}: a cast that is written to, made a store of its type")
    for at, decls in inserts.items():
        lines[at] = " ".join(dict.fromkeys(decls)) + " " + lines[at]
    return "\n".join(lines), fixes


def _written_cast(src: str, col: int) -> str | None:
    """`(s8)moby->seq = x` as `(*(s8 *)&moby->seq) = x`: GCC 2.95 took a cast as the place a value is
    written to (its cast-as-lvalue extension). For a cast that keeps the size, all the game's code has,
    the two are the same store. None when the text at COL is not a cast of a variable or a member."""
    m = re.compile(r"\(\s*((?:unsigned |signed )?\w+(?:\s*\*+)?)\s*\)\s*(?=[A-Za-z_])").match(src, col)
    if m is None:
        return None
    end = re.compile(r"\w+").match(src, m.end()).end()
    while member := re.compile(r"(?:\.|->)\w+").match(src, end) or (
            (close := _bracketed(src, end)) and re.compile(r"\]").match(src, close)
            if src[end:end + 1] == "[" else None):
        end = member.end()
    star = "*" if m.group(1).endswith("*") else " *"
    return f"{src[:col]}(*({m.group(1)}{star})&{src[m.end():end]}){src[end:]}"


def _drop_vu0_clobber(lines: list[str], line: int, col: int, reg: str) -> bool:
    """Blanks the clobber string Clang points at (`"vf1"` or `"$vf1"`) and a comma next to it, keeping every
    column, so the other diagnostics on the line still point at their places. False when the text there is
    not that clobber."""
    src = lines[line]
    m = re.compile(r'"\$?' + re.escape(reg) + r'"').match(src, col)
    if m is None:
        return False
    start, end = m.span()
    after = re.compile(r"\s*,").match(src, end)
    if after:
        end = after.end()
    else:
        before = re.search(r",\s*$", src[:start])
        if before:
            start = before.start()
    lines[line] = src[:start] + " " * (end - start) + src[end:]
    return True


def _replace_asm(lines: list[str], line: int, col: int) -> bool:
    """Replaces the asm statement around (line, col) with openrac_hostgen_asm(), keeping every line
    break."""
    text = "\n".join(lines)
    offsets = [0]
    for ln in lines:
        offsets.append(offsets[-1] + len(ln) + 1)
    at = offsets[line] + col
    starts = [m.start() for m in re.finditer(r"\b(?:__asm__|__asm|asm)\b", text[:at])]
    if not starts:
        return False
    start = starts[-1]
    j = text.find("(", start)
    depth = 0
    end = None
    while 0 <= j < len(text):
        ch = text[j]
        if ch == '"':
            j += 1
            while j < len(text) and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
        elif ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                end = text.find(";", j)
                break
        j += 1
    if end is None or end < 0 or end + 1 < at:
        # No statement around the place Clang points at (one written over already in this round):
        # the statement before it is another one, left alone.
        return False
    stmt = text[start:end + 1]
    call = "openrac_hostgen_asm();"
    # The statement's text blanked, its line breaks kept. The call takes the place of its start,
    # up to its first line break: `__asm__ (` alone on a line is shorter than the call, and a
    # break the call wrote over moved every later line up one, so the fixes of later diagnostics
    # (L07_003C7468.c's definitions after func_L07_003C8BA0's assembly) went to the line above.
    blank = "".join("\n" if ch == "\n" else " " for ch in stmt)
    first_break = blank.find("\n")
    cut = len(call) if first_break < 0 else min(len(call), first_break)
    new = text[:start] + call + blank[cut:] + text[end + 1:]
    lines[:] = new.split("\n")
    return True


def _lines_outside_comments(text: str) -> set[int]:
    """The lines that do not start inside a block comment."""
    inside = False
    out = set()
    for i, line in enumerate(text.split("\n")):
        if not inside:
            out.add(i)
        j = 0
        while j < len(line):
            if inside:
                end = line.find("*/", j)
                if end < 0:
                    break
                inside = False
                j = end + 2
            else:
                start = line.find("/*", j)
                slash = line.find("//", j)
                if start < 0 or (0 <= slash < start):
                    break
                inside = True
                j = start + 2
    return out


_FUNC_START = re.compile(r"^(?:static\s+|extern\s+)?[A-Za-z_][\w\s\*]*\b\w+\s*\(")


def _function_start(lines: list[str], code_lines: set[int], use: int) -> int:
    """The line that starts the function around line use (or line 0)."""
    for i in range(use, -1, -1):
        if i in code_lines and _FUNC_START.match(lines[i]) and not lines[i].rstrip().endswith(";"):
            return i
    return 0


def drop_superseded_declarations(root: Path, rel: str, text: str, stderr: str) -> list[str]:
    """A function this unit defines, declared otherwise by an earlier line of a header.

    "conflicting types for 'f'" at f's definition, with a note that the
    previous declaration is in another file (a header that declares every
    callee as `void *`, say). The definition is the function's real
    signature, so the header's one-line declaration is blanked in the
    prepared copy of the header (no line moves). Returns what was done."""
    done = []
    diags = list(_DIAG.finditer(stderr))
    for k, d in enumerate(diags[:-1]):
        m = re.match(r"conflicting types for '(\w+)'", d["msg"])
        note = diags[k + 1]
        if d["kind"] != "error" or not m or note["kind"] != "note" or not note["msg"].startswith("previous declaration is here"):
            continue
        name = m.group(1)
        if not d["file"].replace("\\", "/").endswith(rel):
            continue
        defline = text.split("\n")[int(d["line"]) - 1]
        if ";" in defline.split("{")[0] or "(" not in defline:
            continue  # a declaration, not a definition: fix_from_diagnostics aliases it
        other = Path(note["file"])
        other = other if other.is_absolute() else root / other
        if not other.is_file() or other.resolve() == (root / rel).resolve():
            continue
        with _header_lock(root):
            fix = _supersede(other, int(note["line"]) - 1, name, rel, defline)
            if fix:
                done.append(fix)
                done += _supersede_others(root, other, name, rel, defline)
    return done


def _supersede_others(root: Path, first: Path, name: str, rel: str, defline: str) -> list[str]:
    """The same change to every other header that declares the function: a file that includes two of
    them reads the same declaration twice (part_alloc, in structs/particle.h and game/particles.h)."""
    declared = re.compile(rf"^(?:extern\s+)?[A-Za-z_][\w\s*]*\b{name}\s*\([^;{{]*\)\s*;\s*$")
    done = []
    for other in sorted((root / "include").rglob("*.h")):
        if other.resolve() == first.resolve():
            continue
        text = other.read_text(encoding="utf-8", errors="surrogateescape")
        if name not in text:
            continue
        for at, line in enumerate(text.split("\n")):
            if declared.match(line) and (fix := _supersede(other, at, name, rel, defline)):
                done.append(fix)
    return done


def changes_header(fix: str) -> bool:
    """Whether a change parse_unit made is one of drop_superseded_declarations', which other units see."""
    return ": declaration of " in fix


@contextlib.contextmanager
def _header_lock(root: Path):
    """One unit at a time rewrites the prepared headers: units are read in parallel, and two
    that each read a header, changed a line of it and wrote it back left only one of the two
    changes."""
    lock = root / ".openrac-header.lock"
    for _ in range(6000):
        try:
            os.mkdir(lock)
            break
        except (FileExistsError, PermissionError):
            # Windows answers "access denied" while another unit's rmdir of it is still pending.
            time.sleep(0.01)
    else:
        raise RuntimeError(f"hostgen: {lock} was held for a minute; remove it if no hostgen is running")
    try:
        yield
    finally:
        os.rmdir(lock)


def _supersede(other: Path, at: int, name: str, rel: str, defline: str) -> str | None:
    """drop_superseded_declarations' change to one header line, under the header lock."""
    lines = other.read_text(encoding="utf-8", errors="surrogateescape").split("\n")
    if at >= len(lines) or name not in lines[at] or "{" in lines[at] or not lines[at].rstrip().endswith(";"):
        return None
    # The header's line becomes the definition's own prototype, so the other files that take the
    # function from that header still have it (a matched debug menu that calls sound_update
    # by the header's declaration, while a candidate defines it as returning int). A
    # definition whose signature does not fit on its first line, or a static one, is dropped.
    sig = defline.split("{")[0].strip()
    whole = sig.endswith(")") and sig.count("(") == sig.count(")") and not sig.startswith("static")
    # A struct first named in a parameter list is that list's own, another type than the unit's.
    tags = "".join(f"{tag}; " for tag in dict.fromkeys(re.findall(r"\b(?:struct|union)\s+\w+", sig)))
    lines[at] = f"{tags}{sig};" if whole else ""
    _write(other, "\n".join(lines))
    return (f"{other.name}:{at + 1}: declaration of {name} "
            + (f"replaced by {rel}'s definition" if whole else f"dropped, {rel} defines it differently"))


def _bracketed(s: str, at: int) -> int | None:
    """The index of the "]" that closes the "[" at s[at], or None."""
    depth = 0
    for i in range(at, len(s)):
        depth += s[i] == "["
        depth -= s[i] == "]"
        if depth == 0:
            return i
    return None


def _asm_literal(raw: str, at: int) -> str | None:
    """The instructions of the asm statement that starts at `at` in raw: its first operand, one or
    more string literals, joined and unescaped (\\n and \\t as such), or None when that is not
    plain string literals (a macro)."""
    m = re.compile(r"\b(?:__asm__|__asm|asm)\b(?:\s*(?:__volatile__|volatile|goto))*\s*\(").match(raw, at)
    if m is None:
        return None
    j, parts = m.end(), []
    while True:
        s = re.compile(r'\s*"((?:[^"\\]|\\.)*)"').match(raw, j)
        if s is None:
            break
        parts.append(s.group(1))
        j = s.end()
    if not parts or not re.compile(r"\s*[:)]").match(raw, j):
        return None
    return "".join(parts).replace("\\n", "\n").replace("\\t", "\t").replace('\\"', '"')


def _asm_constraints(raw: str, at: int) -> dict | None:
    """The operand constraints of the asm statement that starts at `at` in raw: {"out": [...], "in": [...]},
    each operand's constraint string in order (Clang's JSON has the operands' expressions, outputs first,
    but not their constraints), or None when the operands are not plain `[name] "constraint" (expr)`."""
    m = re.compile(r"\b(?:__asm__|__asm|asm)\b(?:\s*(?:__volatile__|volatile|goto))*\s*\(").match(raw, at)
    if m is None:
        return None
    j = m.end()
    while True:
        s = re.compile(r'\s*"(?:[^"\\]|\\.)*"').match(raw, j)
        if s is None:
            break
        j = s.end()
    lists: list[list[str]] = []
    for _ in range(2):
        colon = re.compile(r"\s*:").match(raw, j)
        if colon is None:
            break
        if raw.startswith("::", colon.end() - 1):
            # `: :` written together (`__asm__("..." :: "r"(p))`): no outputs, then the inputs.
            if lists:
                break
            lists.append([])
            j = colon.end()
            continue
        j, ops = colon.end(), []
        while True:
            op = re.compile(r'\s*(?:\[\s*\w+\s*\]\s*)?"((?:[^"\\]|\\.)*)"\s*\(').match(raw, j)
            if op is None:
                break
            depth, k = 1, op.end()
            while k < len(raw) and depth:
                depth += {"(": 1, ")": -1}.get(raw[k], 0)
                k += 1
            if depth:
                return None
            ops.append(op.group(1))
            comma = re.compile(r"\s*,").match(raw, k)
            j = comma.end() if comma else k
            if comma is None:
                break
        lists.append(ops)
    if not re.compile(r"\s*[:)]").match(raw, j):
        return None
    while len(lists) < 2:
        lists.append([])
    return {"out": lists[0], "in": lists[1]}


def _macro_filled(raw: str, at: int, use: str, use_at: int) -> str | None:
    """The asm statement at `at` in raw, inside a macro's definition, with the arguments of the macro's use at
    `use_at` in `use` in the place of its parameters where they spell instructions: `"vaddx." axis " %0, %0, %1x"`,
    `"$vf" #row "x"` (rac4-decomp's WRAP and vu0_quat_row_by). None: the use is not that macro's own (a macro
    in a macro), or an argument that is wanted spells no text."""
    joined = re.sub(r"\\(?=\r?\n)", " ", raw)
    start = raw.rfind("#define", 0, at)
    m = re.compile(r"#define\s+(\w+)\(([^)]*)\)").match(raw, start) if start >= 0 else None
    if m is None or "\n" in re.sub(r"\\\r?\n", "", raw[start:at]):
        return None
    call = re.compile(rf"{m[1]}\s*\(").match(use, use_at)
    if call is None:
        return None
    args, depth, part, k = [], 1, "", call.end()
    while k < len(use) and depth:
        s = re.compile(r'"(?:[^"\\]|\\.)*"').match(use, k)
        if s is not None:
            part, k = part + s[0], s.end()
            continue
        depth += {"(": 1, ")": -1}.get(use[k], 0)
        if use[k] == "," and depth == 1:
            args.append(part.strip())
            part = ""
        elif depth:
            part += use[k]
        k += 1
    args.append(part.strip())
    given = dict(zip((name.strip() for name in m[2].split(",")), args))
    text = re.compile(r'(?P<head>\b(?:__asm__|__asm|asm)\b(?:\s*(?:__volatile__|volatile|goto))*\s*\()'
                      r'(?P<words>(?:\s*"(?:[^"\\]|\\.)*"|\s*#\s*\w+|\s*[A-Za-z_]\w*)+)(?=\s*[:)])').match(joined, at)
    if text is None:
        return None
    words = []
    for w in re.findall(r'"(?:[^"\\]|\\.)*"|#\s*\w+|\w+', text["words"]):
        if w[0] != '"':
            arg = given.get(w.lstrip("# "))
            if arg is None or not (w[0] == "#" or re.fullmatch(r'\s*"(?:[^"\\]|\\.)*"\s*', arg)):
                return None
            w = f'"{arg}"' if w[0] == "#" else arg
        words.append(w)
    return text["head"] + " ".join(words) + joined[text.end():]


def asm_strings(text: str, ast: dict, rel: str, root: Path | None = None, continued: bool = False) -> None:
    """Gives each asm statement of the unit its instructions ("asmString"), which Clang's JSON
    leaves out: lower.py tells an ordering barrier (sync) from code it cannot run (rac1-decomp's
    VU0 asm statements, FastVecCross's projection in src/game/drawquad.c), which would otherwise
    become a barrier as well; and its operands' constraints ("asmConstraints"), for an empty one
    that only hands a value to an output (kputchar's `__asm__("" : "=r"(p) : "0"(0x1000F180))` in
    src/core/00119D88.c, which hides the address from the optimizer). A statement spelled in a
    header or through a macro is read where it is spelled (the NTSC decomp's MOBY_CALL_UPDATE,
    include/moby_update.h), given ROOT, the directory Clang ran in, with the arguments of its use that spell
    instructions (_macro_filled); one whose instructions are still not plain string literals keeps none, and
    lower.py reports it. CONTINUED: a
    macro's literals and operands also go on over its backslashed line ends (hostgen.json "vu0_state")."""
    files = {rel: text.encode("utf-8", errors="surrogateescape").decode("latin-1")}  # offsets count bytes

    def source(name: str) -> str | None:
        key = rel if name.endswith(rel) else name
        if key not in files:
            path = Path(name) if root is None or Path(name).is_absolute() else root / name
            try:
                files[key] = path.read_bytes().decode("latin-1")
            except OSError:
                files[key] = None
        return files[key]

    joined: dict[str, str] = {}

    def walk(node: dict):
        if node.get("kind") == "GCCAsmStmt" and "asmString" not in node and node.get("_file"):
            begin = (node.get("range") or {}).get("begin") or {}
            if "spellingLoc" in begin:
                name, at = node.get("_spelling_file", ""), begin["spellingLoc"].get("offset")
            else:
                name, at = node["_file"], begin.get("offset")
            raw = source(name) if at is not None and (root is not None or name.endswith(rel)) else None
            if raw is not None and continued:
                if name not in joined:  # spaces of the same length: offsets stay
                    joined[name] = re.sub(r"\\(?=\r?\n)", " ", raw)
                raw = joined[name]
            found = _asm_literal(raw, at) if raw is not None else None
            if found is None and raw is not None and "spellingLoc" in begin and "expansionLoc" in begin:
                use = source(node["_file"])
                filled = _macro_filled(source(name), at, use, begin["expansionLoc"].get("offset", 0)) if use else None
                if filled is not None and (found := _asm_literal(filled, 0)) is not None:
                    raw, at = filled, 0
            if found is not None:
                node["asmString"] = found
                cons = _asm_constraints(raw, at)
                if cons is not None:
                    node["asmConstraints"] = cons
        for c in node.get("inner", []):
            walk(c)

    walk(ast)


def name_vla_lengths(text: str, ast: dict, rel: str) -> tuple[str, list[str]]:
    """A variable-length array whose length is an expression (`char s[*(int *)(d + 4) * 64]`)
    gets that length in a local of its own, computed just before it on the same line:
    `unsigned int s__vlan = (...); char s[s__vlan];`. The length is still computed once, where the
    array is declared; the lowering takes a length that is a local by name. No line moves."""
    raw = text.encode("utf-8", errors="surrogateescape")
    edits = []

    def walk(node: dict):
        loc, rng = node.get("loc") or {}, node.get("range") or {}
        if (node.get("kind") == "VarDecl" and node.get("_file", "").endswith(rel)
                and "offset" in loc and "spellingLoc" not in loc and "offset" in rng.get("begin", {})):
            qual = node.get("type", {}).get("qualType", "")
            name = node.get("name", "")
            b = qual.find("[")
            e = _bracketed(qual, b) if b != -1 else None
            first = qual[b + 1:e].strip() if e is not None else ""
            if first and not re.fullmatch(r"\d+|[A-Za-z_]\w*", first):
                at = loc["offset"] + len(name)
                if raw[loc["offset"]:at].decode("utf-8", "surrogateescape") == name:
                    while at < len(raw) and raw[at:at + 1] in b" \t":
                        at += 1
                    close = _bracketed(raw.decode("latin-1"), at) if raw[at:at + 1] == b"[" else None
                    if close is not None:
                        expr = raw[at + 1:close].decode("utf-8", "surrogateescape")
                        if "\n" not in expr and "//" not in expr and "/*" not in expr:
                            edits.append((rng["begin"]["offset"], at + 1, close, name, expr.strip()))
        for c in node.get("inner", []):
            walk(c)

    walk(ast)
    if not edits:
        return text, []
    # Several arrays of one declaration (`float u[a + 1], v[b + 1];`) share its start: each change
    # is made from the end of the file back, the lengths before the locals in front of them.
    done, ops = [], []
    for k, (begin, start, close, name, expr) in enumerate(sorted(edits)):
        local = f"{name}__vlan"
        ops.append((start, 1, close, local.encode()))
        ops.append((begin, 0, begin, f"unsigned int {local} = ({expr}); ".encode(), k))
        done.append(f"variable-length array {name}: its length {expr} in {local}")
    for op in sorted(ops, key=lambda o: (o[0], o[1], o[4] if len(o) > 4 else 0), reverse=True):
        at, _, end, new = op[:4]
        raw = raw[:at] + new + raw[end:]
    return raw.decode("utf-8", errors="surrogateescape"), done


def finish(root: Path, rel: str, ast: dict, fixes: list[str] | None = None, continued: bool = False) -> Unit | None:
    """The unit of a tree just read from JSON. None when its file was changed (a variable-length
    array's length, name_vla_lengths, added to FIXES) and has to be read again. CONTINUED: asm_strings."""
    path = root / rel
    fixes = [] if fixes is None else fixes
    annotate(ast)
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    asm_strings(text, ast, rel, root, continued=continued)
    named, more = name_vla_lengths(text, ast, rel)
    if more:
        _write(path, named)
        fixes += more
        return None
    return Unit(path, ast, fixes)


def parse_unit(clang: str, root: Path, rel: str, flags: list[str], attempts: int = 24) -> tuple[Unit | None, str]:
    """The AST of root/rel. Returns (None, errors) if Clang still refuses it."""
    fixes: list[str] = []
    for _ in range(attempts):
        # One Clang run gives both the AST and the errors: a separate syntax check first was
        # nearly half of hostgen's Clang time.
        check = run(clang, Path(rel), root, flags, json_out=True)
        if check.returncode == 0:
            unit = finish(root, rel, json.loads(check.stdout), fixes, SHARED_VU0 in flags)
            if unit is None:
                continue
            return unit, ""
        if not _correct(root, rel, check.stderr, fixes):
            return None, check.stderr
    return None, "too many rounds of fixes"


def settle_unit(clang: str, root: Path, rel: str, flags: list[str], attempts: int = 24) -> list[str]:
    """Corrects root/rel until Clang takes it, or no correction helps: the changes. No tree is made."""
    fixes: list[str] = []
    for _ in range(attempts):
        check = run(clang, Path(rel), root, flags, json_out=False)
        if check.returncode == 0 or not _correct(root, rel, check.stderr, fixes):
            break
    return fixes


def _correct(root: Path, rel: str, stderr: str, fixes: list[str]) -> bool:
    """Changes the prepared C for the errors Clang gave (added to FIXES). False when nothing helps."""
    path = root / rel
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    fixed, more = fix_from_diagnostics(text, stderr, rel)
    header_fixes = drop_superseded_declarations(root, rel, text, stderr)
    if header_fixes:
        fixes += header_fixes
        return True
    if not more or fixed == text:
        return False
    _write(path, fixed)
    fixes += more
    return True


def _write(path: Path, text: str) -> None:
    """Writes the prepared copy again. On Windows a file another program has open cannot be
    written, and an editor's indexer or a virus scanner opens a file just written for a moment:
    the write is tried again for a few seconds before it is given up.

    The new text goes to a file of its own first and then takes the old one's place: a shared
    header is rewritten while other units are being read (drop_superseded_declarations), and a
    Clang that opened it half written read a header with no declarations in it."""
    tmp = path.with_name(f"{path.name}.{os.getpid()}.tmp")
    for attempt in range(60):
        try:
            # LF on every system (Windows would write CRLF): Clang's byte offsets, which
            # name_vla_lengths and others use, must match the text read back here.
            tmp.write_text(text, encoding="utf-8", errors="surrogateescape", newline="\n")
            os.replace(tmp, path)
            return
        except PermissionError:
            if attempt == 59:
                raise
            time.sleep(0.05)


def annotate(ast: dict) -> None:
    """Gives every node its file and line ("_file", "_line").

    Clang's JSON names a location's file and line only when they differ
    from the previous location it printed, so they are followed here in the
    order Clang wrote them.
    """
    state = {"file": "", "line": 0}

    def visit_loc(loc: dict | None):
        if not loc:
            return None
        if "spellingLoc" in loc:
            visit_loc(loc["spellingLoc"])
            return visit_loc(loc["expansionLoc"])
        if "file" in loc:
            # As the units are named (POSIX paths), also where Clang writes "\".
            state["file"] = loc["file"].replace("\\", "/")
        if "line" in loc:
            state["line"] = loc["line"]
        return state["file"], state["line"], loc.get("col", 0)

    def walk(node: dict):
        # Newer Clang (Fedora's, 22 and later) spells sizeof and pointer-difference
        # types with internal aliases that have no declaration in the AST, also
        # inside larger types (a function's, a pointer's). They are the target's,
        # mipsel's: written as such, rather than leaking into the generated host C.
        typ = node.get("type", {})
        if "desugaredQualType" in typ and (typ.get("qualType") in ("__size_t", "__ptrdiff_t")
                                           or "typeof" in typ.get("qualType", "")):
            typ["qualType"] = typ["desugaredQualType"]
        for key in ("qualType", "desugaredQualType"):
            text = typ.get(key)
            if text and "__" in text:
                typ[key] = _CLANG_ALIASES.sub(lambda m: _TARGET_TYPES[m.group(0)], text)
        # A function declared by a typedef of its type (`UiObjectFlagCallback func_00508C90;`) has
        # that name as its type, at its definition too: the type itself, as the readers expect it.
        ref = node.get("referencedDecl") or {}
        if "FunctionDecl" in (node.get("kind"), ref.get("kind")):
            for t in (typ, ref.get("type") or {}):
                if "desugaredQualType" in t and "(" not in t.get("qualType", "(") and "(" in t["desugaredQualType"]:
                    t["qualType"] = t["desugaredQualType"]
        # Newer Clang puts ownership on the RecordType/EnumType itself instead
        # of an enclosing ElaboratedType. Keep the representation the readers
        # use for typedefs of anonymous records and enums.
        if node.get("isTagOwned") and "decl" in node:
            node.setdefault("ownedTagDecl", node["decl"])
        where = visit_loc(node.get("loc"))
        rng = node.get("range")
        begin = None
        if rng:
            start = rng.get("begin") or {}
            if "spellingLoc" in start:
                # Spelled in a macro: where its text is (the macro's header), for asm_strings.
                visit_loc(start["spellingLoc"])
                node["_spelling_file"] = state["file"]
                begin = visit_loc(start["expansionLoc"])
            else:
                begin = visit_loc(start)
            visit_loc(rng.get("end"))
        spot = where or begin
        if spot:
            node["_file"], node["_line"], node["_col"] = spot
        for child in node.get("inner", ()):
            walk(child)

    walk(ast)
