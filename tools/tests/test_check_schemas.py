"""Tests for tools/check_schemas.py.

Run from the repository root:

    python3 -I -m unittest discover -s tools/tests -v

They run the cases shared with the core (tests/data/schemas/conformance) and write only to
temporary directories.
"""

from __future__ import annotations

import contextlib
import copy
import importlib.util
import io
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent.parent
SCRIPT = TOOLS_DIR / "check_schemas.py"
TEST_SCHEMAS = TOOLS_DIR.parent / "tests" / "data" / "schemas"
CONFORMANCE = TEST_SCHEMAS / "conformance"
EXAMPLE = TEST_SCHEMAS / "example_shell"
LOCATIONS = TEST_SCHEMAS / "locations.json"


def load_script():
    sys.dont_write_bytecode = True  # keep __pycache__ out of tools/
    spec = importlib.util.spec_from_file_location("check_schemas", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module  # dataclasses need the module registered
    spec.loader.exec_module(module)
    return module


check = load_script()


def read(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def new_checker():
    return check.Checker(check.load_locations([check.LOCATIONS_FILE, LOCATIONS]))


def change(document, case):
    """The base document with a case's `set` and `remove` applied."""
    document = copy.deepcopy(document)
    changes = [(pointer, value, False) for pointer, value in case.get("set", {}).items()]
    changes += [(pointer, None, True) for pointer in case.get("remove", [])]
    for pointer, value, remove in changes:
        *parents, last = pointer.split("/")[1:]
        target = document
        for key in parents:
            target = target[int(key)] if isinstance(target, list) else target[key]
        key = int(last) if isinstance(target, list) else last
        if remove:
            del target[key]
        else:
            target[key] = value
    return document


class ConformanceTest(unittest.TestCase):
    """The cases both the core and the checker run."""

    def test_json(self):
        for case in read(CONFORMANCE / "json.json")["cases"]:
            with self.subTest(case["name"]):
                try:
                    check.parse_json(case["text"].encode(), check.MAX_SCHEMA_BYTES)
                    accepted = True
                except check.JsonProblem:
                    accepted = False
                self.assertEqual(accepted, case["valid"])

    def test_nodes(self):
        meta = new_checker().meta
        for case in read(CONFORMANCE / "nodes.json")["cases"]:
            with self.subTest(case["name"]):
                defs = case.get("defs", {})
                problems = []
                for name, node in defs.items():
                    problems += meta.check(name, "id") + meta.check(node, "nestedNode")
                kind = "option" if case.get("root") else "nestedNode"
                problems += meta.check(case["node"], kind)
                if not problems:
                    nodes = check.Nodes(defs)
                    for name, node in defs.items():
                        problems += nodes.check(node, name, in_defs=True)
                if not problems:
                    problems += nodes.check(case["node"], "")
                self.assertEqual(not problems, case["valid"], problems)

    def test_values(self):
        for case in read(CONFORMANCE / "values.json")["cases"]:
            with self.subTest(case["name"]):
                values = check.Values(case.get("defs", {}))
                found = list(values.issues(case["node"], case["value"]))
                expected = [(tuple(i["path"]), i["code"]) for i in case["issues"]]
                self.assertEqual(found, expected)

    def test_documents(self):
        checker = new_checker()
        cases = read(CONFORMANCE / "documents.json")
        for case in cases["cases"]:
            with self.subTest(case["name"]):
                document = change(cases["base"], case)
                problems, _ = checker.check_document(document, "example_shell")
                self.assertEqual(not problems, case["valid"], problems)
                if not case["valid"]:
                    self.assertIn(case["where"], [p.where for p in problems])

    def test_missing_definition(self):
        """A `$ref` that leads nowhere is a problem like any other, also below another node."""
        base = read(CONFORMANCE / "documents.json")["base"]
        missing = {"$ref": "#/$defs/nowhere"}
        group = {"type": "object", "default": {}, "title": "G", "properties": {"a": missing}}
        for where, node in (("", missing | {"default": 1, "title": "T"}), ("/properties/a", group)):
            with self.subTest(where):
                document = copy.deepcopy(base)
                name = next(iter(document["options"]))
                document["options"][name] = node
                problems, _ = new_checker().check_document(document, "example_shell")
                self.assertIn((f"/options/{name}{where}", 'no $defs entry "nowhere"'),
                              [(p.where, p.message) for p in problems])

    def test_targets(self):
        base = read(CONFORMANCE / "documents.json")["base"]
        for case in read(CONFORMANCE / "targets.json")["cases"]:
            with self.subTest(case["name"]), tempfile.TemporaryDirectory() as tmp:
                folder = Path(tmp) / "example_shell"
                folder.mkdir()
                for name, changes in case["files"].items():
                    (folder / name).write_text(json.dumps(change(base, changes)), encoding="utf-8")
                # By whether it is a warning. One place can break a rule twice.
                found = {True: set(), False: set()}
                for path, problems in new_checker().check_target(folder).items():
                    for problem in problems:
                        found[problem.warning].add((path.name, problem.where))
                expected = set() if case["valid"] else {(case["file"], case["where"])}
                self.assertEqual(found[False], expected)
                warnings = {(w["file"], w["where"]) for w in case.get("warnings", [])}
                self.assertEqual(found[True], warnings)

    def test_translations(self):
        meta = new_checker().meta
        cases = read(CONFORMANCE / "translations.json")
        for case in cases["cases"]:
            with self.subTest(case["name"]):
                document = change(cases["base"], case)
                problems = meta.check(document, "translation")
                if not problems:
                    problems = [p for p in check.check_translation(document, "pt_BR", set())
                                if not p.warning]
                self.assertEqual(not problems, case["valid"], problems)
                if not case["valid"]:
                    self.assertIn(case["where"], [p.where for p in problems])


class ExampleTest(unittest.TestCase):
    def test_the_example_is_valid(self):
        results = new_checker().check_target(EXAMPLE)
        self.assertEqual({path.name for path in results}, {"1.0.json", "pt_BR.json"})
        self.assertEqual([p for problems in results.values() for p in problems], [])


class TargetFolderTest(unittest.TestCase):
    """Rules about the files of a target, on a copy of the example."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name) / "example_shell"
        shutil.copytree(EXAMPLE, self.folder)
        self.schema = self.folder / "1.0.json"
        self.translation = self.folder / "i18n" / "pt_BR.json"

    def write(self, path: Path, document) -> None:
        path.write_text(json.dumps(document), encoding="utf-8")

    def problems(self, path: Path):
        return new_checker().check_target(self.folder).get(path, [])

    def messages(self, path: Path):
        return [f"{p.where}: {p.message}" for p in self.problems(path)]

    def test_ranges_that_overlap(self):
        document = read(self.schema)
        document["versions"] = {"min": "3.0.0", "max": None}
        for option in document["options"].values():
            option.pop("x-since", None)
            option.pop("x-until", None)
        second = self.folder / "3.0.json"
        self.write(second, document)
        self.assertEqual(self.messages(second), ["/versions: overlaps the range of 1.0.json"])

        first = read(self.schema)
        first["versions"]["max"] = "3.0.0"
        self.write(self.schema, first)
        self.assertEqual(self.messages(second), [])

    def test_files_that_do_not_belong(self):
        for name in ("notes.txt", "1.0.lua", ".hidden.json", "x.json"):
            with self.subTest(name):
                path = self.folder / name
                path.write_text("{}", encoding="utf-8")
                self.assertTrue(self.problems(path))
                path.unlink()
        path = self.folder / "i18n" / "portuguese.json"
        path.write_text("{}", encoding="utf-8")
        self.assertTrue(self.problems(path))

    def test_a_symbolic_link_is_refused(self):
        link = self.folder / "2.0.json"
        link.symlink_to(self.schema)
        self.assertEqual(self.messages(link), [": not a regular file"])

    def test_a_folder_without_schemas(self):
        self.schema.unlink()
        self.assertTrue(self.problems(self.folder))

    def test_a_file_that_is_too_large(self):
        self.schema.write_bytes(b" " * (check.MAX_SCHEMA_BYTES + 1))
        self.assertEqual(self.messages(self.schema), [": larger than 2097152 bytes"])

    def test_translation_rules(self):
        cases = {
            "a tag": ("panel.height:title", "<b>x", True),
            "a title that is too long": ("panel.height:title", "x" * 81, True),
            "an enum label that is too long": ("panel.position:enum.top", "x" * 81, True),
            "a line break in a title": ("panel.height:title", "a\nb", True),
            "a line break in a description": ("panel.height:description", "a\nb", False),
            "a text instead of words": ("panel.height:keywords", "x", True),
            "words instead of a text": ("panel.height:title", ["x"], True),
            "a word that is too long": ("panel.height:keywords", ["x" * 33], True),
            "a link under an unknown field": ("panel.height:tooltip", "http://x", True),
        }
        for name, (key, value, refused) in cases.items():
            with self.subTest(name):
                document = read(self.translation)
                document["strings"][key] = value
                self.write(self.translation, document)
                errors = [p for p in self.problems(self.translation) if not p.warning]
                self.assertEqual(bool(errors), refused, errors)
                shutil.copy(EXAMPLE / "i18n" / "pt_BR.json", self.translation)

    def test_unknown_translation_keys_are_warnings(self):
        document = read(self.translation)
        # The last one has its text in $defs/gradient, not under the option (section 10).
        unknown = ["panel.height:tooltip", "panel.nope:title", "no field",
                   "panel.border/properties/colors:title"]
        document["strings"] |= dict.fromkeys(unknown, "x")
        self.write(self.translation, document)
        problems = self.problems(self.translation)
        self.assertEqual(len(problems), len(unknown))
        self.assertTrue(all(p.warning for p in problems))

    def test_a_broken_schema_does_not_flood_the_translation(self):
        self.schema.write_text("{}", encoding="utf-8")
        self.assertTrue(self.problems(self.schema))
        self.assertEqual(self.problems(self.translation), [])

    def test_a_locale_that_is_not_the_file_name(self):
        self.write(self.folder / "i18n" / "de.json", read(self.translation))
        self.assertIn('/locale: must be "de", like the file name',
                      self.messages(self.folder / "i18n" / "de.json"))


class OverlapTest(unittest.TestCase):
    """PathTree must agree with the pairwise rule it replaces."""

    def test_the_tree_and_the_pairs_agree(self):
        names = ["a", "b", check.MONITOR_PLACEHOLDER]
        paths = [[x] for x in names] + [[x, y] for x in names for y in names]
        paths += [["a", x, y] for x in names for y in names]
        for first in paths:
            for second in paths:
                with self.subTest(first=first, second=second):
                    tree = check.PathTree()
                    self.assertIsNone(tree.add(first, "first"))
                    found = tree.add(second, "second") is not None
                    self.assertEqual(found, check.paths_overlap(first, second))


class LocationsTest(unittest.TestCase):
    """The list of locations is ours, so a mistake in it stops the checker."""

    def load(self, location):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "locations.json"
            path.write_text(json.dumps({"targets": {"x": {"main": location}}}), encoding="utf-8")
            return check.load_locations([path])

    def test_monitors_in(self):
        shared = {"format": "json", "pathRoot": "main"}
        for good in ({"scope": "global"}, {"scope": "monitor", "monitorsIn": "files"},
                     {"scope": "monitor", "monitorsIn": "keys"}):
            self.assertEqual(self.load(shared | good), {"x": {"main": shared | good}})
        for bad in ({"scope": "monitor"}, {"scope": "global", "monitorsIn": "files"},
                    {"scope": "monitor", "monitorsIn": "both"}):
            with self.subTest(bad), self.assertRaises(check.CheckerError):
                self.load(shared | bad)


class MetaSchemaTest(unittest.TestCase):
    def test_an_unknown_keyword_in_the_meta_schema_is_an_error(self):
        for schema in ({"minContains": 1}, {"properties": {"a": {"maxLenght": 3}}},
                       {"$defs": {"x": {"items": {"not": {}}}}}):
            with self.subTest(schema), self.assertRaises(check.CheckerError):
                check.MetaSchema(schema)

    def test_a_reference_to_nothing_is_an_error(self):
        with self.assertRaises(check.CheckerError):
            check.MetaSchema({"$ref": "#/$defs/nope", "$defs": {}})


class CommandLineTest(unittest.TestCase):
    def run_main(self, *arguments: str):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = check.main(list(arguments))
        return code, out.getvalue(), err.getvalue()

    def test_the_shipped_schemas(self):
        code, out, _ = self.run_main()
        self.assertEqual(code, 0, out)

    def test_every_supported_hyprland_has_a_schema(self):
        files = [json.loads(path.read_text("utf-8"))["versions"]
                 for path in (TOOLS_DIR.parent / "schemas" / "hyprland").glob("*.json")]
        ranges = [(check.parse_version(v["min"]),
                   v["max"] and check.parse_version(v["max"])) for v in files]
        for text in ("0.56.2", "0.57.0", "0.57.1", "0.57.2"):
            version = check.parse_version(text)
            found = [low <= version and (high is None or version < high) for low, high in ranges]
            self.assertEqual(found.count(True), 1, text)

    def test_the_example(self):
        code, out, _ = self.run_main("--target", str(EXAMPLE), "--locations", str(LOCATIONS))
        self.assertEqual((code, out), (0, "1 targets, 2 files, 0 errors\n"))

    def test_a_target_without_locations(self):
        code, out, _ = self.run_main("--target", str(EXAMPLE))
        self.assertEqual(code, 1)
        self.assertIn("no locations are listed for this target", out)

    def test_a_root_with_something_else_in_it(self):
        code, _, err = self.run_main(str(CONFORMANCE.parent))
        self.assertEqual(code, 2)
        self.assertIn("only target folders", err)

    def test_output_cannot_forge_lines(self):
        # A CI log must not read a line that starts with "::" from a pull request's file.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "schemas"
            (root / "x").mkdir(parents=True)
            key = "\n::error::\u001b[31mfake"
            (root / "x" / "1.0.json").write_text(json.dumps({key: 1}), encoding="utf-8")
            (root / "x" / "a\n::error::\u202e").write_text("", encoding="utf-8")
            code, out, _ = self.run_main(str(root))
        self.assertEqual(code, 1)
        self.assertIn("fake", out)
        self.assertIn("x/1.0.json: ", out)  # however long the path is
        self.assertNotIn("\u202e", out)
        self.assertNotIn("\u001b", out)
        self.assertFalse(any(line.startswith("::") for line in out.splitlines()))


if __name__ == "__main__":
    unittest.main()
