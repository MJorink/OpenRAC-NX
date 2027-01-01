# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""The order of a float product's factors in the game's code.

The EE's multiplier does not always give `a * b` and `b * a` the same last bit (port/common/ps2_float.h), so a
product needs its factors in the order mul.s has them. The game's compilers (ee-gcc 2.9-991111 and SN's 2.95.3, at -O2)
keep the C's order but for these cases, found by compiling small functions with both:

- A constant comes second: `0.3f * a` is mul.s a, 0.3f. So does a local that holds a constant, as long as the compiler
  still knows it at the product: its value is forgotten where two ways through the function meet (Known). A parameter of
  an `inline` function that its call gives a constant is such a local (constants_given).
- Arithmetic between constants, known locals among them, is worked out when the game is compiled: to the nearest
  float, where the EE's own would cut it (worked_out).
- A local that takes the product comes first: `b = a * b` is mul.s b, a.
- `(a + 1.0f) * b` is a * b + b, where b is in a register, the compiler has no other use for the 1.0f in sight and it
  is not in a loop.
"""

from __future__ import annotations

import struct
from collections.abc import Iterator
from typing import NamedTuple

LOOPS = ("ForStmt", "WhileStmt", "DoStmt")
WRAPPERS = ("ParenExpr", "ImplicitCastExpr", "CStyleCastExpr", "ConstantExpr")
ATTRIBUTES = ("AlignedAttr", "AsmLabelAttr", "SectionAttr")
LITERALS = ("FloatingLiteral", "IntegerLiteral")
EXITS = ("ReturnStmt", "BreakStmt", "ContinueStmt", "GotoStmt")
ASSIGNED = ("=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "|=", "^=")
SKIPPED_IFS = 9  # how many ifs a value outlives: the length of the compiler's path (gcc's cse.c, PATHLENGTH)
TABLE_CASES = 5  # a switch of this many cases jumps through a table, and no value is known behind that


def _inner(n: dict) -> list:
    return n.get("inner", [])


def _bare(n: dict) -> dict:
    """N without the parentheses and casts around it."""
    while n.get("kind") in WRAPPERS and _inner(n):
        n = _inner(n)[-1]
    return n


def _same_value(n: dict) -> dict:
    """N without parentheses, loads and casts that keep its type: not a conversion from another type."""
    while n.get("kind") == "ParenExpr" or (n.get("kind") in WRAPPERS and n.get("castKind") in ("LValueToRValue", "NoOp")):
        n = _inner(n)[-1]
    return n


def is_constant(n: dict) -> bool:
    """Whether N is worked out from literals alone."""
    n = _bare(n)
    if n.get("kind") in ("FloatingLiteral", "IntegerLiteral"):
        return True
    return n.get("kind") in ("UnaryOperator", "BinaryOperator") and bool(_inner(n)) and all(map(is_constant, _inner(n)))


def nearest(value: float) -> float:
    """The float nearest VALUE."""
    return struct.unpack("<f", struct.pack("<f", value))[0]


def worked_out(op: str, x: float, y: float) -> float | None:
    """What the game's compiler makes of a float operator between the floats X and Y: the nearest float. None where
    that is no ordinary number (the EE's arithmetic says what it is)."""
    if op == "/" and y == 0:
        return None
    # A double holds the exact sum, difference or product of two floats, and a quotient near enough.
    value = {"+": x + y, "-": x - y, "*": x * y}[op] if op != "/" else x / y
    return nearest(value) if 2.0**-126 <= abs(value) < 2.0**127 else None


def _is_float(n: dict) -> bool:
    kind = n.get("type", {})
    return kind.get("desugaredQualType", kind.get("qualType", "")).split()[-1:] == ["float"]


def value_of(n: dict, known: dict) -> float | None:
    """The number the compiler has for the float N, given the values of the KNOWN locals; None where it has none, or
    where N goes through anything but floats and whole literals."""
    kind, inner = n.get("kind"), _inner(n)
    if kind in LITERALS:
        value = float(n.get("value", "nan"))
        return nearest(value) if _is_float(n) and abs(value) < 2.0**127 else value  # clang gives nine digits of it
    if kind in WRAPPERS and inner:
        if n.get("castKind", "NoOp") not in ("NoOp", "LValueToRValue", "FloatingCast", "IntegralToFloating"):
            return None
        value = value_of(inner[-1], known)
        return nearest(value) if value is not None and _is_float(n) and abs(value) < 2.0**127 else value
    if kind == "DeclRefExpr":
        return known.get(_variable(n))
    if kind == "UnaryOperator" and n.get("opcode") == "-" and (_is_float(n) or _leaf(inner[0])):
        value = value_of(inner[0], known)
        return None if value is None else -value
    if _is_float(n) and kind == "BinaryOperator" and n.get("opcode") in ("+", "-", "*", "/"):
        x, y = (value_of(child, known) for child in inner)
        return worked_out(n["opcode"], x, y) if x is not None and y is not None else None
    return None


def _is_one(n: dict) -> bool:
    n = _bare(n)
    return n.get("kind") in ("FloatingLiteral", "IntegerLiteral") and float(n.get("value", 0)) == 1


def _variable(n: dict) -> str | None:
    """The id of the variable N reads or writes."""
    n = _same_value(n)
    return n["referencedDecl"].get("id") if n.get("kind") == "DeclRefExpr" else None


def _nodes(n: dict, loops: tuple = ()) -> Iterator[tuple[dict, tuple]]:
    """N and every node in it, each with the ids of the loops around it."""
    yield n, loops
    inside = (*loops, id(n)) if n.get("kind") in LOOPS else loops
    for child in _inner(n):
        if isinstance(child, dict):
            yield from _nodes(child, inside)


def _has(n: dict, kinds: tuple) -> bool:
    return any(child.get("kind") in kinds for child, _ in _nodes(n))


def _operands(n: dict, op: str) -> list:
    """What the C's `a op b op c` is made of; [N] when N is no such chain."""
    n = _bare(n)
    if n.get("kind") == "BinaryOperator" and n.get("opcode") == op:
        return [x for child in _inner(n) for x in _operands(child, op)]
    return [n]


def _leaf(n: dict) -> bool:
    return is_constant(n) or _variable(n) is not None


def constants_given(function: dict, arguments: list) -> dict[int, str]:
    """The parameters (index: id) of the inline FUNCTION that this call's ARGUMENTS give a constant which the compiler
    puts into its arithmetic: the body never writes the parameter."""
    parameters = [c for c in _inner(function) if c.get("kind") == "ParmVarDecl"]
    used: set[str | None] = set()
    written: set[str | None] = set()
    for n, _ in _nodes(function):
        kind, op = n.get("kind"), n.get("opcode")
        if kind == "BinaryOperator" and op in ("+", "-", "*", "/"):
            used.update(map(_variable, map(_bare, _inner(n))))
        elif (kind in ("BinaryOperator", "CompoundAssignOperator") and op in ASSIGNED) or op in ("++", "--", "&"):
            written.add(_variable(_inner(n)[0]))
    return {i: p["id"] for i, (p, argument) in enumerate(zip(parameters, arguments))
            if p.get("id") in used - written and is_constant(argument)}


class State(NamedTuple):
    """What the compiler knows at a place in the function."""

    known: dict = {}  # the locals that hold a constant: its value, None where only the compiler has it
    path: tuple = ()  # where it is: the label the code is behind, then each arm of an if it is in


class Known:
    """What the compiler's cse pass knows at each product and each literal. It follows the code from one
    label to the next: into both arms of an `if`, past an `if` whose body it can skip or that leaves the function, but
    not past the place where two ways meet again, nor into a loop. Found with both compilers, one shape at a time."""

    def __init__(self, body: dict, given: dict) -> None:
        self.at: dict[int, State] = {}  # by the node
        self._ifs = 0
        self._places = 0
        self._walk(body, self._label()._replace(known=given))

    def _label(self) -> State:
        """Behind a label: nothing is known."""
        self._places += 1
        return State({}, (self._places,))

    def _arm(self, before: State) -> State:
        """In an arm of an if: what was known before it, and what the arm adds is its own."""
        self._places += 1
        return State(before.known, (*before.path, self._places))

    def _set(self, target: dict, value: dict | None, state: State) -> State:
        """STATE after TARGET takes VALUE (None: something else than a constant)."""
        name = _variable(target)
        if name is None:
            return state
        known = {k: v for k, v in state.known.items() if k != name}
        return state._replace(known=known | self._holds(name, value, state))

    @staticmethod
    def _holds(name: str, value: dict | None, state: State) -> dict:
        """What is known of the variable NAME once it takes VALUE: nothing, or its constant."""
        if value is None:
            return {}
        number = value_of(value, state.known)
        constant = number is not None or is_constant(value) or _variable(value) in state.known
        return {name: number} if constant else {}

    def _walk(self, n: dict, state: State) -> State | None:
        """What is known after N, given what is before it; None where N never goes on to what follows it."""
        kind, op = n.get("kind"), n.get("opcode")
        if (kind == "BinaryOperator" and op in ("+", "-", "*", "/")) or kind in ("CompoundAssignOperator", *LITERALS):
            self.at[id(n)] = state
        if kind == "IfStmt":
            return self._if(n, state)
        if kind == "SwitchStmt":
            return self._switch(n, state)
        if kind == "ConditionalOperator":
            return self._choice(n, state)
        if kind in EXITS:
            self._all(_inner(n), state)
            return None
        if kind in LOOPS:
            # Only a for's first part runs once.
            first = _inner(n)[:1] if kind == "ForStmt" else []
            self._all(first, state)
            self._all(_inner(n)[len(first):], self._label())
            return self._label()
        if kind in ("LabelStmt", "CaseStmt", "DefaultStmt"):
            return self._all(_inner(n), self._label())
        if kind == "VarDecl":
            value = [c for c in _inner(n) if c.get("kind") not in ATTRIBUTES]
            state = self._all(value, state) or self._label()
            return state._replace(known=state.known | self._holds(n["id"], value[0] if value else None, state))
        after = self._all(_inner(n), state)
        if kind in ("BinaryOperator", "CompoundAssignOperator") and op in ASSIGNED:
            target, value = _inner(n)
            after = after or self._label()
            if op in ("+=", "-=", "*=", "/=") and _is_float(target) and _is_float(value):
                # `a *= b` is a = a * b.
                value = {"kind": "BinaryOperator", "opcode": op[0], "type": target["type"], "inner": [target, value]}
                return self._set(target, value if value_of(value, after.known) is not None else None, after)
            return self._set(target, value if op == "=" else None, after)
        if kind == "BinaryOperator" and op in ("&&", "||"):
            return self._label()  # As a value; _if reads a condition's own.
        if kind == "UnaryOperator" and op in ("++", "--"):
            return self._set(_inner(n)[0], None, after or self._label())
        return after

    def _all(self, nodes: list, state: State) -> State | None:
        """What is known after NODES, one after the other."""
        after: State | None = state
        for n in nodes:
            if isinstance(n, dict) and n:
                after = self._walk(n, self._label() if after is None else after)
        return after

    def _condition(self, n: dict, state: State) -> State:
        """What is known after a condition's parts, each reached by falling out of the one before it."""
        while _bare(n).get("kind") == "UnaryOperator" and _bare(n)["opcode"] == "!":
            n = _inner(_bare(n))[0]
        n = _bare(n)
        if n.get("kind") == "BinaryOperator" and n.get("opcode") in ("&&", "||"):
            for part in _inner(n):
                state = self._condition(part, state)
            return state
        return self._walk(n, state) or self._label()

    def _if(self, n: dict, state: State) -> State | None:
        parts = [c for c in _inner(n) if isinstance(c, dict) and c]
        condition, then, other = parts[0], parts[1], parts[2] if len(parts) > 2 else None
        state = self._condition(condition, state)
        negated = _bare(condition).get("opcode") == "!"
        inside = _inner(_bare(condition))[0] if negated else condition
        ands, ors = len(_operands(inside, "&&")), len(_operands(inside, "||"))
        if negated:
            ands, ors = ors, ands

        # A label that two jumps go to is where ways meet: the body's of `a || b || c`, the else's of `a && b`.
        after_then = self._walk(then, self._arm(state) if ors <= 2 else self._label())
        if other is not None:
            before = self._arm(state) if ands == 1 else self._label()
            after_other = self._walk(other, before)
            if after_then is None:
                return after_other
            if after_other is not None and self._one_choice(then, other):
                return self._past(state, then) if ands == ors == 1 else self._label()
            return self._label()
        if after_then is None:
            return state if ands == 1 or (ands == 2 and self._bare_exit(then)) else self._label()
        self._ifs += 1
        if ands > 1 or ors > 1 or self._meets(then) or self._ifs > SKIPPED_IFS:
            self._ifs = 0
            return self._label()
        return self._past(state, then)

    @staticmethod
    def _written(body: dict) -> set:
        """The variables BODY gives another value."""
        return {_variable(_inner(n)[0]) for n, _ in _nodes(body)
                if n.get("opcode") in (*ASSIGNED, "++", "--") and _inner(n)}

    def _past(self, before: State, body: dict) -> State:
        """Behind the BODY of an if that the compiler sees past."""
        written = self._written(body)
        return before._replace(known={k: v for k, v in before.known.items() if k not in written})

    def _meets(self, body: dict) -> bool:
        """Whether a label is left inside the BODY of an if that goes on to what follows it."""
        if _has(body, (*LOOPS, "SwitchStmt", "ConditionalOperator", "LabelStmt")):
            return True
        ifs = [n for n, _ in _nodes(body) if n.get("kind") == "IfStmt"]
        return any(not self._leaves(n) for n in ifs) or any(
            n.get("kind") == "BinaryOperator" and n.get("opcode") in ("&&", "||") for n, _ in _nodes(body)
        )

    @staticmethod
    def _bare_exit(body: dict) -> bool:
        """Whether BODY only leaves: no more than a `return`, `break` or `continue`."""
        while body.get("kind") == "CompoundStmt" and len(_inner(body)) == 1:
            body = _inner(body)[0]
        return body.get("kind") in EXITS

    def _leaves(self, n: dict) -> bool:
        """Whether the if N, which has no else, only leaves."""
        parts = [c for c in _inner(n) if isinstance(c, dict) and c]
        return len(parts) == 2 and self._bare_exit(parts[1])

    @staticmethod
    def _one_choice(then: dict, other: dict) -> bool:
        """Whether an if and its else only choose a value for one local, which the compiler does without a label."""
        arms = []
        for arm in (then, other):
            while arm.get("kind") == "CompoundStmt" and len(_inner(arm)) == 1:
                arm = _inner(arm)[0]
            if arm.get("kind") != "BinaryOperator" or arm.get("opcode") != "=":
                return False
            arms.append(_inner(arm))
        (x, a), (y, b) = arms
        return _variable(x) is not None and _variable(x) == _variable(y) and Known._plain(a, b) and (_leaf(a) or _leaf(b))

    @staticmethod
    def _plain(a: dict, b: dict) -> bool:
        """Whether a choice between A and B needs no label: each a value read, or its sign changed."""
        return not any(_has(x, ("BinaryOperator", "CallExpr", "ConditionalOperator")) for x in (a, b))

    def _choice(self, n: dict, state: State) -> State:
        condition, a, b = _inner(n)
        state = self._condition(condition, state)
        self._walk(a, state)
        self._walk(b, state)
        return state if self._plain(a, b) else self._label()

    def _switch(self, n: dict, state: State) -> State:
        value, body = [c for c in _inner(n) if isinstance(c, dict) and c][-2:]
        state = self._walk(value, state) or self._label()
        cases = sum(child.get("kind") == "CaseStmt" for child, _ in _nodes(body))
        if cases >= TABLE_CASES:
            state = self._label()
        after: State | None = None
        for child in _inner(body):
            if child.get("kind") in ("CaseStmt", "DefaultStmt"):
                statement = _inner(child)[-1] if _inner(child) else {}
                alone = statement.get("kind") not in ("CaseStmt", "DefaultStmt")
                alone = alone and after is None and (child["kind"] == "CaseStmt" or cases == 1)
                while statement.get("kind") in ("CaseStmt", "DefaultStmt"):
                    statement = _inner(statement)[-1]
                after = self._walk(statement, self._arm(state) if alone else self._label())
            else:
                after = self._walk(child, after or self._label())
        return self._label()


class Products:
    """What the compiler does with the float products of one function's BODY. REGISTERS says whether a variable (its
    declaration's id) is a local or a parameter kept in a register; GIVEN has the parameters that hold a
    constant from the start, and its value."""

    def __init__(self, body: dict, registers, given: dict | None = None) -> None:
        self.registers = registers
        self.targets: dict[int, str] = {}  # a product's node: the variable it is assigned to
        self.loops: dict[int, tuple] = {}
        self.known = Known(body, given or {}).at
        self.ones: dict[int, tuple] = {}  # each 1.0f of the function: where it is
        for n, loops in _nodes(body):
            kind, op = n.get("kind"), n.get("opcode")
            if kind == "BinaryOperator" and op == "*":
                self.loops[id(n)] = loops
            elif kind == "CompoundAssignOperator":
                self.loops[id(n)] = loops
            elif kind == "BinaryOperator" and op == "=":
                target, value = _inner(n)
                name = _variable(target)
                if name is not None:
                    self.targets[id(_same_value(value))] = name
            # A 1 that becomes a float counts as a 1.0f; an integer 1 does not.
            if (kind == "FloatingLiteral" or n.get("castKind") == "IntegralToFloating") and _is_one(n):
                literal = id(_bare(n))
                self.ones[literal] = self.known.get(literal, State()).path

    def _constant(self, n: dict, known: dict) -> bool:
        n = _bare(n)
        if n.get("kind") in ("UnaryOperator", "BinaryOperator") and n.get("opcode") in ("+", "-", "*", "/"):
            return all(self._constant(child, known) for child in _inner(n))
        name = _variable(n)
        return is_constant(n) or (name in known and self.registers(name))

    def value(self, n: dict, op: str, x: dict, y: dict) -> float | None:
        """The value the compiler worked out for the node N, the float `x op y`; None where the game's code does."""
        known = {k: v for k, v in self.known.get(id(n), State()).known.items() if self.registers(k)}
        a, b = value_of(x, known), value_of(y, known)
        return worked_out(op, a, b) if a is not None and b is not None else None

    def swapped(self, product: dict, x: dict, y: dict) -> bool:
        """Whether PRODUCT, `x * y` in the C, is mul.s y, x."""
        known = self.known.get(id(product), State()).known
        if self._constant(x, known) or self._constant(y, known):
            return not self._constant(y, known)
        name = self.targets.get(id(product))
        return name is not None and _variable(y) == name != _variable(x) and self.registers(name)

    def _shared(self, one: dict) -> bool:
        """Whether the compiler keeps the 1.0f ONE in a register for another use as well: one it can see from here."""
        mine = self.ones.get(id(_bare(one)), ())
        return any(path[:len(mine)] == mine[:len(path)] for node, path in self.ones.items() if node != id(_bare(one)))

    def plus_one(self, product: dict, x: dict, y: dict) -> dict | None:
        """The `a` of PRODUCT, `x * y` with X an `a + 1.0f`, where it is a * y + y; None where it is not."""
        x, y = _bare(x), _same_value(y)
        if self.loops.get(id(product), ()) or x.get("kind") != "BinaryOperator" or x["opcode"] != "+":
            return None
        a, b = _inner(x)
        if _is_one(a) == _is_one(b) or self._shared(a if _is_one(a) else b):
            return None
        in_register = y.get("kind") == "CallExpr" or ((name := _variable(y)) is not None and self.registers(name))
        return (b if _is_one(a) else a) if in_register else None
