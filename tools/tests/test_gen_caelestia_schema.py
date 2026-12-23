"""Tests for tools/gen_caelestia_schema.py.

Run from the repository root:

    python3 -I -m unittest discover -s tools/tests -v

They read the hand-written fixture in tools/tests/fixtures/caelestia-shell and write only to
temporary directories. Set CAELESTIA_SRC to a checkout of the official Caelestia shell to also
run the check against the real source.
"""

from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import os
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent.parent
SCRIPT = TOOLS_DIR / "gen_caelestia_schema.py"
FIXTURE = Path(__file__).resolve().parent / "fixtures" / "caelestia-shell"
NODE_CASES = TOOLS_DIR.parent / "tests" / "data" / "schemas" / "conformance" / "nodes.json"


def load_script():
    sys.dont_write_bytecode = True  # keep __pycache__ out of tools/
    spec = importlib.util.spec_from_file_location("gen_caelestia_schema", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module  # dataclasses need the module registered
    spec.loader.exec_module(module)
    return module


gen = load_script()


def copy_fixture(tmp: str) -> Path:
    target = Path(tmp) / "shell"
    shutil.copytree(FIXTURE, target, symlinks=True)
    return target


class FixtureDraftTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.doc, cls.report = gen.build_draft(FIXTURE, "2.6.3")
        cls.options = cls.doc["options"]
        cls.bindings = cls.doc["storage"]["bindings"]

    def entries(self, kind):
        return self.report.entries.get(kind, [])

    def test_document_header(self):
        self.assertEqual(self.doc["hyprconfigSchema"], 1)
        self.assertEqual(self.doc["target"], "caelestia")
        self.assertEqual(self.doc["versions"], {"min": "2.6.0", "max": "2.7.0"})
        self.assertEqual(
            list(self.doc), ["hyprconfigSchema", "target", "title", "versions", "groups",
                             "options", "storage"])

    def test_self_check_passes(self):
        self.assertEqual(gen.check_document(self.doc), [])

    def test_scalars_and_scopes(self):
        persistent = self.options["bar.persistent"]
        self.assertEqual(persistent["type"], "boolean")
        self.assertIs(persistent["default"], True)
        self.assertEqual(persistent["x-scopes"], ["global", "monitor"])
        self.assertEqual(self.bindings["bar.persistent"], {
            "global": {"location": "main", "path": ["bar", "persistent"]},
            "monitor": {"location": "main_monitor", "path": ["bar", "persistent"]},
        })
        self.assertEqual(self.options["bar.offset"]["default"], -4)
        self.assertEqual(self.options["bar.opacity"]["type"], "number")
        self.assertEqual(self.options["bar.opacity"]["default"], 0.85)
        self.assertEqual(self.options["bar.label"]["default"], "a // not a comment")
        self.assertEqual(self.options["bar.escaped"]["default"], "tab\there é")

    def test_global_macros_and_global_subobjects(self):
        self.assertNotIn("x-scopes", self.options["bar.hiddenIcons"])
        self.assertEqual(list(self.bindings["bar.hiddenIcons"]), ["global"])
        # Everything under a global subobject is global, even CONFIG_PROPERTY.
        self.assertNotIn("x-scopes", self.options["general.volume"])
        self.assertNotIn("x-scopes", self.options["general.apps.terminal"])
        self.assertNotIn("x-scopes", self.options["bar.clock.format"])
        self.assertEqual(self.options["bar.clock.showSeconds"]["x-scopes"],
                         ["global", "monitor"])

    def test_string_list_with_trailing_comma(self):
        hidden = self.options["bar.hiddenIcons"]
        self.assertEqual(hidden["items"], {"type": "string"})
        self.assertEqual(hidden["default"], ["one", "two"])
        self.assertEqual(hidden["maxItems"], gen.PLACEHOLDER_MAX_ITEMS)
        self.assertIn("`bar.hiddenIcons`", self.entries("max_items"))

    def test_enum(self):
        display = self.options["bar.display"]
        self.assertEqual(display["enum"], ["Shapes", "Text", "Icons"])
        self.assertEqual(display["default"], "Shapes")
        self.assertIs(display["x-enumCaseInsensitive"], True)
        fmt = self.options["bar.clock.format"]
        self.assertEqual(fmt["enum"], ["Auto", "TwelveHour", "TwentyFourHour"])
        self.assertEqual(fmt["x-enumLabels"], ["Auto", "Twelve hour", "Twenty four hour"])

    def test_list_of_groups(self):
        entries = self.options["bar.entries"]
        self.assertEqual(entries["type"], "array")
        self.assertIs(entries["x-ordered"], True)
        self.assertEqual(entries["x-itemKey"], "id")
        self.assertEqual(entries["items"]["required"], ["id"])
        self.assertEqual(entries["items"]["x-order"], ["id", "enabled"])
        self.assertEqual(entries["default"], [
            {"id": "logo", "enabled": True},
            {"id": "spacer", "enabled": True},
            {"id": "spacer", "enabled": False},
        ])

    def test_commands_are_marked_executes(self):
        terminal = self.options["general.apps.terminal"]
        self.assertIs(terminal["x-executes"], True)
        self.assertEqual(terminal["default"], ["foot"])  # shown, never written
        timeouts = self.options["general.timeouts"]
        action = timeouts["items"]["properties"]["idleAction"]
        self.assertEqual(action["x-anyType"], ["string", "array-of-string"])
        self.assertIs(action["x-executes"], True)
        self.assertNotIn("default", action)  # a new item never gets a command
        self.assertNotIn("x-itemKey", timeouts)  # no id or name field
        self.assertEqual(timeouts["default"][1]["idleAction"], ["systemctl", "suspend"])
        self.assertIn("`general.timeouts.idleAction`", self.entries("executes"))
        self.assertIn("`general.apps.terminal`", self.entries("executes"))

    def test_hyprland_option_map_never_allows_strings(self):
        game = self.options["general.gameMode"]
        self.assertEqual(game["propertyNames"], {"format": "hyprland-option"})
        self.assertEqual(game["additionalProperties"]["x-anyType"],
                         ["integer", "number", "boolean"])
        self.assertEqual(game["default"], {"animations:enabled": 0, "general:gaps_in": 0})

    def test_fonts_are_expanded(self):
        self.assertEqual(self.options["appearance.font.body.family"]["default"], "Sans")
        self.assertEqual(self.options["appearance.font.body.family"]["format"], "font-family")
        self.assertEqual(self.options["appearance.font.body.large.weight"]["default"], 500)
        self.assertEqual(self.options["appearance.font.body.medium.weight"]["default"], 400)
        self.assertEqual(self.options["appearance.font.body.medium.vaxes"]["default"],
                         {"ROND": 25})
        self.assertEqual(self.options["appearance.font.body.small.vaxes"]["default"], {})
        self.assertEqual(self.options["appearance.font.body.small.italic"]["default"], False)
        # static_cast<int>(32 / 1.33) truncates 24.06 to 24.
        self.assertEqual(self.options["appearance.font.icon.large.size"]["default"], 24)
        self.assertEqual(self.options["appearance.font.clock"]["format"], "font-family")

    def test_runtime_default(self):
        wallpaper = self.options["paths.wallpaperDir"]
        self.assertIs(wallpaper["x-defaultFromTarget"], True)
        self.assertEqual(wallpaper["default"], "~/Pictures/Wallpapers")
        self.assertEqual(wallpaper["format"], "path")
        self.assertEqual(self.options["paths.sessionGif"]["format"], "path")
        self.assertTrue(any(e.startswith("`paths.wallpaperDir`") for e in self.entries("runtime")))
        self.assertIn("`general.language`", self.entries("empty_default"))

    def test_unreadable_default_skips_only_that_option(self):
        self.assertNotIn("bar.broken", self.options)
        self.assertTrue(any(e.startswith("`bar.broken`") for e in self.entries("skipped")))
        self.assertNotIn("curve", self.options)  # TokensRoot is not reachable

    def test_integer_range_placeholder(self):
        offset = self.options["bar.offset"]
        self.assertEqual((offset["minimum"], offset["maximum"]), (gen.INT32_MIN, gen.INT32_MAX))
        self.assertIn("`bar.offset`", self.entries("int_range"))
        self.assertIn("`bar.opacity`", self.entries("number_range"))

    def test_nexus_limits(self):
        size = self.options["bar.size"]
        self.assertEqual((size["minimum"], size["maximum"], size["x-step"]), (20, 80, 2))
        self.assertNotIn("`bar.size`", self.entries("int_range"))
        self.assertIn("Nexus label: Bar size.", size["$comment"])
        self.assertIn("Nexus help: Height of the bar in pixels.", size["$comment"])

    def test_nexus_scaled_limits(self):
        volume = self.options["general.volume"]
        self.assertEqual((volume["minimum"], volume["maximum"], volume["x-step"]),
                         (0.5, 2, 0.05))
        self.assertIn("Nexus label: Volume.", volume["$comment"])
        self.assertTrue(any("shows the value * 100" in e for e in self.entries("nexus_applied")))

    def test_nexus_rows_not_used(self):
        skipped = " ".join(self.entries("nexus_skipped"))
        self.assertIn("`bar.outOfRange`", skipped)
        self.assertEqual(self.options["bar.outOfRange"]["maximum"], gen.INT32_MAX)
        self.assertIn("`bar.disputed`", skipped)
        self.assertIn("disagree", skipped)
        self.assertIn("`bar.removedOption`", skipped)

    def test_nexus_markup_is_never_copied(self):
        self.assertNotIn("<b>", self.options["bar.persistent"]["$comment"])
        self.assertTrue(any(e.startswith("`bar.persistent`") for e in self.entries("text_dropped")))

    def test_groups(self):
        pages = {page["id"]: page for page in self.doc["groups"]}
        self.assertEqual(pages["shell"]["sections"][0]["options"], ["enabled"])
        bar_sections = [s["id"] for s in pages["bar"]["sections"]]
        self.assertEqual(bar_sections[0], "main")
        self.assertIn("clock", bar_sections)

    def test_report_renders(self):
        text = gen.render_report(self.report, self.doc, "2.6.3")
        self.assertIn("Caelestia 2.6.3", text)
        self.assertIn("`general.apps.terminal`", text)


class ReaderTest(unittest.TestCase):
    def read(self, text):
        return gen.ExprReader(gen.prepare(text), {"Mode": ["A", "B"]}).read()

    def test_literals_and_arithmetic(self):
        self.assertEqual(self.read("-3"), -3)
        self.assertEqual(self.read("2.0 / 15.0"), 2.0 / 15.0)
        self.assertEqual(self.read("7 / 2"), 3)  # C++ integer division
        self.assertEqual(self.read('u"a"_s + u"b"_s'), "ab")
        self.assertEqual(self.read("Mode::B"), gen.EnumValue("Mode", "B"))
        self.assertIs(self.read("{}"), gen.EMPTY)

    def test_unknown_names_are_errors(self):
        for text in ("launchMissiles()", "Mode::C", "SOME_CONSTANT", "std::getenv(1)"):
            with self.subTest(text=text), self.assertRaises(gen.DraftError):
                self.read(text)

    def test_humanize(self):
        self.assertEqual(gen.humanize("showOnHover"), "Show on hover")
        self.assertEqual(gen.humanize("LRCLIB"), "LRCLIB")
        self.assertEqual(gen.humanize("extraLarge"), "Extra large")

    def test_text_rules(self):
        self.assertIsNone(gen.text_problem("Height of the bar (a < b)", 80, False))
        self.assertIsNotNone(gen.text_problem("see https://example.org", 80, False))
        self.assertIsNotNone(gen.text_problem("see www.example.org", 80, False))
        self.assertIsNotNone(gen.text_problem("<img src=x>", 80, False))
        self.assertIsNotNone(gen.text_problem("a‮b", 80, False))
        self.assertIsNotNone(gen.text_problem("a\nb", 80, False))
        self.assertIsNone(gen.text_problem("a\nb", 1000, True))

    def test_hyprland_option_names(self):
        # The names that the core and tools/check_schemas.py are tested with too.
        cases = json.loads(NODE_CASES.read_text(encoding="utf-8"))["cases"]
        nodes = [(case["node"], case["valid"]) for case in cases if isinstance(case["node"], dict)]
        names = {
            node["default"]: valid
            for node, valid in nodes
            if node.get("format") == "hyprland-option" and "default" in node
        }
        self.assertIn(True, names.values())
        self.assertIn(False, names.values())
        names |= {"": False, "a": True, "a-:b": False, "a:b.": False, "general:gaps_in\n": False}
        for name, valid in names.items():
            with self.subTest(name=name):
                self.assertEqual(gen.is_hyprland_option(name), valid)

    def test_version_range(self):
        self.assertEqual(gen.version_range("2.10.4"), {"min": "2.10.0", "max": "2.11.0"})
        for bad in ("2.6", "v2.6.0", "2.06.0", "2.6.0-1"):
            with self.subTest(bad=bad), self.assertRaises(gen.DraftError):
                gen.version_range(bad)


class SourceSafetyTest(unittest.TestCase):
    def test_unknown_config_macro_stops_the_script(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = copy_fixture(tmp)
            header = src / "plugin/src/Caelestia/Config/barconfig.hpp"
            text = header.read_text(encoding="utf-8").replace(
                "CONFIG_PROPERTY(int, size, 40)", "CONFIG_FANCY_PROPERTY(int, size, 40)")
            header.write_text(text, encoding="utf-8")
            with self.assertRaisesRegex(gen.DraftError, "unknown macro CONFIG_FANCY_PROPERTY"):
                gen.build_draft(src, "2.6.0")

    def test_symbolic_links_are_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = copy_fixture(tmp)
            outside = Path(tmp) / "outside.hpp"
            outside.write_text("class X {};\n", encoding="utf-8")
            (src / "plugin/src/Caelestia/Config/linked.hpp").symlink_to(outside)
            with self.assertRaisesRegex(gen.DraftError, "symbolic link"):
                gen.build_draft(src, "2.6.0")

    def test_huge_files_are_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = copy_fixture(tmp)
            big = src / "plugin/src/Caelestia/Config/big.hpp"
            big.write_text("//" + "x" * gen.MAX_SOURCE_FILE_BYTES + "\n", encoding="utf-8")
            with self.assertRaisesRegex(gen.DraftError, "too large"):
                gen.build_draft(src, "2.6.0")

    def test_script_runs_nothing(self):
        """The script must not start processes, open connections or evaluate code."""
        code = SCRIPT.read_text(encoding="utf-8")
        for pattern in (r"\bimport (subprocess|socket|urllib|http|ctypes|importlib|pickle)",
                        r"\bfrom (subprocess|socket|urllib|http|ctypes|importlib|pickle)\b",
                        r"(?<![.\w])(eval|exec|compile|__import__)\(", r"\bos\.(system|popen|exec)",
                        r"\bshutil\b"):
            with self.subTest(pattern=pattern):
                self.assertIsNone(re.search(pattern, code))


class CommandLineTest(unittest.TestCase):
    def run_main(self, args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = gen.main(args)
        return code, out.getvalue(), err.getvalue()

    def test_writes_schema_and_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "draft.json"
            code, out, _ = self.run_main(["--version", "2.6.0", "-o", str(output),
                                          str(FIXTURE)])
            self.assertEqual(code, 0)
            doc = json.loads(output.read_text(encoding="utf-8"))
            self.assertEqual(gen.check_document(doc), [])
            report = (Path(tmp) / "draft.report.md").read_text(encoding="utf-8")
            self.assertIn("# Caelestia schema draft", report)
            self.assertIn("draft.json", out)

    def test_errors_exit_non_zero_and_write_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "draft.json"
            code, _, err = self.run_main(["--version", "2.6", "-o", str(output), str(FIXTURE)])
            self.assertEqual(code, 1)
            self.assertIn("MAJOR.MINOR.PATCH", err)
            code, _, err = self.run_main(["--version", "2.6.0", "-o", str(output), tmp])
            self.assertEqual(code, 1)
            self.assertIn("missing directory", err)
            self.assertFalse(output.exists())


@unittest.skipUnless(os.environ.get("CAELESTIA_SRC"), "set CAELESTIA_SRC to a Caelestia checkout")
class RealSourceTest(unittest.TestCase):
    def test_real_source_drafts_a_valid_schema(self):
        doc, report = gen.build_draft(Path(os.environ["CAELESTIA_SRC"]).resolve(), "2.6.0")
        self.assertEqual(gen.check_document(doc), [])
        self.assertGreater(len(doc["options"]), 250)
        self.assertEqual(report.entries.get("skipped", []), [])


if __name__ == "__main__":
    unittest.main()
