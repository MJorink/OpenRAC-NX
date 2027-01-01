# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Check the decompilations' address view with python3 -m unittest discover -s port/trespasser/tests."""
import contextlib
import io
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock


sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.mips import asmext
from translator.csource import ctype
from translator.csource import decomp_view
from translator.csource import rac4_view
from translator import hostgen
from translator.catalogue import release
from translator.catalogue.program import Function, Program, Signature


class AddressView(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        kept = mock.patch.object(decomp_view, "KEPT", root / "kept")
        kept.start()
        self.addCleanup(kept.stop)
        self.source = root / "pin"
        self.out = root / "out"
        self.game = root / "game/hostgen.json"
        self.game.parent.mkdir()
        self.game.write_text(json.dumps({"game": "rac3", "sources": ["src/mp_core"], "includes": ["src", "."]}))
        self.exporter = self.write("tools/rename.py", 'raise SystemExit("unexpected export")\n')
        self.unit = self.write("src/mp_core/100000.c", "int start(void) { return 1; }\n")

    def write(self, rel, text):
        path = self.source / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def test_list_other_games_and_older_pins_need_no_export(self):
        listing = subprocess.check_output(
            [sys.executable, hostgen.__file__, "--list", "--game", self.game, "--source", self.source,
             "--out", self.out, "--jobs", "1"], text=True)
        self.assertIn("mp_core/100000.c", listing.splitlines())
        with decomp_view.address_view(self.source, "rac1") as view:
            self.assertEqual(view, self.source)
        self.exporter.unlink()
        with decomp_view.address_view(self.source, "rac3") as view:
            self.assertEqual(view, self.source)

    def name_files(self):
        """A checkout whose files have names: one in the table, one added since, one with no level."""
        self.write("config/file_names.tsv", "key\told_path\tnew_path\n"
                   "func_L01_0041BFE8\tsrc/levels/shared/L01_0041BFE8.c\tsrc/levels/shared/ui/hud_banks.c\n"
                   "func_00100020\tsrc/boot_elf/100020.c\tsrc/boot_elf/gone.c\n")
        self.write("src/levels/shared/ui/hud_banks.c", "/* localdecomp:start hud_banks */\nint hud_banks(void) { return 1; }\n")
        self.write("src/levels/shared/hero/hero_jump.c", 'INCLUDE_ASM("asm/levels", func_L39_00500000);\n')
        self.write("src/levels/shared/hero/hero_types.c", "typedef int HeroState;\n")

    def test_a_named_file_goes_by_its_address(self):
        self.name_files()
        self.assertEqual(decomp_view.address_paths(self.source), {
            "src/levels/shared/ui/hud_banks.c": "src/levels/shared/L01_0041BFE8.c",
            "src/levels/shared/hero/hero_jump.c": "src/levels/shared/L39_00500000.c"})
        # The build asks for the list before anything is exported, and gets the names it will write.
        cfg = {"game": "rac3", "sources": ["src/levels"], "skip": [], "place_levels": [39]}
        self.assertEqual(hostgen.units_of(self.source, cfg),
                         ["src/levels/shared/L39_00500000.c", "src/levels/shared/hero/hero_types.c"])

    def test_macros_use_the_names_headers_of_their_own_unit(self):
        """The exporter removes the includes but leaves replacement lists as written."""
        for part, address in (("main", "D_00112233"), ("us/main", "D_00112244")):
            self.write(f"include/names/{part}.h", f"#define slots {address}\n")
            self.write(f'src/{part}.c', f'#include "names/{part}.h"\n#define GET(i) slots[i]\n')
        self.exporter.write_text("""import sys
from pathlib import Path
for part in ("main", "us/main"):
    out = Path(sys.argv[2], f"src/{part}.c")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("#define GET(i) slots[i]\\n")
""")
        with decomp_view.address_view(self.source, "rac3") as view:
            self.assertEqual((view / "src/main.c").read_text(), "#define GET(i) D_00112233[i]\n")
            self.assertEqual((view / "src/us/main.c").read_text(), "#define GET(i) D_00112244[i]\n")

    def test_the_view_has_the_exported_names_at_the_addresses_paths(self):
        self.name_files()
        self.write("baserom/disc.bin", "disc")
        self.write(".git/config", "")
        self.exporter.write_text('''import sys
from pathlib import Path
out = Path(sys.argv[2], "src/levels/shared/ui/hud_banks.c")
out.parent.mkdir(parents=True)
out.write_text("int func_L01_0041BFE8(void) { return 1; }\\n")
''')
        with decomp_view.address_view(self.source, "rac3") as view:
            found = {p.relative_to(view).as_posix() for p in (view / "src").rglob("*.c")}
            self.assertEqual(found, {"src/mp_core/100000.c", "src/levels/shared/L01_0041BFE8.c",
                                     "src/levels/shared/L39_00500000.c", "src/levels/shared/hero/hero_types.c"})
            self.assertIn("func_L01_0041BFE8", (view / "src/levels/shared/L01_0041BFE8.c").read_text())
            self.assertEqual((view / "baserom/disc.bin").read_text(), "disc")
            self.assertFalse((view / ".git").exists())
        self.assertFalse(view.exists())
        self.assertEqual((self.source / "baserom/disc.bin").read_text(), "disc")
        self.assertIn("int hud_banks", (self.source / "src/levels/shared/ui/hud_banks.c").read_text())

    def test_rac2_gives_only_its_files_names(self):
        # Its table has no key of its own, and its names are C macros, which hostgen reads.
        self.exporter.unlink()
        self.write("config/file_names.tsv", "# Original source including release and address\tcurrent source\n"
                   "src/levels/shared/L00_00300618-g8.c\tsrc/levels/shared/level/load_level.c\n")
        self.write("src/levels/shared/level/load_level.c", "int LoadLevelData(void) { return 1; }\n")
        subprocess.run(["git", "init", "-q", str(self.source)], check=True)
        with decomp_view.address_view(self.source, "rac2") as view:
            self.assertEqual([p.name for p in (view / "src/levels").rglob("*.c")], ["L00_00300618-g8.c"])
            self.assertIn("LoadLevelData", (view / "src/levels/shared/L00_00300618-g8.c").read_text())
            # The tables made from it say its commit.
            found = subprocess.check_output(["git", "rev-parse", "--absolute-git-dir"], cwd=view, text=True).strip()
            self.assertEqual(Path(found).resolve(), (self.source / ".git").resolve())

    def test_sparse_export_precedes_release_and_overrides_in_workers(self):
        header = "include/structs/mp.h"
        symbols = "config/mp_core/symbol_addrs_resolved.txt"
        self.write(header, "extern int counter;\n")
        self.write(symbols, "counter = 0x00123450;\n")
        self.write("src/boot_elf/100000.c", "int start(void) { return 9; }\n")
        self.exporter.write_text('''import sys
from pathlib import Path
assert sys.argv[1] == "--address-view"
out = Path(sys.argv[2])
for path, text in {
    "src/mp_core/100000.c": 'int func_00100000(void) { return 1; }\\nINCLUDE_ASM("x", func_00100010);\\n',
    "include/structs/mp.h": 'extern int D_00123450_00100000;\\n',
    "config/mp_core/symbol_addrs_resolved.txt": 'D_00123450 = 0x00123450;\\n',
}.items():
    (out / path).parent.mkdir(parents=True, exist_ok=True)
    (out / path).write_text(text)
''')
        cfg = json.loads(self.game.read_text())
        cfg.update(symbols=[symbols], groups=[], names={})
        args = SimpleNamespace(game=self.game, jobs=2)
        replacements = {"overrides": {"func_00100080": "int func_00100080(void) { return 2; }"},
                        "candidates": {"func_00100010": "void func_00100010(void) {}"},
                        "aliases": {}, "long_long_128": set()}
        us = release.Release({"units": {"src/mp_core/100000.c": {"func_00100000": "func_00100080"}}})
        with mock.patch.object(hostgen, "RELEASE", us), decomp_view.address_view(self.source, "rac3") as view:
            used, overridden = hostgen.prepare_sources(args, cfg, view, self.out, replacements)
            program = hostgen.new_program(cfg, view, view != self.source)
        self.assertEqual(used, {"func_00100010"})
        self.assertEqual(overridden, {"func_00100080"})
        self.assertTrue(program.address_view)
        self.assertEqual(program.symbols["D_00123450"], 0x00123450)
        self.assertIn("D_00123450_00100000", (self.out / header).read_text())
        self.assertIn("return 2;", (self.out / "src/mp_core/100000.c").read_text())
        self.assertIn("int start", (self.out / "src/boot_elf/100000.c").read_text())
        self.assertIn("int start", self.unit.read_text())
        self.assertFalse(view.exists())

    def test_the_exporter_runs_again_only_when_a_file_changed(self):
        ran = []
        real = decomp_view._export_names
        self.exporter.write_text("import pathlib, sys\npathlib.Path(sys.argv[-1]).mkdir(exist_ok=True)\n")
        with mock.patch.object(decomp_view, "_export_names", side_effect=lambda *a: ran.append(1) or real(*a)):
            for change in (None, None, "tools/names.py", None):
                if change is not None:
                    self.write(change, "# other\n")
                with decomp_view.address_view(self.source, "rac3"):
                    pass
        self.assertEqual(len(ran), 2)

    def test_digest_tracks_the_exporter_even_without_the_checkout_as_an_include(self):
        cfg = {"game": "rac3", "sources": ["src"], "includes": ["include"], "symbols": []}
        for rel in ("config/names.tsv", "config/file_names.tsv", "config/mp_core/divs_nops.txt", "tools/rename.py", "tools/symbols.py"):
            with self.subTest(path=rel):
                before = hostgen.inputs_digest(self.source, self.game, cfg, [])
                self.write(rel, "changed")
                self.assertNotEqual(hostgen.inputs_digest(self.source, self.game, cfg, []), before)


class DeadlockedView(unittest.TestCase):
    """rac4-decomp's frontbin is level 99 of the view, beside its level programs."""

    def test_a_vector_passed_on_stays_one(self):
        given = {
            "L00_005E85D0.c": ("extern void func_L00_005E8490(s32 moby, s32 attacker, s32 hit_flags, s32 position, u128 v);\n"
                               "void func_L00_005E85D0(s32 moby, s32 a1, s32 a2, s32 position)\n"
                               "    func_L00_005E8490(moby, a1, a2, position, record);\n",
                               ("void func_L00_005E85D0(s32 moby, s32 a1, s32 a2, u128 position, f32 amount)",
                                "s32 hit_flags, u128 position, u128 v, f32 amount);",
                                "(moby, a1, a2, position, record, amount);")),
            "L01_00468F08.c": ('#include "common.h"\n\nextern void func_L00_0061E448(f32, f32);\n'
                               "void func_L01_00468F08(f32 yaw) {\n    func_L00_0061E448(0.16666667f, yaw);\n}\n",
                               ("void func_L01_00468F08(void *moby, u128 goal, f32 yaw)",
                                "func_L01_005AB208(moby, goal, 0.16666667f, yaw);", "typedef int u128"))}
        for name, (text, parts) in given.items():
            changed = rac4_view.corrected("src/overlays/shared/" + name, text)
            for part in parts:
                self.assertIn(part, changed)

    def test_frontbin_is_level_99(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp)
            files = {
                "src/overlays/l01_dreadzone_station/L01_004C9000.c": "void func_004C9000(void) {}\n",
                "src/overlays/shared/L00_00500000.c": "void func_L00_00500000(void) {}\n",
                "src/frontbin/FB_00437C30.c": "void func_FB_00437C30(void) {}\n",
                "config/us/functions.tsv": "# name\nfunc_00401000\tmain\t0x10\tab\t0\t2\t00:00501000,01:00511000\n"
                                           "func_L00_00500000\tshared\t0x20\tcd\t0\t1\t00:00500000\n",
                "config/us/frontend_pairs.tsv": "func_FB_00400D80\tfunc_00401000\nfunc_FB_00402000\tfunc_00402280\n",
                "config/us/inventory.tsv": "main\t.text\t0x401000\t0x10\tfunction\nmain\t.text\t0x402280\t0x18\tfunction\n"
                                           "frontbin\t.text\t0x400D80\t0x10\tfunction\n"
                                           "frontbin\t.text\t0x402000\t0x18\tfunction\n"
                                           "frontbin\t.text\t0x437C30\t0x30\tfunction\n",
            }
            for rel, text in files.items():
                path = source / rel
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text)
            self.assertTrue(rac4_view.is_rac4(source))
            self.assertEqual(rac4_view.paths(source), {
                "src/overlays/l01_dreadzone_station/L01_004C9000.c": "src/levels/01_dreadzone_station/L01_004C9000.c",
                "src/overlays/shared/L00_00500000.c": "src/levels/shared/L00_00500000.c",
                "src/frontbin/FB_00437C30.c": "src/levels/99_front_end/L99_00437C30.c"})
            rows = {line.split("\t")[0]: line.split("\t")[-1]
                    for line in rac4_view.catalogue(source).splitlines() if not line.startswith("#")}
            self.assertEqual(rows, {"func_00401000": "99:00400D80,00:00501000,01:00511000",
                                    "func_L00_00500000": "00:00500000",
                                    "func_00402280": "99:00402000",
                                    "func_L99_00437C30": "99:00437C30"})
            self.assertEqual(rac4_view.executable(source).splitlines()[0], "func_00401000\t0x00401000\t0x10")


    def test_a_checkout_with_names_gives_the_view_of_its_addresses(self):
        """rac4_view.by_address: the paths and names the port's tables have, whatever the decompilation calls them now."""
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(rac4_view, "KEPT", Path(tmp) / "kept"):
            source = Path(tmp) / "pin"
            named = {
                "src/overlays/shared/hud/hud_draw.c": '#include "names/shared.h"\nvoid hud_draw(void) {}\n',
                "src/overlays/l01_dreadzone_station/boss.c": "void func_L01_004C9000(void) {}\n",
                "src/frontbin/frontend_run.c": '#include "names/frontbin.h"\nvoid frontend_run(void) { hud_draw(); }\n',
                "src/game/added_since.c": "void func_00300000(void) {}\n",
                "include/names/shared.h": "#define hud_draw func_L00_00500000\n",
                "include/bytematch_names.h": "#define func_L00_00500000 hud_draw\n",
                "config/names.tsv": "func_L00_00500000\thud_draw\nfunc_FB_00437C30\tfrontend_run\n",
                "config/file_names.tsv": "key\told_path\tnew_path\n"
                    "func_L00_00500000\tsrc/overlays/shared/L00_00500000.c\tsrc/overlays/shared/hud/hud_draw.c\n"
                    "func_L01_004C9000\tsrc/overlays/l01_dreadzone_station/L01_004C9000.c\tsrc/overlays/l01_dreadzone_station/boss.c\n"
                    "func_FB_00437C30\tsrc/frontbin/FB_00437C30.c\tsrc/frontbin/frontend_run.c\n"
                    "func_00100000\tsrc/core/00100000.c\tsrc/core/gone.c\n",
                "config/us/map.tsv": "func_L00_00500000\tsrc/overlays/shared/hud/hud_draw.c\tmatch\n",
                "config/us/frontend_pairs.tsv": "", "config/us/functions.tsv": "", "config/us/inventory.tsv": "",
                "baserom/disc.bin": "disc",
                # As the decompilation's own tool: the files as they are named now, their code by address.
                "tools/names.py": """import sys
from pathlib import Path
assert sys.argv[1] == "--address-view"
top, out = Path(__file__).resolve().parents[1], Path(sys.argv[2])
for path in (top / "src").rglob("*.c"):
    copy = out / path.relative_to(top)
    copy.parent.mkdir(parents=True, exist_ok=True)
    lines = [line for line in path.read_text().splitlines() if "names/" not in line]
    copy.write_text("\\n".join(lines).replace("hud_draw", "func_L00_00500000").replace("frontend_run", "func_FB_00437C30"))
""",
            }
            for rel, text in named.items():
                path = source / rel
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text)
            source = source.resolve()
            paths = {
                "src/overlays/shared/hud/hud_draw.c": "src/levels/shared/L00_00500000.c",
                "src/overlays/l01_dreadzone_station/boss.c": "src/levels/01_dreadzone_station/L01_004C9000.c",
                "src/frontbin/frontend_run.c": "src/levels/99_front_end/L99_00437C30.c"}
            self.assertEqual(decomp_view.address_paths(source), paths)
            self.assertEqual(rac4_view.spelled_now(source, "src/levels/99_front_end/L99_00437C30.c", "func_L99_00437C30"),
                             (source / "src/frontbin/frontend_run.c", "frontend_run"))
            with rac4_view.by_address(source) as plain:
                self.assertFalse(rac4_view.has_names(plain))
                with rac4_view.by_address(plain) as again:
                    self.assertEqual(again, plain)
                self.assertEqual((plain / "config/us/map.tsv").read_text(),
                                 "func_L00_00500000\tsrc/overlays/shared/L00_00500000.c\tmatch\n")
                self.assertFalse((plain / "include/names").exists() or (plain / "include/bytematch_names.h").exists())
                self.assertEqual((plain / "baserom/disc.bin").read_text(), "disc")
                self.assertTrue((plain / "src/game/added_since.c").is_file())
            with decomp_view.address_view(source, "rac4") as view:
                made = {path.relative_to(view).as_posix() for path in (view / "src").rglob("*.c")}
                self.assertEqual(made, {*paths.values(), "src/game/added_since.c"})
                self.assertIn("void func_L99_00437C30(void) { func_L00_00500000(); }",
                              (view / "src/levels/99_front_end/L99_00437C30.c").read_text())
            self.assertIn("hud_draw", (source / "src/overlays/shared/hud/hud_draw.c").read_text())
            # Written once; again when a file has changed, and the names of that moment are the ones read.
            with rac4_view.by_address(source) as again:
                self.assertEqual(again, plain)
            (source / "config/names.tsv").write_text("func_FB_00437C30\tfrontend_main_loop\n")
            with rac4_view.by_address(source) as again:
                self.assertNotEqual(again, plain)
            self.assertEqual(rac4_view.spelled_now(source, "src/levels/99_front_end/L99_00437C30.c", "func_L99_00437C30")[1],
                             "frontend_main_loop")

    def test_a_checkout_with_windows_line_ends_loses_its_names_too(self):
        """Git for Windows writes CRLF, where the decompilation's tool finds no header of names."""
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(rac4_view, "KEPT", Path(tmp) / "kept"):
            source = (Path(tmp) / "pin").resolve()
            for rel, text in {
                    "src/game/hero_run.c": '#include "names/game.h"\nvoid hero_run(void) {}\n',
                    "src/overlays/shared/L00_00500000.c": "void func_L00_00500000(void) {}\n",
                    "include/names/game.h": "#define hero_run func_00300000\n",
                    "config/names.tsv": "func_00300000\thero_run\n",
                    "config/file_names.tsv": "key\told_path\tnew_path\n"
                        "func_00300000\tsrc/game/00300000.c\tsrc/game/hero_run.c\n",
                    "config/us/map.tsv": "func_00300000\tsrc/game/hero_run.c\tmatch\n",
                    "config/us/frontend_pairs.tsv": "", "config/us/functions.tsv": "", "config/us/inventory.tsv": "",
                    # As the decompilation's own: a line of its headers ends with LF.
                    "tools/layout.py": "HEADER = r'(?m)^#include \"names/[a-z]+[.]h\"\\n'\n",
                    "tools/names.py": """import re, sys
from pathlib import Path
import layout
top, out = Path(__file__).resolve().parents[1], Path(sys.argv[2])
for path in (top / "src").rglob("*.c"):
    text, found = re.subn(layout.HEADER, "", path.read_bytes().decode())
    copy = out / path.relative_to(top)
    copy.parent.mkdir(parents=True, exist_ok=True)
    copy.write_bytes((text.replace("hero_run", "func_00300000") if found else text).encode())
"""}.items():
                (source / rel).parent.mkdir(parents=True, exist_ok=True)
                (source / rel).write_bytes(text.replace("\n", "\r\n").encode())
            with rac4_view.by_address(source) as plain:
                self.assertEqual((plain / "src/game/00300000.c").read_bytes(), b"void func_00300000(void) {}\n")
                self.assertEqual((plain / "config/us/map.tsv").read_bytes(), b"func_00300000\tsrc/game/00300000.c\tmatch\n")
            self.assertIn(b"\r\n", (source / "src/game/hero_run.c").read_bytes())

    def test_a_library_function_is_one_function_by_either_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            source, folder = Path(tmp, "source"), Path(tmp, "view")
            for path, text in {
                    "config/us/inventory.tsv": "main\ttext\t0x001359A8\t0xE4\tfunc\nmain\ttext\t0x00135960\t0x1C\tfunc\n",
                    "config/us/functions.tsv": "", "config/us/frontend_pairs.tsv": "",
                    "config/libm.tsv": "sf_floor.o\tfloorf\t0x001359A8\t0xE4\nsf_fabs.o\tfabsf\t0x00135960\t0x1C\n",
                    "src/libm/sf_fabs.c": "float fabsf(float x) { return x; }\n",
                    "src/core/00132EB0.c": "/* cflags: -O2 -fno-builtin */\nfloat f(float x) { return fabsf(x); }\n",
                    "src/game/00457000.c": "/* cflags: -O2 */\nfloat g(float x) { return fabsf(x); }\n"}.items():
                (source / path).parent.mkdir(parents=True, exist_ok=True)
                (source / path).write_text(text)
            rac4_view.export(source, folder)
            # A macro for hostgen's "aliases"; abs.s is an instruction but where the flags say it is not.
            self.assertEqual((folder / rac4_view.ALIASES).read_text(), "#define floorf func_001359A8\n")
            self.assertIn("func_00135960(float x)", (folder / "src/libm/sf_fabs.c").read_text())
            self.assertIn("return func_00135960(x)", (folder / "src/core/00132EB0.c").read_text())
            # Without its own name the compiler does not know it: declared, or its result would be an int.
            self.assertIn("*/\nextern float func_00135960(float);\nfloat f(", (folder / "src/core/00132EB0.c").read_text())
            self.assertFalse((folder / "src/game/00457000.c").exists())


    def test_a_global_named_by_pals_address_is_the_us_discs(self):
        given = "u16 D_0021EC9C__pal = 0;\nchar *p = D_00222190__pal;\n"
        self.assertEqual(rac4_view.us_data("src/game/a.c", given), "u16 D_0021F35C = 0;\nchar *p = D_00222090;\n")
        self.assertEqual(rac4_view.us_data("src/pal/game/a.c", given), given)

    def test_the_timers_ticks_are_whole(self):
        given = ("extern s32 func_0012E370(void);\nextern long func_0012FEB0(s32, long);\nvoid f(s32 a) {\n    s32 t;\n"
                 "    t = func_0012E370();\n    g = (s32)func_0012FEB0(t, 0x24000);\n}\n")
        self.assertEqual(rac4_view.whole_ticks(given), given.replace("s32 func_0012E370", "s64 func_0012E370")
                         .replace("(s32, long)", "(s64, long)").replace("s32 t;", "s64 t;"))
        self.assertEqual(rac4_view.whole_ticks("long func_0012FEB0(s32, long);"), "long func_0012FEB0(s32, long);")

    def test_code_called_by_a_globals_name_is_the_function(self):
        given = ("extern void D_001294F0(void *);\nextern int D_00194E30(void);\nvoid f(void) {\n"
                 "    D_001294F0(0);\n    g(&D_00194E30);\n    D_00200000(1);\n}\n")
        self.assertEqual(rac4_view.called_data(given, {(-1, 0x1294F0), (-1, 0x194E30)}),
                         given.replace("D_001294F0", "func_001294F0"))

    def test_a_function_past_a_remnant_has_its_own_name(self):
        # Level 0's func_L00_00608F70 is what the linker left of a dropped function; the callback is behind it.
        code = {(0, 0x608F78), (0, 0x6091A8), (-1, 0x4C1FA8), (0, 0x672068)}
        given = ("extern void func_L00_00608F70();\nextern void func_L00_006091A8();\n"
                 "p[0] = (void *)((char *)func_L00_00608F70 + 8);\np[1] = (void *)func_L00_006091A8;\n")
        made = rac4_view.past_remnants(given, code)
        self.assertIn("extern void func_L00_00608F78();\n", made)
        self.assertIn("p[0] = (void *)((char *)func_L00_00608F78 + 0);\np[1] = (void *)func_L00_006091A8;", made)
        self.assertIn("(u32)&func_004C1FA8 + 0)", rac4_view.past_remnants("((u32)&func_004C1FA0 + 8)", code))
        self.assertIn("((u32)(&func_004C1FA8)) + 0;", rac4_view.past_remnants("((u32)(&func_004C1FA0)) + 8;", code))
        self.assertIn("((u32) (&func_004C1FA8)) + 0;", rac4_view.past_remnants("((u32) (&func_004C1FA0)) + 8;", code))
        # Inside a function, and past one with no function there.
        for same in ("(u8 *)func_L00_00672068 + 0x148", "(u8 *)func_L00_00608F70 + 4", "func_L01_00608F70 + 8"):
            self.assertEqual(rac4_view.past_remnants(same, code), same)

    def test_a_listed_fault_is_corrected_and_a_mended_one_stops_the_run(self):
        path, said = "src/game/0046FD40.c", io.StringIO()
        listed = {path: (("vu0_load_pair(set->fA0, 0)", "vu0_load_pair(set->fA0, 10000.0f)"),)}
        with contextlib.redirect_stderr(said), mock.patch.dict(rac4_view.CORRECTED, listed):
            self.assertEqual(rac4_view.corrected("src/a.c", "vu0_load_pair(set->fA0, 0)"), "vu0_load_pair(set->fA0, 0)")
            self.assertEqual(rac4_view.corrected(path, "a = vu0_load_pair(set->fA0, 0);"), "a = vu0_load_pair(set->fA0, 10000.0f);")
            self.assertEqual(said.getvalue(), "")
            with self.assertRaisesRegex(SystemExit, "can go"):
                rac4_view.corrected(path, "mended")


class InterfaceNames(unittest.TestCase):
    def interface(self, text):
        sig = Signature.of(ctype.parse(text))
        program = Program()
        function = Function("func_00100000", sig, None)
        program.functions[function.symbol] = function
        before = asmext.snapshot(program)
        function.unit = "<asm>"
        program.statics["a.c", "helper"] = Function("helper", sig, "a.c")
        return asmext.interface(program, before), before

    def test_the_port_and_the_later_disc_build_get_the_same_type_names(self):
        old, before = self.interface("int (OldFile *)")
        new, named_before = self.interface("int (FormatFile *)")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "asm_interface.json"
            asmext.write(path, asmext.with_type_names(old, new))
            self.assertEqual(asmext.read(path), old)
            self.assertEqual(asmext.read(path, named=True), new)
            self.assertFalse(asmext.stale(asmext.read(path), before))
            self.assertTrue(asmext.stale(asmext.read(path), named_before))
            self.assertFalse(asmext.stale(asmext.read(path, named=True), named_before))
            asmext.write(path, new)
            self.assertEqual(asmext.read(path, named=True), new)

    def test_a_structs_tag_is_a_type_name(self):
        old, _ = self.interface("int (struct Self_0052AA00 *)")
        new, _ = self.interface("int (struct SwingshotMoby *)")
        self.assertIn("named_functions", asmext.with_type_names(old, new))
        for text in ("int (union SwingshotMoby *)", "int (SwingshotMoby *)"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                asmext.with_type_names(old, self.interface(text)[0])

    def test_only_type_names_can_change(self):
        old, _ = self.interface("int (OldFile *)")
        for text in ("int (FormatFile **)", "void (OldFile *)", "int (const OldFile *)", "int (char *)"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                changed, _ = self.interface(text)
                asmext.with_type_names(old, changed)
