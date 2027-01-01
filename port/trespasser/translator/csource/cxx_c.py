# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""C++ sources of a decompilation as C, for hostgen, which reads C.

Size Matters' decompilation has C++ sources among its levels' bodies where the console's compiler needed
C++ for the same code. Most are C with a little C++: a linkage block, bool, a tag as a type's name, a
reference, a small template, a default argument, a record with a base or with functions of its own.
convert() writes such a source as C, by its tokens and, for templates and functions that share a name, by
what Clang says it instantiates. What it does not know raises NotC: such a body needs C of the port's own
(hostgen.json "own_units", "libraries"). What it writes is read by Clang as every unit is.

Not run on its own: modules.py imports it.
"""
from __future__ import annotations

import json
import re
import subprocess
from collections.abc import Collection
from pathlib import Path

from translator.csource import clangast

_TARGET = ["--target=mipsel-linux-gnu", "-fsigned-char", "-nostdinc", "-w"]
_TOKEN = re.compile(
    r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'"
    r"|[A-Za-z_$][\w$]*|0[xX][0-9A-Fa-f]+\w*|\.?\d(?:[eE][+-]|[\w.])*|\s+|::|->|&&|\|\||[-+*/%&|^=!<>]=|<<|>>|\+\+|--|.", re.S)
_WORD = re.compile(r"[A-Za-z_$][\w$]*\Z")
_SCALARS = {"float", "int", "unsigned", "short", "char", "long", "bool", "signed", "double"}


class NotC(Exception):
    """The source uses more of C++ than this converts."""


def lex(text: str) -> list[str]:
    """The tokens of TEXT, blanks and comments among them."""
    return _TOKEN.findall(text)


def code(tokens: list[str], at: int, step: int = 1) -> int:
    """The next token at or after `at` (before it with step -1) that is code; len or -1 past the end."""
    while 0 <= at < len(tokens) and (tokens[at].isspace() or tokens[at].startswith(("/*", "//"))):
        at += step
    return at


def close(tokens: list[str], at: int) -> int:
    """The index of the bracket that closes the one at `at`."""
    pairs = {"(": ")", "{": "}", "[": "]"}
    want, depth = pairs[tokens[at]], 0
    for i in range(at, len(tokens)):
        if tokens[i] == tokens[at]:
            depth += 1
        elif tokens[i] == want:
            depth -= 1
            if not depth:
                return i
    raise NotC("a bracket with no end")


def split_commas(tokens: list[str]) -> list[list[str]]:
    """The tokens between the commas that are in no bracket."""
    out, depth = [[]], 0
    for t in tokens:
        if t in "([{" and len(t) == 1:
            depth += 1
        elif t in ")]}" and len(t) == 1:
            depth -= 1
        if t == "," and not depth:
            out.append([])
        else:
            out[-1].append(t)
    return out


def linkage(text: str) -> str:
    """extern "C" blocks and declarations: C's own linkage."""
    tokens = lex(text)
    i = 0
    while i < len(tokens):
        if tokens[i] == "extern":
            q = code(tokens, i + 1)
            if q < len(tokens) and tokens[q] == '"C"':
                b = code(tokens, q + 1)
                tokens[q] = ""
                if b < len(tokens) and tokens[b] == "{":
                    end = close(tokens, b)
                    tokens[i] = tokens[b] = tokens[end] = ""
        i += 1
    return "".join(tokens)


def overloaded(text: str) -> bool:
    """Whether one name has two definitions at file scope."""
    tokens = lex(text)
    names = [tokens[n] for n, _s, _e, body in functions(tokens) if body >= 0]
    return len(set(names)) != len(names)


def instantiate(text: str, path: Path) -> str:
    """Each function template as the functions Clang instantiates from it, and each of the functions
    that share one name, called by names of their own."""
    if not re.search(r"\btemplate\b", text) and not overloaded(text):
        return text
    data = text.encode()
    path.write_bytes(data)  # Clang's offsets are of these bytes
    run = subprocess.run([clangast.clang_binary(), *_TARGET, "-x", "c++", "-std=gnu++98", "-fsyntax-only", "-Xclang", "-ast-dump=json",
                          str(path)], capture_output=True, text=True)
    # An extern object of an unnamed type has no linkage in C++98: the console's compiler took it.
    errors = [e for e in re.findall(r"error: (.*)", run.stderr) if "is used but not defined in this translation unit" not in e]
    if run.returncode and (errors or not run.stdout):
        raise NotC("Clang refuses the C++: " + first_error(run.stderr))
    tree = json.loads(run.stdout)
    names: dict[str, str] = {}              # an instantiation's id -> its name in C
    edits: list[tuple[int, int, str]] = []
    top = tree.get("inner", ())
    templates = []
    for node in top:
        if node.get("kind") != "FunctionTemplateDecl":
            continue
        inner = node.get("inner", ())
        params = [p.get("name") for p in inner if p.get("kind") == "TemplateTypeParmDecl"]
        if any(p.get("kind") == "NonTypeTemplateParmDecl" for p in inner) or not params:
            raise NotC("a template on a value")
        bodies = [f for f in inner if f.get("kind") == "FunctionDecl"]
        made = [f for f in bodies[1:] if any(c.get("kind") == "CompoundStmt" for c in f.get("inner", ()))]
        templates.append((node, params, bodies[0], made))
    # A name each: the first of a name keeps it.
    versions: dict[str, dict[str, list[dict]]] = {}
    for node in top:
        found = ([node] if node.get("kind") == "FunctionDecl" and node.get("name") and not node.get("isImplicit") else
                 next((made for n, _p, _b, made in templates if n is node), []))
        for f in found:
            versions.setdefault(f["name"], {}).setdefault(f["type"]["qualType"] + str(node.get("kind")), []).append(f)
    renamed: list[dict] = []
    for name, kinds in versions.items():
        for index, nodes in enumerate(kinds.values()):
            for f in nodes:
                names[f["id"]] = f"{name}_{index + 1}" if index else name
                renamed += [f] if index else []

    def calls(node: dict, out: dict[int, tuple[int, str]]) -> dict[int, tuple[int, str]]:
        """Where NODE names one of these functions: offset -> (length with its arguments, name)."""
        if node.get("kind") == "DeclRefExpr" and (node.get("referencedDecl") or {}).get("id") in names:
            new, at, end = names[node["referencedDecl"]["id"]], node["range"]["begin"], node["range"]["end"]
            if "offset" in at:
                out[at["offset"]] = (end.get("offset", at["offset"]) + end.get("tokLen", at["tokLen"]) - at["offset"], new)
            elif new != node["referencedDecl"].get("name"):
                raise NotC("such a function called in a macro")
        for child in node.get("inner", ()):
            calls(child, out)
        return out

    for node, params, pattern, made in templates:
        begin, end = node["range"]["begin"]["offset"], node["range"]["end"]["offset"] + node["range"]["end"]["tokLen"]
        start = pattern["range"]["begin"]["offset"]
        copies = []
        for f in made:
            types = [a["type"]["qualType"] for a in f.get("inner", ()) if a.get("kind") == "TemplateArgument" and "type" in a]
            if len(types) != len(params):
                raise NotC("a template argument that is no type")
            inside, body, at = calls(f, {}), [], start
            while at < end:
                if at in inside:
                    body.append(inside[at][1])
                    at += inside[at][0]
                    continue
                t = lex(data[at:end].decode())[0]
                body.append(types[params.index(t)] if t in params else names[f["id"]] if at == pattern["loc"].get("offset") else t)
                at += len(t.encode())
            copies.append("".join(body))
        edits.append((begin, end, "\n\n".join(copies)))
    for f in renamed:
        if any(f in made for _n, _p, _b, made in templates):
            continue
        if "offset" not in f["loc"]:
            raise NotC("a function named in a macro")
        edits.append((f["loc"]["offset"], f["loc"]["offset"] + f["loc"]["tokLen"], names[f["id"]]))
    for node in top:
        if node.get("kind") != "FunctionTemplateDecl":
            edits += [(at, at + length, new) for at, (length, new) in calls(node, {}).items()]
    for begin, end, new in sorted(set(edits), reverse=True):
        data = data[:begin] + new.encode() + data[end:]
    return data.decode()


def empty_special_members(text: str) -> str:
    """Constructors and destructors with nothing in them, taken out of their records."""
    tokens = lex(text)
    for i, t in enumerate(tokens):
        if t not in ("struct", "class"):
            continue
        n = code(tokens, i + 1)
        b = code(tokens, n + 1)
        if b >= len(tokens) or tokens[b] != "{" or not _WORD.match(tokens[n]):
            continue
        name, end, k = tokens[n], close(tokens, b), b + 1
        removed = False
        while k < end:
            tilde = tokens[k] == "~"
            w = code(tokens, k + 1) if tilde else k
            if tokens[w] == name:
                p = code(tokens, w + 1)
                if p < end and tokens[p] == "(":
                    q = close(tokens, p)
                    o = code(tokens, q + 1)
                    if not tilde and "".join(tokens[p + 1:q]).strip() not in ("", "void"):
                        k = close(tokens, o) + 1 if tokens[o] == "{" else o   # member_functions
                        continue
                    if tokens[o] != "{" or "".join(tokens[o + 1:close(tokens, o)]).strip():
                        raise NotC("a constructor or destructor that does something")
                    last = close(tokens, o)
                    tokens[k:last + 1] = [""] * (last + 1 - k)
                    removed = True
            k += 1
        if removed and not "".join(tokens[b + 1:end]).strip():
            tokens[b] = "{ char openrac_empty;"       # C++ gives an empty record one byte
        if t == "class":
            raise NotC("class")
    return "".join(tokens)


_CODES = {"int": "i", "float": "f", "char": "c", "short": "s", "long": "l", "bool": "b", "double": "d", "void": "v"}


def _mangled_type(words: list[str]) -> str | None:
    """A parameter's type in a linker name: `const VEC3 *position` is PC4VEC3. None for one this does not know."""
    constant, unsigned, base, k = "", "", "", 0
    while k < len(words) and _WORD.match(words[k]) and not base:
        if words[k] == "const":
            constant = "C"
        elif words[k] == "unsigned":
            unsigned = "U"
        elif words[k] not in ("struct", "union", "enum"):
            base = _CODES.get(words[k]) or f"{len(words[k])}{words[k]}"
        k += 1
    pointers = "".join({"*": "P", "&": "R"}.get(w, "") for w in words[k:])
    plain = all(w in "*&" or _WORD.match(w) and w != "const" for w in words[k:])
    return pointers[::-1] + constant + unsigned + base if base and plain else None


def _mangled(name: str, params: list[list[str]]) -> str | None:
    """A function's name in the program, as GCC 2.95 writes it: its own, then what it takes. A type that is no plain
    number and was there before is T with its place, or N with how often and its place."""
    kinds = [_mangled_type(words_of(p)) for p in params] or ["v"]
    if None in kinds:
        return None
    out, k = f"{name}__F", 0
    while k < len(kinds):
        first = kinds.index(kinds[k])
        if first == k or kinds[k].lstrip("U") in _CODES.values():
            out, k = out + kinds[k], k + 1
            continue
        times = 1
        while k + times < len(kinds) and kinds[k + times] == kinds[k]:
            times += 1
        out, k = out + (f"T{first}" if times == 1 else f"N{times}{first}"), k + times
    return out


def linker_names(text: str, symbols: Collection[str]) -> str:
    """The functions of SYMBOLS, the program's, that the source declares as C++: by their names there. A program can
    have two of one name that take different things."""
    tokens = lex(text)
    found: dict[str, str] = {}
    for name, start, end, body in functions(tokens):
        head = _head(tokens, name)
        if body >= 0 or "static" in head or '"C"' in head or tokens[code(tokens, end + 1)] == "__asm__":
            continue
        inside = tokens[start + 1:end]
        whole = _mangled(tokens[name], split_commas(inside) if words_of(inside) not in ([], ["void"]) else [])
        if whole in symbols and found.setdefault(tokens[name], whole) != whole:
            raise NotC("two functions of one name")
    return "".join(found.get(t, t) if t in found and tokens[code(tokens, i - 1, -1)] not in (".", "->") else t
                   for i, t in enumerate(tokens))


def bases(text: str) -> str:
    """`struct Vec4 : Vec3 { float w; };`: the fields of the base in front, as a record with no name. Where the
    game hands on a pointer to such a record as one to its base, C has an address like any other."""
    tokens = lex(text)
    bodies: dict[str, str] = {}
    for i, t in enumerate(tokens):
        if t != "struct":
            continue
        n = code(tokens, i + 1)
        b = code(tokens, n + 1)
        if b < len(tokens) and tokens[b] == ":":
            base = code(tokens, b + 1)
            brace = code(tokens, base + 1)
            if tokens[base] not in bodies or tokens[brace] != "{":
                raise NotC("a base that is not a record above")
            tokens[brace] = "{ struct {" + bodies[tokens[base]] + "};"
            tokens[b:brace] = [""] * (brace - b)
            b = brace
        if b < len(tokens) and tokens[b].startswith("{") and _WORD.match(tokens[n]):
            opening = tokens[b]
            tokens[b] = "{"
            bodies[tokens[n]] = opening[1:] + "".join(tokens[b + 1:close(tokens, b)])
            tokens[b] = opening
    return "".join(tokens)


def words_of(param: list[str]) -> list[str]:
    """The tokens of a parameter that say something."""
    return [t for t in param if t.strip() and not t.startswith(("/*", "//"))]


def arguments(tokens: list[str], at: int) -> tuple[int, list[list[str]]]:
    """The closing parenthesis of the list that opens at `at`, and what stands between its commas."""
    end = close(tokens, at)
    inside = tokens[at + 1:end]
    return end, split_commas(inside) if "".join(inside).strip() else []


def rewrite(text: str, find) -> str:
    """TEXT with every piece that FIND gives written anew: it looks through the tokens from an index on and gives
    where a piece starts, where it ends and what to write, or None when there is no more. The text is read again
    after each, so that a call inside another's arguments is found too."""
    tokens, at = lex(text), 0
    while (piece := find(tokens, at)) is not None:
        at, end, new = piece
        tokens[at:end] = lex(new)
        at += 1
    return "".join(tokens)


def default_arguments(text: str) -> str:
    """`void Play(int animation, float start = 0.0f)`: a call that leaves the argument out gets it."""
    tokens = lex(text)
    given: dict[str, list[str | None]] = {}
    for name, start, end, _body in functions(tokens):
        params = split_commas(tokens[start + 1:end])
        if any("=" in p for p in params):
            given[tokens[name]] = ["".join(p[p.index("=") + 1:]).strip() if "=" in p else None for p in params]
            kept = ",".join("".join(p[:p.index("=")]).rstrip() if "=" in p else "".join(p) for p in params)
            tokens[start + 1:end] = [kept] + [""] * (end - start - 2)
    if not given:
        return text
    text = "".join(tokens)

    def short_call(tokens: list[str], at: int):
        heads = {name for name, *_rest in functions(tokens)}
        for i in range(at, len(tokens)):
            p = code(tokens, i + 1)
            if tokens[i] in given and i not in heads and p < len(tokens) and tokens[p] == "(":
                end, args = arguments(tokens, p)
                more = given[tokens[i]][len(args):]
                if None in more:
                    raise NotC("a call with too few arguments")
                if more:
                    return i, end + 1, f"{''.join(tokens[i:end])}{', ' if args else ''}{', '.join(more)})"
        return None

    return rewrite(text, short_call)


_THIS = "openrac_this"


def _members(tokens: list[str], begin: int, end: int) -> tuple[set[str], list[tuple[int, int, int, int]]]:
    """The fields of the record whose braces are at BEGIN and END, and its functions: where each starts, its name,
    its open parenthesis and its body."""
    fields: set[str] = set()
    found = []
    k = code(tokens, begin + 1)
    while k < end:
        start, name = k, -1
        while tokens[k] != ";":
            if tokens[k] == "(" and name < 0:
                name = code(tokens, k - 1, -1)
            if tokens[k] == "{" and name >= 0:
                break
            fields |= {tokens[k]} if _WORD.match(tokens[k]) and tokens[code(tokens, k + 1)] in (";", ",", "[", ":", ")") else set()
            k += 1
        if tokens[k] == "{":
            found.append((start, name, code(tokens, name + 1), k))
            k = close(tokens, k)
        k = code(tokens, k + 1)
    return fields, found


def _as_function(tokens: list[str], record: str, member: tuple[int, int, int, int], names: set[str],
                 fields: set[str]) -> tuple[str, str]:
    """A member function of RECORD as a declaration and a definition that take the record first; it is taken out of
    TOKENS. NAMES: the record's functions."""
    start, name, p, body = member
    closed, params = arguments(tokens, p)
    result = "".join(tokens[start:name]).strip()
    if tokens[name] == record:
        result = "void"
        if tokens[code(tokens, closed + 1)] != "{":
            raise NotC("a constructor that initializes")
    own = {words_of(x)[-1] for x in params}
    last = close(tokens, body)
    for k in range(body, last):
        before = tokens[code(tokens, k - 1, -1)]
        if before in (".", "->") or tokens[k] in own:
            continue
        if tokens[k] == "this":
            tokens[k] = _THIS
        elif tokens[k] in fields or tokens[k] in names and tokens[code(tokens, k + 1)] == "(":
            tokens[k] = f"{_THIS}->{tokens[k]}"
    given = ", ".join([f"{record} *{_THIS}", *("".join(x).strip() for x in params)])
    head = f"static __inline__ {result} {record}__{tokens[name]}({given})"
    text = "".join(tokens[body:last + 1])
    tokens[start:last + 1] = [""] * (last + 1 - start)
    return head + ";", f"{head} {text}"


def member_functions(text: str) -> str:
    """The functions of a record as functions that take the record first, a constructor with arguments among
    them; what they call `value` is the record's `value`."""
    tokens = lex(text)
    of_record: dict[str, str] = {}           # a member function's name -> its record
    for i, token in enumerate(tokens):
        n = code(tokens, i + 1)
        b = code(tokens, n + 1)
        # (An opening brace can have a base's fields behind it: bases.)
        if token != "struct" or b >= len(tokens) or not tokens[b].startswith("{") or not _WORD.match(tokens[n]):
            continue
        record, opening, tokens[b] = tokens[n], tokens[b], "{"
        end = close(tokens, b)
        fields, found = _members(tokens, b, end)
        names = {tokens[name] for _start, name, _p, _body in found}
        if names & of_record.keys():
            raise NotC("two records with a function of one name")
        of_record.update(dict.fromkeys(names, record))
        written = [_as_function(tokens, record, member, names, fields) for member in found]
        tokens[b] = opening
        semi = code(tokens, end + 1)
        if written and tokens[semi] != ";":
            raise NotC("a record with functions and a variable")
        if written:
            tokens[semi] = ";\n" + "\n".join([head for head, _ in written] + [body for _, body in written])
    return rewrite("".join(tokens), _member_call(of_record)) if of_record else text


def _member_call(of_record: dict[str, str]):
    """For rewrite: the next call of a record's function, `table->At(i)`, or of its constructor,
    `Range distance(50.0f);`."""
    def find(tokens: list[str], at: int):
        for i in range(at, len(tokens)):
            n = code(tokens, i + 1)
            p = code(tokens, n + 1)
            if p >= len(tokens) or tokens[p] != "(":
                continue
            if of_record.get(tokens[i]) == tokens[i] and _WORD.match(tokens[n]):
                return i, p + 1, f"{tokens[i]} {tokens[n]}; {tokens[i]}__{tokens[i]}(&{tokens[n]}, "
            if tokens[i] in (".", "->") and tokens[n] in of_record:
                start = _operand(tokens, i)
                record = ("&" if tokens[i] == "." else "") + "".join(tokens[start:i])
                comma = ", " if arguments(tokens, p)[1] else ""
                return start, p + 1, f"{of_record[tokens[n]]}__{tokens[n]}({record}{comma}"
        return None

    return find


def _operand(tokens: list[str], at: int) -> int:
    """Where the operand of the `.` or `->` at AT starts: `table`, `group->members[i]`, `f(x)->next`."""
    k = code(tokens, at - 1, -1)
    while True:
        while tokens[k] in (")", "]"):
            closing, opening, depth = tokens[k], {")": "(", "]": "["}[tokens[k]], 1
            while depth:
                k -= 1
                depth += (tokens[k] == closing) - (tokens[k] == opening)
            before = code(tokens, k - 1, -1)
            if not _WORD.match(tokens[before]) and tokens[before] not in (")", "]"):
                return k                     # `(a + b)->next`
            k = before
        before = code(tokens, k - 1, -1)
        if tokens[before] not in (".", "->"):
            return k
        k = code(tokens, before - 1, -1)


def functions(tokens: list[str]) -> list[tuple[int, int, int, int]]:
    """File-scope functions: (name, open parenthesis, close parenthesis, open brace or -1)."""
    out, i, depth = [], 0, 0
    while i < len(tokens):
        t = tokens[i]
        if t in ("{",):
            i = close(tokens, i) + 1
            continue
        if t == "(" and not depth:
            n = code(tokens, i - 1, -1)
            e = close(tokens, i)
            after = code(tokens, e + 1)
            if n >= 0 and _WORD.match(tokens[n]) and after < len(tokens) and tokens[after] in ("{", ";", "__asm__"):
                body = after if tokens[after] == "{" else -1
                out.append((n, i, e, body))
                i = close(tokens, body) + 1 if body >= 0 else after
                continue
            i = e + 1
            continue
        i += 1
    return out


_WRITES = re.compile(r"(?:->\s*\w+(?:\s*\[[^\]]*\])*|\]|\*\s*\w+)\s*(?:[-+*/|&^]?=(?!=)|\+\+|--)")


def result_references(text: str) -> str:
    """`float &TimeStep()`: a pointer, which every call goes through."""
    tokens = lex(text)
    names = set()
    for name, _start, _end, body in functions(tokens):
        k = code(tokens, name - 1, -1)
        if k < 0 or tokens[k] != "&" or "const" in _head(tokens, k):
            continue
        names.add(tokens[name])
        tokens[k] = "*"
        for i in range(body, close(tokens, body)) if body >= 0 else ():
            if tokens[i] == "return":
                semi = next(j for j in range(i, len(tokens)) if tokens[j] == ";")
                tokens[i], tokens[semi] = "return &(", ");"
    if not names:
        return text

    def call(tokens: list[str], at: int):
        heads = {name for name, *_rest in functions(tokens)}
        for i in range(at, len(tokens)):
            p = code(tokens, i + 1)
            if tokens[i] in names and i not in heads and p < len(tokens) and tokens[p] == "(" and (
                    tokens[code(tokens, i - 1, -1)] != "*" or tokens[code(tokens, code(tokens, i - 1, -1) - 1, -1)] != "("):
                end = close(tokens, p)
                return i, end + 1, f"(*{''.join(tokens[i:end + 1])})"
        return None

    return rewrite("".join(tokens), call)


def _head(tokens: list[str], at: int) -> list[str]:
    """What stands before AT in its declaration."""
    j = at
    while j >= 0 and tokens[j] not in (";", "}", ")"):
        j -= 1
    return tokens[j + 1:at]


def local_references(text: str) -> str:
    """`float &speed = slot->speed;`: a pointer, up to the end of its block."""
    tokens = lex(text)
    blocks: list[int] = []
    for i, t in enumerate(tokens):
        if t == "{":
            blocks.append(i)
        elif t == "}":
            blocks.pop()
        if t != "&" or not blocks:
            continue
        name = code(tokens, i + 1)
        equals = code(tokens, name + 1)
        type_at = code(tokens, i - 1, -1)
        before = code(tokens, type_at - 1, -1)
        if tokens[before] == "const":
            before = code(tokens, before - 1, -1)
        # (The one before can be a reference too, and end in ");" by now.)
        starts = tokens[before].endswith((";", "{", "}"))
        if tokens[equals] != "=" or not starts or not _WORD.match(tokens[type_at]):
            continue
        semi = next(k for k in range(equals, len(tokens)) if tokens[k] == ";")
        for k in range(semi, close(tokens, blocks[-1])):
            if tokens[k] == tokens[name] and tokens[code(tokens, k - 1, -1)] not in (".", "->"):
                tokens[k] = f"(*{tokens[k]})"
        tokens[i], tokens[equals], tokens[semi] = "*", "= &(", ");"
    return "".join(tokens)


def _scalars(tokens: list[str]) -> set[str]:
    """The names of scalar types: C's own, and those that a typedef makes of them."""
    out = set(_SCALARS)
    for i, t in enumerate(tokens):
        if t == "typedef":
            words = words_of(tokens[i + 1:next(k for k in range(i, len(tokens)) if tokens[k] in (";", "{"))])
            if words and all(w in out for w in words[:-1]):
                out.add(words[-1])
    return out


def _is_value(arg: str) -> bool:
    """Whether an argument is no place in memory: a number, a sum, what a cast or a call gives."""
    return bool(not re.search(r"[\w\])]\Z", arg) or re.match(r"[-!~\d]|\(\s*\w+\s*\)\s*[\w(]", arg)
                or re.search(r"\w\s*\([^()]*\)\Z", arg))


def _values_only(tokens: list[str], name: str, param: int) -> bool:
    """Whether every call of NAME gives a value for a parameter: nothing that the function writes is it."""
    heads = {n for n, *_rest in functions(tokens)}
    calls = [arguments(tokens, code(tokens, i + 1))[1] for i, t in enumerate(tokens)
             if t == name and i not in heads and tokens[code(tokens, i + 1)] == "("]
    return bool(calls) and all(param < len(args) and _is_value("".join(args[param]).strip()) for args in calls)


def references(text: str) -> str:
    """Reference parameters: a pointer, or the value itself for a scalar that is only read, and for one that every
    call gives a value for."""
    tokens = lex(text)
    scalars, before = _scalars(tokens), list(tokens)
    by_name: dict[str, list] = {}
    for name, start, end, body in functions(tokens):
        params = split_commas(tokens[start + 1:end])
        plan = []
        for param in params:
            words = [t for t in param if t.strip() and not t.startswith("/*")]
            if "&" not in words:
                plan.append(None)
                continue
            at = words.index("&")
            if words.count("&") > 1 or (at != len(words) - 2 and at != len(words) - 1):
                raise NotC("a reference of another form")
            kinds = [w for w in words[:at] if w != "const"]
            text_of_body = "".join(tokens[body:close(tokens, body) + 1]) if body >= 0 else ""
            value = "const" in words[:at] and all(w in scalars for w in kinds) and body >= 0 and (
                not _WRITES.search(text_of_body) or _values_only(before, tokens[name], len(plan)))
            plan.append(("value" if value else "pointer", words[-1] if at == len(words) - 2 else ""))
        previous = by_name.get(tokens[name])
        shape = [p and p[0] for p in plan]
        if previous is not None and previous != shape:
            if any(shape) or any(previous):
                raise NotC("one name with and without references")
        by_name[tokens[name]] = shape
        # The declaration and, in a definition, what the body says.
        new = []
        for param, what in zip(params, plan):
            if what is not None:
                param = [("*" if what[0] == "pointer" else " ") if t == "&" else
                         "" if t == "const" and what[0] == "value" else t for t in param]
            new.append("".join(param))
        inside = {w[1] for w in plan if w is not None and w[0] == "pointer" and w[1]}
        if body >= 0 and inside:
            last = close(tokens, body)
            for k in range(body, last):
                if tokens[k] in inside and tokens[code(tokens, k - 1, -1)] not in (".", "->"):
                    tokens[k] = f"(*{tokens[k]})"
        tokens[start + 1:end] = [",".join(new)] + [""] * (end - start - 2) if end - start > 1 else []
        # A result by reference to something constant is that value.
        k = code(tokens, name - 1, -1)
        if k >= 0 and tokens[k] == "&":
            tokens[k] = " "                  # (result_references took the others)
    shapes = {n: s for n, s in by_name.items() if "pointer" in s}
    if shapes:
        tokens = lex("".join(tokens))
        heads = {n for n, _s, _e, _b in functions(tokens)}
        for i in range(len(tokens) - 1, -1, -1):
            if tokens[i] not in shapes or i in heads:
                continue
            p = code(tokens, i + 1)
            if p >= len(tokens) or tokens[p] != "(":
                raise NotC("the address of a function with a reference parameter")
            e = close(tokens, p)
            args = split_commas(tokens[p + 1:e])
            for k, kind in enumerate(shapes[tokens[i]]):
                if kind == "pointer" and k < len(args):
                    arg = "".join(args[k]).strip()
                    if _is_value(arg):
                        raise NotC("a reference to a value")
                    args[k] = [f"&{arg}" if re.fullmatch(r"[\w.\->\[\]]+", arg) else f"&({arg})"]
            tokens[p + 1:e] = [",".join("".join(a) for a in args)]
    out = "".join(tokens)
    return re.sub(r"&\(\*(\w+)\)(?![\w.\[]|->)", r"\1", out)


def loop_variables(text: str) -> str:
    """`for (int i = 0; ...)`: the variable before the loop, in a block of their own."""
    tokens = lex(text)
    for i in range(len(tokens) - 1, -1, -1):
        if tokens[i] != "for":
            continue
        p = code(tokens, i + 1)
        first = code(tokens, p + 1)
        if tokens[first] not in ("int", "unsigned", "float", "const", "char", "short") and not (
                _WORD.match(tokens[first]) and _WORD.match(tokens[code(tokens, first + 1)])):
            continue
        end = close(tokens, p)
        semi = next(k for k in range(first, end) if tokens[k] == ";")
        declaration = "".join(tokens[first:semi + 1])
        last = code(tokens, end + 1)
        if tokens[last] == "{":
            last = close(tokens, last)
        elif tokens[last] in ("for", "if", "while", "do", "switch"):
            raise NotC("a loop variable before a statement without braces")
        else:
            while tokens[last] != ";":
                last = close(tokens, last) + 1 if tokens[last] in "({[" else last + 1
        tokens[first:semi] = [""] * (semi - first)
        tokens[last] += " }"
        tokens[i] = "{ " + declaration + " for"
        tokens = lex("".join(tokens))
    return "".join(tokens)


def tags(text: str) -> str:
    """A tag is a type's name in C++: a typedef for each."""
    bare = "".join(t for t in lex(text) if not t.startswith(("/*", "//", '"')))
    lines = []
    for word, name in dict.fromkeys(re.findall(r"\b(struct|union)\s+([A-Za-z_]\w*)", bare)):
        lines.append(f"typedef {word} {name} {name};")
    out = text
    for name in dict.fromkeys(re.findall(r"\benum\s+([A-Za-z_]\w*)\s*\{", bare)):
        out = re.sub(rf"(\benum\s+{name}\s*\{{[^}}]*\}}\s*;)", rf"\1\ntypedef enum {name} {name};", out, count=1)
    if not lines:
        return out
    # Behind the comment that heads the file.
    head = re.match(r"(?:\s*/\*.*?\*/)*", out, re.S).end()
    return out[:head] + "\n" + "\n".join(lines) + "\n" + out[head:]


def simple(text: str) -> str:
    """bool and its two values, casts written as calls, // comments, `inline` (in C++ no other file
    sees such a function; in GNU C89 it would be one of the program's)."""
    tokens = lex(text)
    depth = 0
    for i, t in enumerate(tokens):
        depth += (t == "{") - (t == "}")
        if t in ("inline", "__inline__", "__inline") and not depth:
            k = code(tokens, i - 1, -1)
            m = code(tokens, i + 1)
            if (k < 0 or tokens[k] not in ("static", "extern")) and tokens[m] != "static":
                tokens[i] = "static " + t
        if t in ("bool", "true", "false"):
            tokens[i] = {"bool": "_Bool", "true": "1", "false": "0"}[t]
        elif t.startswith("//"):
            tokens[i] = "/*" + t[2:].replace("*/", "* /") + " */"
        elif t in ("static_cast", "reinterpret_cast", "const_cast", "template", "operator", "virtual", "throw", "try",
                   "class", "::", "this", "new", "delete", "namespace"):
            raise NotC(t)
        elif t in ("float", "int", "unsigned", "char", "short"):
            p = code(tokens, i + 1)
            before = tokens[code(tokens, i - 1, -1)] if code(tokens, i - 1, -1) >= 0 else ";"
            if p == i + 1 and p < len(tokens) and tokens[p] == "(" and before in ("=", "(", ",", "+", "-", "*", "/", "return",
                                                                                "<", ">", "?", ":", "&&", "||", "=="):
                q = code(tokens, p + 1)
                if tokens[q] != "*":
                    tokens[i] = f"({t})"
    return "".join(tokens)


def convert(text: str, scratch: Path, symbols: Collection[str] = ()) -> str:
    """The C++ TEXT as C; NotC with the reason when it uses more than this knows. SYMBOLS: the names of the program it
    is linked with."""
    text = linker_names(text, symbols)
    for step in (lambda t: instantiate(linkage(t), scratch), bases, default_arguments, empty_special_members, member_functions,
                 result_references, local_references, references, loop_variables, tags, simple):
        text = step(text)
    return text


def first_error(stderr: str) -> str:
    """What Clang says is wrong first."""
    found = re.search(r"error: (.*)", stderr)
    return found.group(1)[:120] if found else stderr[:120]
