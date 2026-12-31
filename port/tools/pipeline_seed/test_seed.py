# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""seed.py on made-up runs and programs; the C++ side reads the same files (pipeline_cache_file_test)."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import seed  # noqa: E402

# A draw's record: a colour target and two feature modes.
MESH = {"program": "mesh enhanced=false", "topology": 3, "colour_mask": 15, "colour_format": 37, "samples": 1,
        "viewports": 1, "modes": {"glow": 2}, "input": [[0, 106, 12, 0]]}
BAKED = [2, 0, 1, 1, 6, 0, 0, 0, 0, 0, 0, 0, 0]
OLD = "00000000000000aa\tmesh\tenhanced=false fp16=false\t0\tmetal,glow\t0\n"
# After a change of the shader: other identities, another order of the modes, and a new one.
NEW = ("00000000000000ba\tmesh\tenhanced=false fp16=false\t0\tglow,rain,metal\t0\n"
       "00000000000000bb\tmesh\tenhanced=false fp16=true\t0\tglow,rain,metal\t0\n")


class SeedTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.seed = self.root / "seed.jsonl"
        self.old = self.programs("old.tsv", OLD)
        self.new = self.programs("new.tsv", NEW)

    def tearDown(self):
        self.temp.cleanup()

    def programs(self, name, text):
        path = self.root / name
        path.write_text(text, encoding="utf-8")
        return path

    def manifest(self, name, entries):
        path = self.root / name
        path.write_bytes(seed.manifest_bytes(entries))
        return path

    def merge(self, *entries):
        """Merges a run that drew with `entries` into the seed; returns the seed."""
        run = self.manifest("run", list(entries))
        self.assertEqual(seed.main(["merge", str(self.seed), str(self.old), str(run)]), 0)
        return seed.read_seed(self.seed)

    def key(self, fixed=None):
        return seed.key_of(MESH, ("metal", "glow"), fixed)

    def test_merge_keeps_each_key_once(self):
        self.merge((0xAA, 3, self.key()))
        self.assertEqual(self.merge((0xAA, 0, self.key())), [MESH])

    def test_merge_adds_the_fixed_state_of_a_device_that_bakes_it(self):
        self.merge((0xAA, 0, self.key()))
        records = self.merge((0xAA, 0, self.key(BAKED)))
        self.assertEqual(records, [{**MESH, "fixed": [BAKED]}])

    def test_merge_leaves_out_what_no_run_drew_and_unknown_programs(self):
        self.assertEqual(self.merge((0xAA, seed.SEED_MADE_AGE, self.key()), (0xCC, 0, self.key())), [])

    def test_a_changed_shader_keeps_its_keys(self):
        self.merge((0xAA, 0, self.key(BAKED)))
        entries = seed.entries_of(seed.read_seed(self.seed), seed.Programs(self.new))
        # Each kind of device, with the fixed state dynamic and baked in.
        self.assertEqual([entry[0] for entry in entries], [0xBA, 0xBA, 0xBB, 0xBB])
        record, fixed = seed.record_of(entries[1][2], MESH["program"], ("glow", "rain", "metal"))
        self.assertEqual((record, fixed), (MESH, BAKED))
        self.assertIsNone(seed.record_of(entries[0][2], MESH["program"], ("glow", "rain", "metal"))[1])

    def test_a_compute_program_needs_no_recorded_fixed_state(self):
        compute = {"program": "mesh enhanced=false", "samples": 1, "viewports": 1}
        self.assertEqual(len(seed.entries_of([compute], seed.Programs(self.old))), 2)

    def test_a_key_is_given_to_the_programs_that_draw_alike(self):
        rows = [(1, "mesh", "false", 0), (2, "mesh", "false", 0), (3, "mesh", "false", 1), (4, "mesh", "false", 1),
                (5, "mesh", "true", 0), (6, "mesh", "true", 0), (7, "mesh", "true", 1), (8, "mesh", "true", 1)]
        programs = seed.Programs(self.programs("many.tsv", "".join(
            f"{identity:016x}\t{label}\tenhanced={enhanced}\t{pages}\t\t0\n" for identity, label, enhanced, pages in rows)))
        # Classic: every choice of the recipe, with and without material pages.
        self.assertEqual(set(seed.takers_of("mesh (1 of 2) enhanced=false materials", programs)),
                         {f"mesh ({n} of 2) enhanced=false{end}" for n in (1, 2) for end in ("", " materials")})
        # Enhanced: its own choice, with and without them.
        self.assertEqual(seed.takers_of("mesh (1 of 2) enhanced=true materials", programs),
                         ["mesh (1 of 2) enhanced=true materials", "mesh (1 of 2) enhanced=true"])

    def test_every_way_of_an_effect_is_there_without_a_run(self):
        programs = seed.Programs(self.programs(
            "effects.tsv", "00000000000000ea\teffect tested quads\tenhanced=false\t0\t\t0,1,2,4095\n"))
        ways = seed.ways_of([], programs)
        mixes = {(way["src_rgb"], way["dst_rgb"], way["equation"]) for way in ways if "blend" in way}
        self.assertEqual(mixes, set(seed.MIXES))
        # Ordinary vertices have two texture coordinates, weather the last place. gl_VertexID is no input.
        self.assertEqual({tuple(entry[1] for entry in way["input"]) for way in ways}, {(106, 103, 37), (106, 106, 37)})
        # The plain renderer's alone, each key once.
        entries = seed.entries_of([], programs)
        self.assertEqual({entry[:2] for entry in entries}, {(0xEA, seed.PLAIN)})
        self.assertEqual(len(entries), len(set(entries)))

    def test_a_surface_is_mixed_in_every_way(self):
        record = {**MESH, "depth_format": 130, "depth_mode": 2}
        ways = seed.ways_of([record], seed.Programs(self.new))
        self.assertEqual([(way["src_rgb"], way["dst_rgb"]) for way in ways], list(seed.WORLD_MIXES))
        self.assertEqual(ways[0]["input"], MESH["input"])

    def test_check_names_a_program_that_is_gone(self):
        self.merge((0xAA, 0, self.key()))
        self.assertEqual(seed.main(["check", str(self.seed), str(self.new)]), 0)
        # A second recipe of the name: which of them the seed means needs a look.
        twice = self.programs("twice.tsv", OLD + OLD.replace("aa", "ab"))
        self.assertEqual(seed.main(["check", str(self.seed), str(twice)]), 1)

    def unpacked(self, data):
        """What unpack_seed (pipeline_seed.cpp) makes of `data`."""
        count, stride, *packed = struct.unpack(f"<{len(data) // 4}I", data)
        words = []
        while packed:
            same, new = packed[:2]
            for word in [0] * same + packed[2:2 + new]:
                words.append(word ^ (words[-stride] if len(words) >= stride else 0))
            packed = packed[2 + new:]
        self.assertEqual(len(words), count)
        return struct.pack(f"<{count}I", *words)

    def test_build_writes_a_whole_manifest_as_c(self):
        self.merge((0xAA, 0, self.key()))
        out = self.root / "seed.cpp"
        self.assertEqual(seed.main(["build", str(self.seed), str(self.new), str(out)]), 0)
        text = "".join(line[1:-1].rstrip('"') for line in out.read_text().splitlines() if line.startswith('"'))
        data = bytes(int(octal, 8) for octal in text.split("\\")[1:])
        built = self.root / "built"
        built.write_bytes(self.unpacked(data))
        self.assertEqual([entry[0] for entry in seed.read_manifest(built)], [0xBA, 0xBA, 0xBB, 0xBB])

    def test_damaged_inputs_fail(self):
        run = self.manifest("run", [(0xAA, 0, self.key())])
        run.write_bytes(run.read_bytes()[:-1])
        self.assertEqual(seed.main(["merge", str(self.seed), str(self.old), str(run)]), 1)
        self.assertEqual(seed.main(["merge", str(self.seed), str(self.root / "missing"), str(run)]), 1)
        self.seed.write_text("{", encoding="utf-8")
        self.assertEqual(seed.main(["show", str(self.seed)]), 1)

    def test_known_hash(self):
        # FNV-1a 64 of "a", the published test value.
        self.assertEqual(seed.fnv1a(b"a"), 0xAF63DC4C8601EC8C)


if __name__ == "__main__":
    unittest.main()
