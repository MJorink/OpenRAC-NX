# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""VU0 macro-mode inline assembly in matched C, written as C on locals.

hostgen.json "vu0_state": "program" (Deadlocked) changes two things below. The named registers are the
program's one state (OPENRAC_VU0, which the translated assembly uses too) and not a function's own,
because rac4-decomp's helpers are one instruction each and hand ACC, Q and $vf15 on to the next
helper, naming them to GCC by stand-in variables that no instruction names. And a statement may
also hold the general registers' instructions beside or without VU0's (GPR_OPS: `pextlw`, `li`,
`mfc1`), numbered labels with the branches to them, and a `vcallms` whose program the port has as
a function (hostgen.json asm "vu0_programs").

The decompilations' matched C keeps the vector unit's instructions as GCC inline assembly:
one instruction a statement on C variables of GCC's `j` register class (`__asm__("vadd.xyz %0,
%1, %2" : "=j"(x) : "j"(x), "j"(y))`), or a block on named registers that loads and stores
through its operands (`lqc2 $vf1, 0(%1)` ... `sqc2 $vf1, 0(%0)`). Neither runs on the host. Here
each such statement becomes C (lower.py, Unit.asm_stmt):

- a `%N` operand where an instruction names a vector register is that operand's sixteen bytes in
  a local of four floats, read before the first instruction and written back after the last, as
  GCC's register for it was; `j` constraints reach Clang as `m` (prep.py), so the operand is the
  C variable itself;
- a named register (`$vf1`, ACC, Q, the integer registers `vi`) is a field of the function's own
  `openrac_vu0_state`, a local of the function hostgen writes: what one statement leaves there the
  next one in the function reads, and nothing outside it sees it. No global vector unit is
  involved, so a statement that reads a named register no statement of its function wrote first
  (a value a hand-written routine left for its caller) is not written as C: the function stays
  the assembly's translation;
- the integer registers a block uses (`$at` for an `mfc1` ... `qmtc2` pair) are locals of the
  block; `$4` ... `$11` read before the block writes them are the function's arguments in those
  registers, when the statement is the first of the function;
- the arithmetic is asmc.py's translation of the same instructions (Translator.vu0), so a
  statement's C and the assembly's C of the same instructions compute alike (rounding toward
  zero, vf0, the broadcast fields, asm.vu_flush).

`lower_statement` returns the C, or raises Vu0Unsupported with the reason. NotVu0 means the
statement has no vector-unit instruction (a barrier, `di`, an FPU move): lower.py keeps its
own handling of it.

Not run on its own: prep.py and lower.py import it.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field

_GPR_NAMES = {
    "zero": 0, "at": 1, "v0": 2, "v1": 3, "a0": 4, "a1": 5, "a2": 6, "a3": 7,
    **{f"t{i}": 8 + i for i in range(8)}, **{f"s{i}": 16 + i for i in range(8)},
    "t8": 24, "t9": 25, "k0": 26, "k1": 27, "gp": 28, "sp": 29, "fp": 30, "s8": 30, "ra": 31,
}
_LANES = "xyzw"

# Arithmetic with a vector or broadcast second source: the result to fd, or to ACC (an "a").
_ARITH = ("add", "sub", "mul", "max", "mini", "madd", "msub")
_ARITH_ACC = ("add", "sub", "mul", "madd", "msub")
_MOVES = ("vmove", "vmr32", "vabs", "vitof0", "vitof4", "vitof12", "vitof15",
          "vftoi0", "vftoi4", "vftoi12", "vftoi15")
# The general registers' instructions a "program" state's statement may hold: how many registers
# each names, and whether an immediate follows them.
GPR_OPS = {
    "move": (2, False), "li": (1, True), "li.s": (1, True), "lui": (1, True), "ori": (2, True), "andi": (2, True),
    "addi": (2, True), "addiu": (2, True), "daddiu": (2, True), "sll": (2, True), "srl": (2, True), "sra": (2, True),
    "and": (3, False), "or": (3, False), "xor": (3, False), "nor": (3, False), "addu": (3, False), "daddu": (3, False),
    "subu": (3, False), "pextlw": (3, False), "pextuw": (3, False), "pextlh": (3, False), "pextlb": (3, False),
    "pcpyld": (3, False), "pcpyud": (3, False), "por": (3, False), "pand": (3, False), "pnor": (3, False),
    "prot3w": (2, False), "pexew": (2, False), "plzcw": (2, False), "psraw": (2, True), "psrlw": (2, True),
    "psllw": (2, True), "sub": (3, False),
    # The shift amount register, from a byte offset (its destination is no numbered register), and the funnel shift
    # by it. Only as a pair in one statement (parse).
    "mtsab": (1, True), "qfsrv": (3, False),
}
# The random number register's: R, or the lane or the fields they name (vu0.h spells R out).
_RANDOM = ("vrinit", "vrxor", "vrnext", "vrget")
# The FPU's: its registers alone, destination first (mula.s and adda.s write its accumulator).
FPU_OPS = {"abs.s": 2, "sqrt.s": 2, "neg.s": 2, "mov.s": 2, "cvt.w.s": 2, "cvt.s.w": 2, "add.s": 3, "sub.s": 3,
           "mul.s": 3, "div.s": 3, "max.s": 3, "min.s": 3, "mula.s": 2, "adda.s": 2, "madd.s": 3, "msub.s": 3}
_WORDS = ("lw", "sw", "lwc1", "swc1")
_BRANCHES = {"beql": 2, "bnel": 2, "blezl": 1, "bgezl": 1, "bltzl": 1, "bgtzl": 1, "b": 0, "beq": 2, "bne": 2, "beqz": 1, "bnez": 1, "bgez": 1, "bltz": 1, "blez": 1, "bgtz": 1}
_NOTHING = ("nop", "sync", "sync.l", "sync.p", "vnop", "vwaitq", "ssnop")
# Instructions of the vector unit (or moving to and from it): a statement with one is a VU0 block.
_VU_OPS = re.compile(r"^(lqc2|sqc2|qmtc2|qmfc2|cfc2|ctc2|v[a-z0-9]+)$")


class NotVu0(Exception):
    """The statement has no vector-unit instruction."""


class Vu0Unsupported(Exception):
    """A VU0 statement this module does not write as C (the reason)."""


@dataclass
class Operand:
    """One operand of the statement, as lower.py has it, in GCC's numbering (outputs first)."""

    k: int
    constraint: str            # the constraint as the prepared copy spells it ("=m", "+m", "r", "0", "f")
    output: bool
    ctype: str = "int"         # lower.py's class of its type: int, ptr, float, rec, arr ...
    host_type: str = "int"     # its type as host C
    lv_text: str | None = None  # an lvalue: its host C
    lv_addr: str | None = None  # an lvalue in game memory: its address as host C
    value: str | None = None    # an input: its value as host C


@dataclass
class FunctionState:
    """What the statements already written in one function left in its named registers."""

    vf: dict[int, int] = field(default_factory=lambda: {0: 15})  # initialized component masks
    acc: int = 0               # initialized accumulator components
    q: bool = False
    vi: set = field(default_factory=lambda: {0})
    used: bool = False         # the function needs its openrac_vu0_state

    @classmethod
    def whole(cls) -> "FunctionState":
        """The program's one state: every register holds what the code before left there."""
        return cls({n: 15 for n in range(32)}, 15, True, set(range(16)))


@dataclass
class _Ins:
    op: str                    # asmc's name (asm.py's decoder): vaddbc, vmulabc, vadd, lqc2 ...
    text: str
    dest: int = 15
    fd: int = 0
    fs: int = 0
    ft: int = 0
    bc: int = 0
    ftf: int = 0
    rt: int = 0
    rd: int = 0
    sa: int = 0
    mem: tuple | None = None   # ("op", k, 0), ("base", register, offset), ("symbol", name, offset)
    float_register: int | None = None  # a named FPR input, proved by the leading function argument
    regs: tuple = ()           # a general register instruction's (GPR_OPS), a branch's: destination first
    fregs: tuple = ()          # an FPU instruction's registers (FPU_OPS)
    imm: str | None = None     # its immediate: a number, or %N
    label: str = ""            # a label's name, or a branch's target ("1f", ".Lnear")


def is_plain(text: str) -> bool:
    """Whether a "program" state's statement without VU0 instructions is one this module writes: every
    instruction a general register's (GPR_OPS), a move between those and the FPU's, or a branch."""
    ops = [op for op, _ in _lines(text) if not op.startswith(".set")]
    return any(op not in _NOTHING for op in ops) and all(
        op in GPR_OPS or op in FPU_OPS or op in _WORDS or op in _BRANCHES or op in _NOTHING or op in ("mfc1", "mtc1", "dsll32", "dsrl32", "dsra32",
                                                                    "dsll", "dsrl", "dsra", "lq", "sq") for op in ops)


def is_vu0(text: str) -> bool:
    """Whether an asm statement's instructions include one of the vector unit's."""
    return any(_VU_OPS.match(op.partition(".")[0]) for op, _ in _lines(text))


def operand_in_register(text: str) -> bool:
    """Whether an operand (%N) of the statement is a vector register: GCC's "j" class, which
    Clang does not know (the statement reaches it with "m", prep.py)."""
    for op, rest in _lines(text):
        args = [a.strip() for a in rest.split(",")] if rest else []
        base = op.partition(".")[0]
        if base in ("lqc2", "sqc2"):
            regs = args[:1]
        elif base in ("qmtc2", "qmfc2"):
            regs = args[1:2]
        elif base.startswith("v"):
            regs = args
        else:
            continue
        if any(re.fullmatch(r"%\d+[xyzw]?", a) for a in regs):
            return True
    return False


def _lines(text: str, labels: bool = False) -> list[tuple[str, str]]:
    """The statement's (instruction, operands), and with LABELS its labels as (":", name)."""
    out = []
    for raw in re.split(r"[\n;]", text):
        raw = raw.split("#", 1)[0].strip()
        m = re.match(r"(\d+|\.L\w+):\s*", raw)
        if m:
            if labels:
                out.append((":", m.group(1)))
            raw = raw[m.end():]
        if not raw or raw.endswith(":"):
            continue
        parts = raw.split(None, 1)
        out.append((parts[0].lower(), parts[1].strip() if len(parts) > 1 else ""))
    return out


def _vf(tok: str, n_ops: int) -> tuple[int, int | None]:
    """A vector register operand: its number (32 + N for operand %N) and a broadcast field."""
    m = re.fullmatch(r"\$?vf(\d+)([xyzw])?", tok)
    if m:
        return int(m.group(1)), (_LANES.index(m.group(2)) if m.group(2) else None)
    m = re.fullmatch(r"%(\d+)([xyzw])?", tok)
    if m and int(m.group(1)) < n_ops:
        return 32 + int(m.group(1)), (_LANES.index(m.group(2)) if m.group(2) else None)
    raise Vu0Unsupported(f"vector register operand {tok!r}")


def _gpr(tok: str, n_ops: int) -> int:
    """An integer register operand: its number (32 + N for operand %N)."""
    m = re.fullmatch(r"\$(\d+)", tok)
    if m and int(m.group(1)) < 32:
        return int(m.group(1))
    m = re.fullmatch(r"\$([a-z0-9]+)", tok)
    if m and m.group(1) in _GPR_NAMES:
        return _GPR_NAMES[m.group(1)]
    m = re.fullmatch(r"%z?(\d+)", tok)
    if m and int(m.group(1)) < n_ops:
        return 32 + int(m.group(1))
    raise Vu0Unsupported(f"integer register operand {tok!r}")


def _fpr(tok: str, n_ops: int) -> int:
    """An FPU register operand: its number (32 + N for operand %N)."""
    m = re.fullmatch(r"\$f(\d+)|%(\d+)", tok)
    if m and m.group(1) and int(m.group(1)) < 32:
        return int(m.group(1))
    if m and m.group(2) and int(m.group(2)) < n_ops:
        return 32 + int(m.group(2))
    raise Vu0Unsupported(f"float register operand {tok!r}")


def _mem(tok: str, n_ops: int) -> tuple:
    m = re.fullmatch(r"(\d+)\+%(\d+)", tok)
    if m and int(m.group(2)) < n_ops:
        return ("op", int(m.group(2)), int(m.group(1)))
    m = re.fullmatch(r"%(\d+)", tok)
    if m and int(m.group(1)) < n_ops:
        return ("op", int(m.group(1)), 0)
    m = re.fullmatch(r"(-?(?:0[xX][0-9A-Fa-f]+|\d+))?\(\s*([^)]+?)\s*\)", tok)
    if m:
        off = int(m.group(1), 0) if m.group(1) else 0
        base = m.group(2)
        b = re.fullmatch(r"%(\d+)", base)
        if b and int(b.group(1)) < n_ops:
            return ("base", 32 + int(b.group(1)), off)
        return ("base", _gpr(base, n_ops), off)
    m = re.fullmatch(r"([A-Za-z_]\w*)(?:\s*([+-])\s*(0[xX][0-9A-Fa-f]+|\d+))?", tok)
    if m:
        offset = int(m[3], 0) if m[3] else 0
        return ("symbol", m[1], -offset if m[2] == "-" else offset)
    raise Vu0Unsupported(f"memory operand {tok!r}")


def _dest(suffix: str) -> int:
    if not suffix:
        return 15
    if not re.fullmatch(r"x?y?z?w?", suffix):
        raise Vu0Unsupported(f"field mask .{suffix}")
    return sum(8 >> _LANES.index(c) for c in suffix)


def parse(text: str, n_ops: int, shared: bool = False) -> list[_Ins]:
    """The statement's instructions, with operands as register numbers (operand %N of a vector or
    integer register as 32 + N). SHARED: the general registers' instructions, labels, branches
    (each before the instruction in its delay slot, a nop included) and vcallms too."""
    out = []
    reorder = True
    for op, rest in _lines(text, labels=shared):
        args = [a.strip() for a in rest.split(",")] if rest else []
        if op == ":":
            out.append(_Ins("label", op, label=rest))
            continue
        if op == ".set":
            reorder = {"noreorder": False, "reorder": True}.get(rest.strip(), reorder)
            continue  # .set noat, .set noreorder ...
        if op.startswith("."):
            raise Vu0Unsupported(f"{op} {rest}")  # .word: an instruction as its encoding
        if op in _NOTHING:
            if out and out[-1].op == "branch":
                out.append(_Ins("nop", op))  # its delay slot
            continue
        if shared and op in _BRANCHES:
            if len(args) != _BRANCHES[op] + 1:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins("branch", op, regs=tuple(_gpr(a, n_ops) for a in args[:-1]), label=args[-1]))
            if reorder:
                out.append(_Ins("nop", op))  # the assembler fills the slot itself
            continue
        if shared and op in GPR_OPS:
            count, immediate = GPR_OPS[op]
            if len(args) != count + immediate:
                raise Vu0Unsupported(f"{op} {rest}")
            regs = tuple(_gpr(a, n_ops) for a in args[:count])
            if op == "qfsrv" and not any(i.text == "mtsab" for i in out):
                raise Vu0Unsupported("qfsrv by a shift amount set elsewhere")
            out.append(_Ins("gpr", op, regs=(0, *regs) if op == "mtsab" else regs, imm=args[-1] if immediate else None))
            continue
        if shared and op in FPU_OPS:
            if len(args) != FPU_OPS[op]:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins("fpu", op, fregs=tuple(_fpr(a, n_ops) for a in args)))
            continue
        if shared and op in _WORDS:
            if len(args) != 2:
                raise Vu0Unsupported(f"{op} {rest}")
            of_fpu = op.endswith("c1")
            out.append(_Ins(op, op, fregs=(_fpr(args[0], n_ops),) if of_fpu else (),
                            regs=() if of_fpu else (_gpr(args[0], n_ops),), mem=_mem(args[1], n_ops)))
            continue
        if shared and op == "vcallms":
            out.append(_Ins("vcallms", op, imm=args[0] if args else ""))
            continue
        base, _, suffix = op.partition(".")
        if base in ("qmtc2", "qmfc2", "cfc2", "ctc2"):
            # .ni / .i: whether to wait for a microprogram; none runs here.
            if len(args) != 2:
                raise Vu0Unsupported(f"{op} {rest}")
            if base in ("cfc2", "ctc2"):
                m = re.fullmatch(r"\$?vi(\d+)|\$(\d+)", args[1])
                if not m:
                    raise Vu0Unsupported(f"{op} {rest}")
                rd = int(m.group(1) or m.group(2))
                # Only integer registers and Q have tracked values in the function-local state.
                # The program's one state has the flags too: STATUS, MAC and the clip flag.
                if rd >= 16 and rd != 22 and not (shared and base == "cfc2" and rd in (16, 17, 18)):
                    raise Vu0Unsupported(f"{base} of untracked control register {rd}")
            else:
                rd = _vf(args[1], n_ops)[0]
            out.append(_Ins(base, op, rt=_gpr(args[0], n_ops), rd=rd))
            continue
        if base in ("lqc2", "sqc2"):
            if len(args) != 2:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins(base, op, ft=_vf(args[0], n_ops)[0], mem=_mem(args[1], n_ops)))
            continue
        if base in ("lq", "sq"):
            if len(args) != 2:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins(base, op, rt=_gpr(args[0], n_ops), mem=_mem(args[1], n_ops)))
            continue
        if base in ("mfc1", "mtc1"):
            named = re.fullmatch(r"\$f(\d+)", args[1]) if len(args) == 2 else None
            if base == "mfc1" and named is not None and int(named[1]) < 32:
                out.append(_Ins(base, op, rt=_gpr(args[0], n_ops), float_register=int(named[1])))
                continue
            m = re.fullmatch(r"%(\d+)", args[1]) if len(args) == 2 else None
            if m is None or int(m.group(1)) >= n_ops:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins(base, op, rt=_gpr(args[0], n_ops), fs=int(m.group(1))))
            continue
        if base in ("dsll32", "dsrl32", "dsra32", "dsll", "dsrl", "dsra"):
            if len(args) != 3:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins(base, op, rd=_gpr(args[0], n_ops), rt=_gpr(args[1], n_ops), sa=int(args[2], 0)))
            continue
        if not base.startswith("v"):
            raise Vu0Unsupported(f"{op}")
        dest = _dest(suffix)
        if base in ("vcallms", "vcallmsr"):
            raise Vu0Unsupported("a VU0 microprogram (vcallms)")
        if base in ("vdiv", "vrsqrt", "vsqrt"):
            regs = [a for a in args if a.upper() != "Q"]
            if base == "vsqrt" and len(regs) == 1:
                ft, ftf = _vf(regs[0], n_ops)
                out.append(_Ins(base, op, ft=ft, ftf=ftf or 0))
                continue
            if len(regs) != 2:
                raise Vu0Unsupported(f"{op} {rest}")
            (fs, fsf), (ft, ftf) = _vf(regs[0], n_ops), _vf(regs[1], n_ops)
            out.append(_Ins(base, op, fs=fs, bc=fsf or 0, ft=ft, ftf=ftf or 0))
            continue
        if base in _MOVES:
            if len(args) != 2:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins(base, op, dest=dest, ft=_vf(args[0], n_ops)[0], fs=_vf(args[1], n_ops)[0]))
            continue
        if shared and base in _RANDOM:
            regs = [a for a in args if a.upper() != "R"]
            if len(args) != 2 or len(regs) != 1:
                raise Vu0Unsupported(f"{op} {rest}")
            reg, lane = _vf(regs[0], n_ops)
            if base in ("vrinit", "vrxor"):
                out.append(_Ins(base, op, fs=reg, bc=lane or 0))
            else:
                out.append(_Ins(base, op, dest=dest, ft=reg))
            continue
        if base == "vclipw":
            if len(args) != 2:
                raise Vu0Unsupported(f"{op} {rest}")
            out.append(_Ins(base, op, dest=dest, fs=_vf(args[0], n_ops)[0], ft=_vf(args[1], n_ops)[0]))
            continue
        if base in ("vopmula", "vopmsub"):
            if len(args) != 3:
                raise Vu0Unsupported(f"{op} {rest}")
            fd = 0 if base == "vopmula" else _vf(args[0], n_ops)[0]
            out.append(_Ins(base, op, dest=dest, fd=fd, fs=_vf(args[1], n_ops)[0], ft=_vf(args[2], n_ops)[0]))
            continue
        m = re.fullmatch(r"v(add|sub|mul|maxi|max|minii|mini|madd|msub)(a?)(x|y|z|w|q|i)?", base)
        if m is None:
            raise Vu0Unsupported(f"{op}")
        kind, to_acc, src = m.groups()
        if kind == "maxi" and not to_acc and src is None:
            kind, src = "max", "i"
        elif kind == "minii":
            kind, src = "mini", "i"
        elif kind == "maxi":
            raise Vu0Unsupported(f"{op}")
        # I is a control-register input, not an implicit zero in a fresh local state.
        if src == "i":
            raise Vu0Unsupported("the untracked immediate scalar I")
        if to_acc and kind not in _ARITH_ACC:
            raise Vu0Unsupported(f"{op}")
        name = f"v{kind}{'a' if to_acc else ''}" + ("bc" if src in tuple(_LANES) else (src or ""))
        if len(args) != 3:
            raise Vu0Unsupported(f"{op} {rest}")
        if to_acc and args[0].upper() != "ACC":
            raise Vu0Unsupported(f"{op} {rest}")
        fd = 0 if to_acc else _vf(args[0], n_ops)[0]
        fs = _vf(args[1], n_ops)[0]
        ins = _Ins(name, op, dest=dest, fd=fd, fs=fs)
        if src in tuple(_LANES):
            ft, b = _vf(args[2], n_ops)
            if b is not None and b != _LANES.index(src):
                raise Vu0Unsupported(f"{op} {rest}")
            ins.ft, ins.bc = ft, _LANES.index(src)
        elif src in ("q", "i"):
            if args[2].upper() != src.upper():
                raise Vu0Unsupported(f"{op} {rest}")
        else:
            ins.ft = _vf(args[2], n_ops)[0]
        out.append(ins)
    return out


def _comps(dest: int) -> list[int]:
    return [c for c in range(4) if dest & (8 >> c)]


def _effects(i: _Ins) -> tuple[set, set, set]:
    """(vector registers read, vector registers written in full, those written in part), the
    accumulator as "acc", Q as "q", the integer registers as ("vi", n), the integer registers of
    the EE as ("r", n)."""
    op, full = i.op, i.dest == 15
    reads, wfull, wpart = set(), set(), set()

    def w(r):
        (wfull if full else wpart).add(r)

    if op in ("label", "nop", "vcallms", "fpu"):
        pass
    elif op in _WORDS:
        if op == "lw":
            wfull.add(("r", i.regs[0]))
        elif op == "sw":
            reads.add(("r", i.regs[0]))
        if i.mem[0] == "base":
            reads.add(("r", i.mem[1]))
    elif op == "branch":
        reads |= {("r", r) for r in i.regs}
    elif op == "gpr":
        reads |= {("r", r) for r in i.regs[1:]}
        wfull.add(("r", i.regs[0]))
    elif op in ("lqc2",):
        wfull.add(i.ft)
        if i.mem[0] == "base":
            reads.add(("r", i.mem[1]))
    elif op == "sqc2":
        reads.add(i.ft)
        if i.mem[0] == "base":
            reads.add(("r", i.mem[1]))
    elif op == "lq":
        wfull.add(("r", i.rt))
        if i.mem[0] == "base":
            reads.add(("r", i.mem[1]))
    elif op == "sq":
        reads.add(("r", i.rt))
        if i.mem[0] == "base":
            reads.add(("r", i.mem[1]))
    elif op == "qmtc2":
        reads.add(("r", i.rt))
        wfull.add(i.rd)
    elif op == "qmfc2":
        reads.add(i.rd)
        wfull.add(("r", i.rt))
    elif op == "cfc2":
        if i.rd < 16:
            reads.add(("vi", i.rd))
        elif i.rd == 22:
            reads.add("q")
        wfull.add(("r", i.rt))
    elif op == "ctc2":
        reads.add(("r", i.rt))
        if i.rd < 16:
            wfull.add(("vi", i.rd))
        elif i.rd == 22:
            wfull.add("q")
    elif op == "mfc1":
        wfull.add(("r", i.rt))
    elif op == "mtc1":
        reads.add(("r", i.rt))
    elif op.startswith("ds"):
        reads.add(("r", i.rt))
        wfull.add(("r", i.rd))
    elif op in ("vdiv", "vrsqrt"):
        reads |= {i.fs, i.ft}
        wfull.add("q")
    elif op == "vsqrt":
        reads.add(i.ft)
        wfull.add("q")
    elif op in _MOVES:
        reads.add(i.fs)
        w(i.ft)
    elif op == "vclipw":
        reads |= {i.fs, i.ft}
    elif op in ("vrinit", "vrxor"):
        reads.add(i.fs)
    elif op in ("vrnext", "vrget"):
        w(i.ft)
    elif op == "vopmula":
        reads |= {i.fs, i.ft}
        wpart.add("acc")
    elif op == "vopmsub":
        reads |= {i.fs, i.ft, "acc"}
        w(i.fd)
    else:
        m = re.fullmatch(r"v(add|sub|mul|max|mini|madd|msub)(a?)(bc|q|i)?", op)
        kind, to_acc, src = m.groups()
        reads.add(i.fs)
        if src == "q":
            reads.add("q")
        elif src != "i":
            reads.add(i.ft)
        if kind in ("madd", "msub"):
            reads.add("acc")
        if to_acc:
            (wfull if full else wpart).add("acc")
        else:
            w(i.fd)
    return reads, wfull, wpart


def _component_reads(i: _Ins) -> dict[int | str, int]:
    """The vector and accumulator components actually read, including broadcasts and rotations."""
    reads: dict[int | str, int] = {}

    def add(register: int | str, mask: int) -> None:
        if mask:
            reads[register] = reads.get(register, 0) | mask

    if i.op == "sqc2":
        add(i.ft, 15)
    elif i.op == "qmfc2":
        add(i.rd, 15)
    elif i.op in ("vdiv", "vrsqrt"):
        add(i.fs, 8 >> i.bc)
        add(i.ft, 8 >> i.ftf)
    elif i.op == "vsqrt":
        add(i.ft, 8 >> i.ftf)
    elif i.op in ("vrinit", "vrxor"):
        add(i.fs, 8 >> i.bc)
    elif i.op in ("vrnext", "vrget"):
        pass
    elif i.op in _MOVES:
        mask = i.dest
        if i.op == "vmr32":
            mask = sum(8 >> ((c + 1) % 4) for c in _comps(i.dest))
        add(i.fs, mask)
    elif i.op == "vclipw":
        add(i.fs, 14)
        add(i.ft, 1)
    elif i.op in ("vopmula", "vopmsub"):
        components = [c for c in _comps(i.dest) if c < 3]
        add(i.fs, sum(8 >> ((c + 1) % 3) for c in components))
        add(i.ft, sum(8 >> ((c + 2) % 3) for c in components))
        if i.op == "vopmsub":
            add("acc", i.dest & 14)
    else:
        arithmetic = re.fullmatch(r"v(add|sub|mul|max|mini|madd|msub)(a?)(bc|q|i)?", i.op)
        if arithmetic:
            kind, _, source = arithmetic.groups()
            add(i.fs, i.dest)
            if source == "bc" and i.dest:
                add(i.ft, 8 >> i.bc)
            elif source not in ("q", "i"):
                add(i.ft, i.dest)
            if kind in ("madd", "msub"):
                add("acc", i.dest)
    return reads


class _Emitter:
    """The pieces of asmc.py's Translator that its vu0() reads, on this statement's locals."""

    vu_flags = False

    def __init__(self, vu: str, vu_flush: bool, ps2: bool = False):
        from translator.mips import asmc  # lower.py is imported by asmc.py: import it here, once it is loaded

        self.vu = vu
        self.vu_flush = vu_flush
        self.ps2 = ps2
        self._vu0 = asmc.Translator.vu0
        self._f = asmc.Translator._f.__get__(self)
        self._fn = asmc.Translator._fn.__get__(self)

    def vf(self, n: int, c: int) -> str:
        if n == 0:
            return "openrac_ee_f(0x3F800000u)" if c == 3 else "0.0f"
        if n < 32:
            return f"{self.vu}->vf[{n}][{c}]"
        return f"openrac_v{n - 32}_[{c}]"

    @staticmethod
    def R(n: int) -> str:
        if n == 0:
            return "0"
        return f"openrac_r{n}_" if n < 32 else f"openrac_o{n - 32}_"

    @staticmethod
    def H(n: int) -> str:
        if n == 0:
            return "0"
        return f"openrac_h{n}_" if n < 32 else f"openrac_oh{n - 32}_"

    def W(self, n: int, value: str) -> list[str]:
        return [] if n == 0 else [f"{self.R(n)} = {value};"]

    def vu0(self, i: _Ins) -> list[str]:
        from translator.disc import asm

        ins = asm.Insn(i.op, 0, 0, rt=i.rt, rd=i.rd, fs=i.fs, ft=i.ft, fd=i.fd, dest=i.dest, bc=i.bc, ftf=i.ftf)
        return self._vu0(self, ins)


def lower_statement(text: str, operands: list[Operand], state: FunctionState, *, vu_flush: bool,
                    arg_register=None, vu: str = "openrac_vu_", float_arg_register=None,
                    symbol_address=None, ps2: bool = False, shared: bool = False, programs: dict | None = None,
                    serial: int = 0) -> str:
    """The C of one asm statement whose instructions are VU0's (is_vu0), on the operands lower.py
    read (each with its lvalue or value as host C). STATE is the function's: what earlier statements
    left in the named registers, updated here. ARG_REGISTER(n) gives the function's argument in
    integer register n as host C, or None where the statement cannot take it from there.
    FLOAT_ARG_REGISTER does the same for a leading FPR input; SYMBOL_ADDRESS resolves a data
    label through the caller's normal global-address rules. Neither invents an unknown value.
    PS2: the function computes as the EE's floats (hostgen.json "ps2_float"), and so does this.
    SHARED: VU is the program's state (hostgen.json "vu0_state"); PROGRAMS has the port's function for
    each microprogram's address, and SERIAL tells the statement's labels from another's."""
    n_ops = len(operands)
    if not is_vu0(text) and not (shared and is_plain(text)):
        raise NotVu0()
    insns = parse(text, n_ops, shared)
    ops = {o.k: o for o in operands}
    outputs = [o for o in operands if o.output]

    # An input tied to an output ("0") is that output's register.
    alias: dict[int, int] = {}
    for o in operands:
        if not o.output and re.fullmatch(r"\d+", o.constraint.strip()):
            t = int(o.constraint.strip())
            if t >= len(outputs):
                raise Vu0Unsupported(f"operand {o.k} tied to {t}")
            alias[o.k] = t

    def canon(n: int) -> int:
        return 32 + alias.get(n - 32, n - 32) if n >= 32 else n

    for i in insns:
        for f in ("fs", "ft", "fd", "rt", "rd"):
            v = getattr(i, f)
            if v >= 32 and not (i.op in ("cfc2", "ctc2") and f == "rd"):
                if i.op in ("mfc1", "mtc1") and f == "fs":
                    continue
                setattr(i, f, canon(v))
        i.regs = tuple(canon(r) for r in i.regs)
        i.fregs = tuple(canon(r) for r in i.fregs)
        if i.mem and i.mem[0] == "base" and i.mem[1] >= 32:
            i.mem = ("base", canon(i.mem[1]), i.mem[2])
        if i.mem and i.mem[0] == "op":
            i.mem = ("op", alias.get(i.mem[1], i.mem[1]), i.mem[2])  # (N bytes into it)

    # What each operand is to the instructions: a vector register, an integer register, a float
    # register (mfc1 / mtc1), or a place in memory.
    vec, gpr, fpr, mem = set(), set(), set(), set()
    named_floats: dict[int, str] = {}
    float_written = False
    for i in insns:
        reads, wfull, wpart = _effects(i)
        for r in reads | wfull | wpart:
            if isinstance(r, int) and r >= 32:
                vec.add(r - 32)
            elif isinstance(r, tuple) and r[0] == "r" and r[1] >= 32:
                gpr.add(r[1] - 32)
        if i.op == "mfc1" and i.float_register is not None:
            value = float_arg_register(i.float_register) if float_arg_register is not None else None
            if value is None or float_written:
                raise Vu0Unsupported(f"$f{i.float_register} has no proved leading float argument")
            named_floats[i.float_register] = value
        elif i.op in ("mfc1", "mtc1"):
            fpr.add(alias.get(i.fs, i.fs))
        if i.op == "mtc1":
            float_written = True
        fpr |= {r - 32 for r in i.fregs if r >= 32}
        if i.mem and i.mem[0] == "op":
            mem.add(i.mem[1])
    kinds = [vec, gpr, fpr, mem]
    for k in set().union(*kinds):
        if sum(k in s for s in kinds) > 1:
            raise Vu0Unsupported(f"operand {k} used as two kinds of register")
        if k not in ops:
            raise Vu0Unsupported(f"operand {k}")

    # The named registers: what this statement reads that neither it nor an earlier statement
    # of the function wrote is a value from outside the function.
    written_vf, acc, q, vi = dict(state.vf), state.acc, state.q, set(state.vi)
    gpr_written: set[int] = set()
    gpr_args: dict[int, str] = {}
    for i in insns:
        reads, wfull, wpart = _effects(i)
        # A masked write initializes only its selected components. A read of another component
        # still depends on a value from outside this function, not the local state's zero.
        for register, mask in _component_reads(i).items():
            if isinstance(register, int) and register >= 32:
                continue  # an operand's C variable supplies its value
            available = acc if register == "acc" else written_vf.get(register, 0)
            missing = mask & ~available
            if missing:
                name = "ACC" if register == "acc" else f"$vf{register}"
                components = "".join(_LANES[c] for c in _comps(missing))
                raise Vu0Unsupported(f"{name}.{components} read before the function writes it")
        for r in reads:
            if r == "q" and not q:
                raise Vu0Unsupported("Q read before the function writes it")
            if isinstance(r, tuple) and r[0] == "vi" and r[1] not in vi:
                raise Vu0Unsupported(f"$vi{r[1]} read before the function writes it")
            if isinstance(r, tuple) and r[0] == "r" and r[1] < 32 and r[1] != 0 and r[1] not in gpr_written:
                text_ = arg_register(r[1]) if arg_register is not None and 4 <= r[1] <= 11 else None
                if text_ is None:
                    raise Vu0Unsupported(f"${r[1]} read before the statement writes it")
                gpr_args[r[1]] = text_
                gpr_written.add(r[1])
        for r in wfull | wpart:
            if isinstance(r, int) and r < 32:
                mask = i.dest & 14 if i.op == "vopmsub" else (15 if r in wfull else i.dest)
                written_vf[r] = written_vf.get(r, 0) | mask
            elif r == "acc":
                acc |= i.dest & 14 if i.op == "vopmula" else i.dest
            elif r == "q":
                q = True
            elif isinstance(r, tuple) and r[0] == "vi":
                vi.add(r[1])
            elif isinstance(r, tuple) and r[0] == "r" and r[1] < 32:
                gpr_written.add(r[1])
    em = _Emitter(vu, vu_flush, ps2)
    # The flags, where something reads them: this statement, or the next one (vu0.h's vu0_moved compares into $vf0,
    # which only they show, and reads them in a statement of its own).
    em.vu_flags = shared and (any(i.op == "cfc2" and i.rd in (16, 17) for i in insns) or any(
        i.op.startswith(("vadd", "vsub")) and i.fd == 0 and not i.op.startswith(("vadda", "vsuba")) for i in insns))
    pre: list[str] = []
    body: list[str] = []
    post: list[str] = []
    for register, value in sorted(named_floats.items()):
        pre.append(f"openrac_f32 openrac_argf{register}_ = {value};")

    kept: set[int] = set()  # inputs that are values, kept in a local of the block

    def ptr_of(o: Operand) -> str:
        if o.lv_addr is not None:
            return f"G(openrac_quadword_address((gaddr)({o.lv_addr})))"
        if o.lv_text is not None:
            return f"(void *)&({o.lv_text})"
        if shared and o.value is not None and not o.output:
            if o.k not in kept:
                kept.add(o.k)
                pre.append(f"const __typeof__({o.value}) openrac_k{o.k}_ = ({o.value});")
            return f"(void *)&openrac_k{o.k}_"
        raise Vu0Unsupported(f"operand {o.k} has no place in memory")

    def size_of(o: Operand) -> str:
        if o.lv_addr is not None:
            return "16"
        if o.lv_text is None:
            return f"(sizeof openrac_k{o.k}_ < 16 ? sizeof openrac_k{o.k}_ : 16)"
        return f"(sizeof({o.lv_text}) < 16 ? sizeof({o.lv_text}) : 16)"

    # Vector operands: four floats, from the C variable, back to it.
    first_write: dict[int, _Ins] = {}
    for i in insns:
        _, wfull, wpart = _effects(i)
        for r in wfull | wpart:
            if isinstance(r, int) and r >= 32 and (r - 32) not in first_write:
                first_write[r - 32] = i
    fill_from: dict[int, int] = {}  # output -> the register whose fields it starts with
    for k in sorted(vec):
        o = ops[k]
        pre.append(f"openrac_f32 openrac_v{k}_[4] = {{0.0f, 0.0f, 0.0f, 0.0f}};")
        if not o.output:
            at = ptr_of(o)  # (it can add the local it names)
            pre.append(f"memcpy(openrac_v{k}_, {at}, {size_of(o)});")
            continue
        pre.append(f"void *const openrac_p{k}_ = {ptr_of(o)};")
        tied = [t for t, to in alias.items() if to == k]
        if tied:
            at = ptr_of(ops[tied[0]])
            pre.append(f"memcpy(openrac_v{k}_, {at}, {size_of(ops[tied[0]])});")
        else:
            pre.append(f"memcpy(openrac_v{k}_, openrac_p{k}_, {size_of(o)});")
            i = first_write.get(k)
            # The same variable given as an input too has one register for both: it keeps its own fields.
            also_read = any(t != k and not ops[t].output and
                            (ops[t].lv_text or ops[t].lv_addr or ops[t].value) in (o.lv_text, o.lv_addr) for t in vec)
            if (not o.constraint.lstrip().startswith("+") and i is not None and i.dest != 15
                    and i.op not in ("lqc2", "qmtc2") and i.fs != 32 + k and not also_read):
                # An output GCC gave a register of its own, written in part: the fields left are
                # those of the register the instruction reads first, the one GCC gives an output
                # whose input dies there (vadd.xyz %0, %1, %2 keeps %1's w, as headers/vu0.h's
                # vec_add_ab does). $vf0 is no operand's register: after it, the second one's
                # (vsub.xyz %0, $vf0, %1, headers/vu0.h's vec_neg).
                fill_from[k] = i.ft if i.fs == 0 and i.ft not in (0, 32 + k) else i.fs
        post.append(f"memcpy(openrac_p{k}_, openrac_v{k}_, {size_of(o)});")

    # Integer register operands: 64 bits and the upper half, as the EE's register holds a value.
    for k in sorted(gpr):
        o = ops[k]
        pre.append(f"openrac_u64 openrac_o{k}_ = 0, openrac_oh{k}_ = 0;")
        src = None
        tied = [t for t, to in alias.items() if to == k]
        if not o.output:
            src = o
        elif tied:
            src = ops[tied[0]]
        elif o.constraint.lstrip().startswith("+"):
            src = o
        if src is not None:
            v = src.value if src.value is not None else src.lv_text
            if v is None:
                raise Vu0Unsupported(f"operand {k} has no value")
            if src.ctype == "float":  # its bits, as GCC moves it to the register (mfc1)
                pre.append(f"{{ const openrac_f32 openrac_in_ = ({v}); openrac_s32 w_; memcpy(&w_, &openrac_in_, 4); "
                           f"openrac_o{k}_ = (openrac_u64)(openrac_s64)w_; }}")
            else:
                pre.append(f"{{ const __typeof__({v}) openrac_in_ = ({v}); "
                           f"if (sizeof(openrac_in_) > 8) {{ openrac_uti w_ = 0; memcpy(&w_, &openrac_in_, 16); "
                           f"openrac_o{k}_ = (openrac_u64)w_; openrac_oh{k}_ = (openrac_u64)(w_ >> 64); }} "
                           f"else if (sizeof(openrac_in_) > 4) {{ openrac_u64 w_ = 0; memcpy(&w_, &openrac_in_, 8); "
                           f"openrac_o{k}_ = w_; }} "
                           f"else {{ openrac_o{k}_ = (openrac_u64)(openrac_s64)(openrac_s32)(openrac_in_); }} }}")
        if o.output:
            if o.lv_text is None:
                raise Vu0Unsupported(f"output {k} without an lvalue")
            if o.ctype == "float":
                post.append(f"{{ const openrac_u32 w_ = (openrac_u32)openrac_o{k}_; memcpy((void *)&({o.lv_text}), &w_, 4); }}")
                continue
            t = o.host_type
            post.append(f"{{ if (sizeof({t}) > 8) {{ openrac_uti w_ = ((openrac_uti)openrac_oh{k}_ << 64) | openrac_o{k}_; "
                        f"memcpy((void *)&({o.lv_text}), &w_, 16); }} "
                        f"else {{ ({o.lv_text}) = ({t})openrac_o{k}_; }} }}")
    # Float operands of mfc1 / mtc1.
    for k in sorted(fpr):
        o = ops[k]
        if o.ctype not in ("float",):
            raise Vu0Unsupported(f"operand {k} of mfc1/mtc1 is not a float")
        pre.append(f"openrac_f32 openrac_f{k}_ = {o.value if not o.output else o.lv_text};")
        if o.output:
            post.append(f"({o.lv_text}) = openrac_f{k}_;")
    for n in sorted({r for i in insns for r in i.fregs if r < 32}):
        pre.append(f"openrac_f32 openrac_fr{n}_ = 0.0f;")
    if any(i.op == "fpu" and i.text in ("mula.s", "adda.s", "madd.s", "msub.s") for i in insns):
        pre.append("openrac_f32 openrac_facc_ = 0.0f;")
    # Memory operands: the address, once.
    words = {i.mem[1] for i in insns if i.op in _WORDS and i.mem[0] == "op"}
    for k in sorted(mem):
        o = ops[k]
        at = f"G((gaddr)({o.lv_addr}))" if k in words and o.lv_addr is not None else ptr_of(o)
        pre.append(f"void *const openrac_m{k}_ = {at};")
    # The integer registers the block names.
    regs = sorted({r[1] for i in insns for part in _effects(i) for r in part
                   if isinstance(r, tuple) and r[0] == "r" and 0 < r[1] < 32})
    for n in regs:
        init = gpr_args.get(n)
        val = f"(openrac_u64)(openrac_s64)(openrac_s32)({init})" if init is not None else "0"
        pre.append(f"openrac_u64 openrac_r{n}_ = {val}, openrac_h{n}_ = 0;")

    def address(m: tuple) -> str:
        if m[0] == "op":
            return f"((uint8_t *)openrac_m{m[1]}_ + {m[2]})" if m[2] else f"(uint8_t *)openrac_m{m[1]}_"
        if m[0] == "symbol":
            value = symbol_address(m[1]) if symbol_address is not None else None
            if value is None:
                raise Vu0Unsupported(f"memory symbol {m[1]!r} has no known address")
            return f"(uint8_t *)G(openrac_quadword_address((gaddr)({value}) + (gaddr)({m[2]})))"
        reg = em.R(m[1])
        return f"(uint8_t *)G(openrac_quadword_address((gaddr)({reg}) + (gaddr)({m[2]})))"

    def address_of_word(m: tuple) -> str:
        if m[0] == "base":
            return f"G((gaddr)({em.R(m[1])}) + (gaddr)({m[2]}))"
        if m[0] == "symbol":
            raise Vu0Unsupported(f"memory symbol {m[1]!r}")
        return address(m)

    def immediate(i: _Ins) -> str:
        m = re.fullmatch(r"%(\d+)", i.imm or "")
        if m:
            o = ops.get(int(m.group(1)))
            if o is None or o.value is None:
                raise Vu0Unsupported(f"{i.text}: immediate {i.imm}")
            return f"({o.value})"
        try:
            return str(int(i.imm or "", 0))
        except ValueError:
            raise Vu0Unsupported(f"{i.text}: immediate {i.imm}") from None

    def label(i: _Ins, at: int) -> str:
        """The C label of the numbered label I (a branch or the label itself, instruction AT) names."""
        name = i.label
        m = re.fullmatch(r"(\d+)([fb])", name)
        where = [k for k, x in enumerate(insns) if x.op == "label" and x.label == (m.group(1) if m else name)]
        if m:
            where = [k for k in where if k > at][:1] if m.group(2) == "f" else [k for k in where if k < at][-1:]
        elif i.op == "label":
            where = [at]
        if len(where) != 1:
            raise Vu0Unsupported(f"{i.text}: label {name}")
        return f"openrac_L{serial}_{where[0]}_"

    pending: tuple[str, str] | None = None  # a branch whose delay slot comes next: its flag and label
    for at_, i in enumerate(insns):
        after = None
        if i.op == "label":
            if pending is not None:
                raise Vu0Unsupported("a label in a delay slot")
            body.append(f"{label(i, at_)}: __attribute__((unused));")
            continue
        if i.op == "branch":
            if pending is not None:
                raise Vu0Unsupported("a branch in a delay slot")
            x = [f"(openrac_s64){em.R(r)}" for r in i.regs]
            likely = i.text.endswith("l")  # its delay slot runs only when it is taken
            test = {"b": "1", "beq": "{0} == {1}", "bne": "{0} != {1}", "beqz": "{0} == 0", "bnez": "{0} != 0",
                    "bgez": "{0} >= 0", "bltz": "{0} < 0", "blez": "{0} <= 0", "bgtz": "{0} > 0"}[i.text.rstrip("l") if likely else i.text].format(*x)
            body.append(f"openrac_b_ = {test};")
            pending = ("openrac_b_", label(i, at_))
            if likely:
                body.append("if (openrac_b_) {")
            continue
        if pending is not None:
            closes = " }" if insns[at_ - 1].text.endswith("l") else ""
            after, pending = f"if ({pending[0]}) goto {pending[1]};{closes}", None
        if i.op in ("gpr", "vcallms", "nop", "fpu", *_WORDS):
            if i.op == "fpu":
                body += _float(i, ps2)
            elif i.op in _WORDS:
                value = _fr(i.fregs[0]) if i.fregs else em.R(i.regs[0])
                word = "openrac_f32" if i.fregs else "openrac_s32"
                if i.op.startswith("l"):
                    into = f"{value} = w_;" if i.fregs else f"{value} = (openrac_u64)(openrac_s64)w_;"
                    if i.fregs or i.regs[0] != 0:
                        body.append(f"{{ {word} w_; memcpy(&w_, {address_of_word(i.mem)}, 4); {into} }}")
                else:
                    body.append(f"{{ const {word} w_ = ({word}){value}; memcpy({address_of_word(i.mem)}, &w_, 4); }}")
            elif i.op == "gpr":
                body += _general(em, i, immediate(i) if i.imm is not None else "")
            elif i.op == "vcallms":
                try:
                    program = (programs or {}).get(int(i.imm or "", 0))
                except ValueError:
                    program = None
                if program is None:
                    raise Vu0Unsupported(f"a VU0 microprogram (vcallms {i.imm})")
                body.append(f"{{ extern void {program}(void); {program}(); }}")
            if after:
                body.append(after)
            continue
        for k, reg in list(fill_from.items()):
            if _writes(i, 32 + k):
                body += [f"openrac_v{k}_[{c}] = {em.vf(reg, c)};" for c in range(4)]
                del fill_from[k]
        op = i.op
        if op == "lqc2":
            if i.ft != 0:
                body.append(f"memcpy(openrac_t_, {address(i.mem)}, 16);")
                body += [f"{em.vf(i.ft, c)} = openrac_t_[{c}];" for c in range(4)]
        elif op == "sqc2":
            body += [f"openrac_t_[{c}] = {em.vf(i.ft, c)};" for c in range(4)]
            body.append(f"memcpy({address(i.mem)}, openrac_t_, 16);")
        elif op == "lq":
            body.append(f"memcpy(&openrac_q_, {address(i.mem)}, 16);")
            if i.rt != 0:
                body += [f"{em.R(i.rt)} = (openrac_u64)openrac_q_;", f"{em.H(i.rt)} = (openrac_u64)(openrac_q_ >> 64);"]
        elif op == "sq":
            body.append(f"openrac_q_ = ((openrac_uti){em.H(i.rt)} << 64) | (openrac_uti){em.R(i.rt)};")
            body.append(f"memcpy({address(i.mem)}, &openrac_q_, 16);")
        elif op == "mfc1":
            value = (f"openrac_argf{i.float_register}_" if i.float_register is not None
                     else f"openrac_f{alias.get(i.fs, i.fs)}_")
            body += em.W(i.rt, f"(openrac_u64)(openrac_s64)(openrac_s32)openrac_ee_bits({value})")
        elif op == "mtc1":
            body.append(f"openrac_f{alias.get(i.fs, i.fs)}_ = openrac_ee_f((openrac_u32){em.R(i.rt)});")
        elif op.startswith("ds"):
            sa = i.sa + (32 if op.endswith("32") else 0)
            src = em.R(i.rt)
            if op.startswith("dsll"):
                value = f"(openrac_u64){src} << {sa}"
            elif op.startswith("dsrl"):
                value = f"(openrac_u64){src} >> {sa}"
            else:
                value = f"(openrac_u64)((openrac_s64){src} >> {sa})"
            body += em.W(i.rd, value)
        elif op == "qmfc2" and i.rt != 0:
            body += [f"{em.R(i.rt)} = (openrac_u64)openrac_ee_bits({em.vf(i.rd, 0)}) | ((openrac_u64)openrac_ee_bits({em.vf(i.rd, 1)}) << 32);",
                     f"{em.H(i.rt)} = (openrac_u64)openrac_ee_bits({em.vf(i.rd, 2)}) | ((openrac_u64)openrac_ee_bits({em.vf(i.rd, 3)}) << 32);"]
        elif op == "qmfc2":
            pass
        else:
            try:
                body += em.vu0(i)
            except Exception as e:  # asmc.AsmUnsupported, or a field this module did not set
                raise Vu0Unsupported(f"{i.text}: {e}") from e
        if after:
            body.append(after)
    if pending is not None:
        raise Vu0Unsupported("a branch at the end")

    state.vf, state.acc, state.q, state.vi = written_vf, acc, q, vi
    if any(f"{vu}->" in b for b in body):
        state.used = True
    branches = "int openrac_b_ = 0; (void)openrac_b_;" if any(i.op == "branch" for i in insns) else ""
    inner = ["openrac_f32 v_[4]; openrac_u32 m_ = 0; gaddr t_ = 0; openrac_f32 openrac_t_[4]; "
             "openrac_uti openrac_q_ = 0;", *([branches] if branches else []), *body,
             "(void)v_; (void)m_; (void)t_; (void)openrac_t_; (void)openrac_q_;"]
    return "GBARRIER(); { " + " ".join(pre) + " { " + " ".join(inner) + " } " + " ".join(post) + " } GBARRIER();"


def _fr(n: int) -> str:
    """An FPU register's local: a named one's, or operand %N's."""
    return f"openrac_fr{n}_" if n < 32 else f"openrac_f{n - 32}_"


_PS2_FLOAT = {
    "madd.s": "openrac_ps2_add(openrac_facc_, openrac_ps2_mul({a}, {b}))",
    "msub.s": "openrac_ps2_sub(openrac_facc_, openrac_ps2_mul({a}, {b}))",
    "sqrt.s": "openrac_ps2_sqrt({a})", "div.s": "openrac_ps2_div({a}, {b})", "add.s": "openrac_ps2_add({a}, {b})",
    "sub.s": "openrac_ps2_sub({a}, {b})", "mul.s": "openrac_ps2_mul({a}, {b})",
}


def _float(i: _Ins, ps2: bool = False) -> list[str]:
    """An FPU instruction (FPU_OPS) as asmc.py's Translator writes it; PS2: by the EE's rules (ps2float.h), whose
    largest number is a NaN to the host's sqrtf and operators."""
    r = [_fr(n) for n in i.fregs]
    op = i.text
    if ps2 and op in ("mula.s", "adda.s"):
        return [f"openrac_facc_ = openrac_ps2_{op[:3]}({r[0]}, {r[1]});"]
    if op in ("mula.s", "adda.s"):
        return [f"openrac_facc_ = {r[0]} {'*' if op == 'mula.s' else '+'} {r[1]};"]
    d, a = r[0], r[1]
    if ps2 and op in _PS2_FLOAT:
        return [f"{d} = {_PS2_FLOAT[op].format(a=a, b=r[2] if len(r) == 3 else '')};"]
    if op in ("madd.s", "msub.s"):
        return [f"{d} = openrac_facc_ {'+' if op == 'madd.s' else '-'} {a} * {r[2]};"]
    value = {
        "abs.s": f"openrac_ee_fabs({a})", "sqrt.s": f"openrac_ee_sqrt({a})", "neg.s": f"openrac_ee_fneg({a})", "mov.s": a,
        "cvt.w.s": f"openrac_ee_f(openrac_ee_cvtws({a}))", "cvt.s.w": f"(openrac_f32)(openrac_s32)openrac_ee_bits({a})",
        **({"add.s": f"{a} + {r[2]}", "sub.s": f"{a} - {r[2]}", "mul.s": f"{a} * {r[2]}",
            "div.s": f"openrac_ee_fdiv({a}, {r[2]})", "max.s": f"openrac_ee_max({a}, {r[2]})",
            "min.s": f"openrac_ee_min({a}, {r[2]})"} if len(r) == 3 else {}),
    }[op]
    return [f"{d} = {value};"]


def _general(em: _Emitter, i: _Ins, imm: str) -> list[str]:
    """A general register instruction (GPR_OPS) on the 64-bit halves R and H of its registers. The 32-bit
    ones extend their result's sign, as the EE does; the parallel ones write all 128 bits."""
    d, args = i.regs[0], i.regs[1:]
    if i.text == "mtsab":
        return [f"m_ = (((openrac_u32){em.R(args[0])} ^ (openrac_u32)({imm})) & 15u) * 8u;"]
    if d == 0:
        return []
    r, h = [em.R(a) for a in args], [em.H(a) for a in args]
    word = lambda text: [f"{em.R(d)} = (openrac_u64)(openrac_s64)(openrac_s32)({text});"]  # noqa: E731
    both = lambda low, high: [f"{{ const openrac_u64 lo_ = {low}, hi_ = {high}; {em.R(d)} = lo_; {em.H(d)} = hi_; }}"]  # noqa: E731
    op = i.text
    lower_word = lambda x: f"((openrac_u64)({x}) & 0xFFFFFFFFull)"  # noqa: E731
    if op == "move":
        return [f"{em.R(d)} = {r[0]};"]
    if op == "li":
        return word(imm)
    if op == "li.s":
        return word(f"openrac_ee_bits((openrac_f32)({imm}))")
    if op == "lui":
        return word(f"(openrac_u32)({imm}) << 16")
    if op in ("addi", "addiu"):
        return word(f"(openrac_u32){r[0]} + (openrac_u32)({imm})")
    if op == "daddiu":
        return [f"{em.R(d)} = (openrac_u64){r[0]} + (openrac_u64)(openrac_s64)({imm});"]
    if op in ("ori", "andi"):
        return [f"{em.R(d)} = (openrac_u64){r[0]} {'|' if op == 'ori' else '&'} (openrac_u64)((openrac_u32)({imm}) & 0xFFFFu);"]
    if op in ("sll", "srl"):
        return word(f"(openrac_u32){r[0]} {'<<' if op == 'sll' else '>>'} ({imm})")
    if op == "sra":
        return word(f"(openrac_s32){r[0]} >> ({imm})")
    if op in ("addu", "subu", "sub"):
        return word(f"(openrac_u32){r[0]} {'+' if op == 'addu' else '-'} (openrac_u32){r[1]}")
    if op == "pexew":
        return both(f"{lower_word(h[0])} | ((openrac_u64)({r[0]}) & ~0xFFFFFFFFull)",
                    f"{lower_word(r[0])} | ((openrac_u64)({h[0]}) & ~0xFFFFFFFFull)")
    if op == "plzcw":
        def count(x: str) -> str:
            """The leading bits like the sign bit, less one."""
            return (f"({{ openrac_u32 w_ = (openrac_u32)({x}); w_ ^= (openrac_u32)((openrac_s32)w_ >> 31); "
                    f"(openrac_u64)(w_ ? (openrac_u32)__builtin_clz(w_) - 1u : 31u); }})")
        return [f"{em.R(d)} = {count(r[0])} | {count(f'(openrac_u64)({r[0]}) >> 32')} << 32;"]
    if op in ("psraw", "psrlw", "psllw"):
        kind, sign = ("openrac_s32" if op == "psraw" else "openrac_u32"), "<<" if op == "psllw" else ">>"
        one = lambda x: f"(openrac_u64)(openrac_u32)(({kind})({x}) {sign} ({imm}))"  # noqa: E731
        two = lambda x: f"{one(x)} | {one(f'(openrac_u64)({x}) >> 32')} << 32"  # noqa: E731
        return both(two(r[0]), two(h[0]))
    if op in ("and", "or", "xor", "daddu"):
        sign = {"and": "&", "or": "|", "xor": "^", "daddu": "+"}[op]
        return [f"{em.R(d)} = (openrac_u64){r[0]} {sign} (openrac_u64){r[1]};"]
    if op == "nor":
        return [f"{em.R(d)} = ~((openrac_u64){r[0]} | (openrac_u64){r[1]});"]
    if op in ("por", "pand"):
        sign = "|" if op == "por" else "&"
        return both(f"(openrac_u64){r[0]} {sign} (openrac_u64){r[1]}", f"(openrac_u64){h[0]} {sign} (openrac_u64){h[1]}")
    if op == "pnor":
        return both(f"~((openrac_u64){r[0]} | (openrac_u64){r[1]})", f"~((openrac_u64){h[0]} | (openrac_u64){h[1]})")
    if op == "qfsrv":
        whole = [f"((openrac_uti){high} << 64 | (openrac_uti){low})" for low, high in zip(r, h)]
        return [f"{{ const openrac_uti a_ = {whole[0]}, b_ = {whole[1]}, w_ = m_ ? b_ >> m_ | a_ << (128u - m_) : b_; "
                f"{em.R(d)} = (openrac_u64)w_; {em.H(d)} = (openrac_u64)(w_ >> 64); }}"]
    if op == "pcpyld":
        return both(f"(openrac_u64){r[1]}", f"(openrac_u64){r[0]}")
    if op == "pcpyud":
        return both(f"(openrac_u64){h[0]}", f"(openrac_u64){h[1]}")
    if op in ("pextlw", "pextuw"):
        s, t = (r[0], r[1]) if op == "pextlw" else (h[0], h[1])
        return both(f"{lower_word(t)} | ((openrac_u64)({s}) << 32)", f"((openrac_u64)({t}) >> 32) | ((openrac_u64)({s}) & ~0xFFFFFFFFull)")
    if op == "prot3w":
        return both(f"((openrac_u64)({r[0]}) >> 32) | ((openrac_u64)({h[0]}) << 32)",
                    f"{lower_word(r[0])} | ((openrac_u64)({h[0]}) & ~0xFFFFFFFFull)")
    if op in ("pextlh", "pextlb"):
        bits = 16 if op == "pextlh" else 8
        mask = hex((1 << bits) - 1)

        def lanes(first: int) -> str:
            parts = []
            for k in range(32 // bits):
                at = (first + k) * bits
                parts.append(f"(((openrac_u64)({r[1]}) >> {at} & {mask}ull) << {2 * k * bits})")
                parts.append(f"(((openrac_u64)({r[0]}) >> {at} & {mask}ull) << {(2 * k + 1) * bits})")
            return " | ".join(parts)

        return both(lanes(0), lanes(32 // bits))
    raise Vu0Unsupported(op)


def _writes(i: _Ins, reg: int) -> bool:
    _, wfull, wpart = _effects(i)
    return reg in wfull or reg in wpart
