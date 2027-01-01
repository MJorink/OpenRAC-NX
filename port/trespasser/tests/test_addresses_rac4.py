"""Tests of addresses_rac4.py: what code can form and what C names."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.proof import addresses_rac4 as a  # noqa: E402


class Addresses(unittest.TestCase):
    def test_the_halves_and_the_global_pointer(self):
        code = (0x3C020022, 0x24422290, 0x8F82B1F1)  # lui $v0,0x22; addiu $v0,$v0,0x2290; lw $v0,-0x4E0F($gp)
        self.assertEqual(a.can_form(code, 0x22597F), {0x220000, 0x222290, 0x220B70})

    def test_what_the_c_names(self):
        text = "OPENRAC_LDATA(1, 0x00220C80u) OPENRAC_DATA(0x0021DE10u) openrac_data_in_copy(0, 0x005E85D0u, 40u, openrac_self_, 0x00222290u)"
        self.assertEqual(a.named(text), {(1, 0x220C80), (a.MAIN, 0x21DE10), (0, 0x222290)})


if __name__ == "__main__":
    unittest.main()
