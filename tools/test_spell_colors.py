"""Unit tests for spell tip LED colors and generated C6 SpellColors.h."""

import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

from generate_spell_colors import (
    CATALOG,
    DEFAULT_COLOR,
    OUTPUT,
    is_pure_primary,
    load_spell_colors,
    parse_hex_color,
    render_header,
)
from gesture_coverage import FOCUS_SPELLS


class SpellColorsTests(unittest.TestCase):
    def test_all_catalog_spells_have_unique_non_primary_colors(self):
        spells = json.loads(CATALOG.read_text(encoding="utf-8"))
        self.assertGreaterEqual(len(spells), 74)
        seen = {}
        for spell in spells:
            name = spell["name"]
            self.assertIn("color", spell, f"{name} missing color")
            rgb = parse_hex_color(spell["color"])
            self.assertFalse(
                is_pure_primary(rgb),
                f"{name} color {spell['color']} is too close to a pure RGB primary",
            )
            self.assertNotIn(
                rgb,
                seen,
                f"{name} duplicates color {spell['color']} used by {seen.get(rgb)}",
            )
            seen[rgb] = name
        self.assertFalse(is_pure_primary(DEFAULT_COLOR))

    def test_all_focus_spells_have_colors(self):
        spells = {s["name"]: s for s in json.loads(CATALOG.read_text(encoding="utf-8"))}
        for name in FOCUS_SPELLS:
            self.assertIn(name, spells)
            rgb = parse_hex_color(spells[name]["color"])
            self.assertFalse(is_pure_primary(rgb))

    def test_generated_header_is_up_to_date(self):
        expected = render_header(load_spell_colors())
        actual = OUTPUT.read_text(encoding="utf-8")
        self.assertEqual(actual, expected)

    def test_cpp_spell_color_lookup(self):
        probe = r'''
#include <stdio.h>
#include "generated/SpellColors.h"

int main() {
    auto print = [](const char *name) {
        SpellColor c = spellColorForName(name);
        printf("%s=%02X%02X%02X\n", name ? name : "<null>", c.r, c.g, c.b);
    };
    print("Lumos");
    print("expecto patronum");
    print("Incendio");
    print("Serpensortia");
    print("The Streching Jinx");
    print("Unknown Spell");
    print(nullptr);
    return 0;
}
'''
        with TemporaryDirectory() as directory:
            src = Path(directory) / "probe.cpp"
            exe = Path(directory) / "probe"
            src.write_text(probe, encoding="utf-8")
            subprocess.run(
                ["g++", "-std=c++17", f"-I{OUTPUT.parents[1]}", str(src), "-o", str(exe)],
                check=True,
            )
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.strip().splitlines()

        results = dict(line.split("=", 1) for line in out)
        self.assertEqual(results["Lumos"], "FFD400")
        self.assertEqual(results["expecto patronum"], "B2F0FF")
        self.assertEqual(results["Incendio"], "FF741F")
        self.assertEqual(results["Serpensortia"], "38FF00")
        self.assertEqual(results["The Streching Jinx"], "E680D4")
        self.assertEqual(results["Unknown Spell"], "48E5B5")
        self.assertEqual(results["<null>"], "48E5B5")


if __name__ == "__main__":
    unittest.main()
