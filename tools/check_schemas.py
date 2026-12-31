#!/usr/bin/env python3
"""Check HyprConfig schema files against docs/contracts/schema-format.md.

Usage:

    python3 -I tools/check_schemas.py                 # every target in schemas/
    python3 -I tools/check_schemas.py --target tests/data/schemas/example_shell \\
        --locations tests/data/schemas/locations.json

It checks every schema and translation file of a target, in three steps:

1. The JSON itself, as strictly as the core reads it (section 2 of the contract): size and
   nesting limits, no byte order mark, no duplicate key, no broken text.
2. The structure, with the meta-schema in tools/schema-format.meta.json: known keywords only,
   each with the right kind of value.
3. The rules a JSON Schema cannot express: defaults that are valid, bounds that leave a value,
   every option in one section and with one binding, paths that do not overlap, migrations that
   leave the commands of every file alone, conditions without cycles, plain texts, version ranges
   and translation keys.

Step 3 only runs on a file that passed the first two. The exit code is 1 when a file breaks the
contract. Two things are only warnings: a translation key that matches nothing, as in the
contract, and an option without a command stored where another file of the target has one.

The core's loader has the last word at run time. Both run the shared cases in
tests/data/schemas/conformance/, so they accept and reject the same files.

Safety: schema files are untrusted data. The script only reads them. It starts no process, opens
no network connection, refuses symbolic links and prints text from a file only in escaped form.
Run it with ``python3 -I``.

This is a developer tool. It is never shipped with HyprConfig and the app never calls it.
"""

from __future__ import annotations

import argparse
import json
import math
import re
import sys
import unicodedata
from collections.abc import Iterator
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

TOOLS_DIR = Path(__file__).resolve().parent
META_SCHEMA_FILE = TOOLS_DIR / "schema-format.meta.json"
LOCATIONS_FILE = TOOLS_DIR / "schema-locations.json"
DEFAULT_ROOT = TOOLS_DIR.parent / "schemas"

# Contract section 13, "Limits".
MAX_SCHEMA_BYTES = 2 * 1024 * 1024
MAX_TRANSLATION_BYTES = 1024 * 1024
MAX_JSON_DEPTH = 32
MAX_NESTING = 3
MAX_CONDITION_DEPTH = 3
MAX_STRING_LENGTH = 4096
MAX_COMMAND_LENGTH = 1000
MAX_SAFE_INTEGER = 2**53 - 1
MAX_VERSION_PART = 2**32 - 1

MAX_PROBLEMS_SHOWN = 100

MONITOR_PLACEHOLDER = "{monitor}"

# Lua 5.5 reference manual, section 3.1. The same list as the core's isLuaReservedWord().
LUA_RESERVED_WORDS = frozenset(
    "and break do else elseif end false for function global goto if in local nil not or repeat "
    "return then true until while".split()
)


@dataclass(frozen=True)
class Problem:
    where: str  # a JSON pointer into the file, or empty for the file as a whole
    message: str
    warning: bool = False


class CheckerError(Exception):
    """The checker's own files or arguments are wrong, not a schema."""


# --------------------------------------------------------------------------------------------
# Showing text from a file
# --------------------------------------------------------------------------------------------

PLAIN_KEY_RE = re.compile(r"[A-Za-z0-9_.$:{}-]{1,128}")


def show(value: Any) -> str:
    """A value from a file, escaped and cut, so it cannot forge output lines or CI commands."""
    text = json.dumps(value, ensure_ascii=True)
    return text if len(text) <= 80 else text[:77] + "..."


def show_path(path: Path) -> str:
    """A path, whole, with what could forge output lines escaped."""
    if path.is_relative_to(Path.cwd()):
        path = path.relative_to(Path.cwd())
    return "".join(ch if ch.isprintable() else ascii(ch)[1:-1] for ch in str(path))


def step(where: str, key: str | int) -> str:
    """`where` extended by one key or index."""
    text = str(key)
    return f"{where}/{text if PLAIN_KEY_RE.fullmatch(text) else show(text)}"


# --------------------------------------------------------------------------------------------
# Strict JSON (contract section 2)
# --------------------------------------------------------------------------------------------


class JsonProblem(Exception):
    pass


def json_depth(text: str) -> int:
    """The deepest nesting of arrays and objects, without parsing."""
    depth = deepest = 0
    in_string = escaped = False
    for ch in text:
        if in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_string = False
        elif ch == '"':
            in_string = True
        elif ch in "[{":
            depth += 1
            deepest = max(deepest, depth)
        elif ch in "]}":
            depth -= 1
    return deepest


def read_float(text: str) -> float:
    value = float(text)
    if math.isinf(value):
        raise JsonProblem(f"number out of range: {show(text)}")
    has_digits = any(ch in "123456789" for ch in re.split("[eE]", text)[0])
    if has_digits and abs(value) < sys.float_info.min:
        raise JsonProblem(f"number too close to zero: {show(text)}")
    return value


def read_int(text: str) -> int | float:
    if len(text) <= 19:
        return int(text)
    # Like the core: what does not fit a 64-bit integer is a double.
    value = read_float(text)
    if -(2.0**63) <= value < 2.0**63 and -(2**63) <= int(text) < 2**63:
        return int(text)
    return value


def read_constant(text: str) -> Any:
    raise JsonProblem(f"{text} is not JSON")


def read_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise JsonProblem(f"duplicate key {show(key)}")
        result[key] = value
    return result


def strings_in(value: Any) -> Iterator[str]:
    if isinstance(value, str):
        yield value
    elif isinstance(value, list):
        for item in value:
            yield from strings_in(item)
    elif isinstance(value, dict):
        for key, item in value.items():
            yield key
            yield from strings_in(item)


def parse_json(data: bytes, max_bytes: int) -> Any:
    """Parse as the core's json::parse() does. Raises JsonProblem."""
    if len(data) > max_bytes:
        raise JsonProblem(f"larger than {max_bytes} bytes")
    if data.startswith(b"\xef\xbb\xbf"):
        raise JsonProblem("starts with a byte order mark")
    try:
        text = data.decode("utf-8", errors="strict")
    except UnicodeDecodeError as err:
        raise JsonProblem(f"not valid UTF-8 at byte {err.start}") from None
    if json_depth(text) > MAX_JSON_DEPTH:
        raise JsonProblem(f"nested more than {MAX_JSON_DEPTH} levels")
    try:
        value = json.loads(
            text,
            object_pairs_hook=read_object,
            parse_float=read_float,
            parse_int=read_int,
            parse_constant=read_constant,
        )
    except json.JSONDecodeError as err:
        raise JsonProblem(f"not valid JSON at line {err.lineno}, column {err.colno}") from None
    for string in strings_in(value):
        if "\0" in string:
            raise JsonProblem("holds the character U+0000")
        if any("\ud800" <= ch <= "\udfff" for ch in string):
            raise JsonProblem("holds an unpaired surrogate escape")
    return value


def read_json_file(path: Path, max_bytes: int) -> Any:
    if path.is_symlink() or not path.is_file():
        raise JsonProblem("not a regular file")
    with path.open("rb") as file:
        return parse_json(file.read(max_bytes + 1), max_bytes)


# --------------------------------------------------------------------------------------------
# Values
# --------------------------------------------------------------------------------------------


def is_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def is_whole(value: Any) -> bool:
    return is_number(value) and (isinstance(value, int) or value.is_integer())


def json_equal(a: Any, b: Any) -> bool:
    """Equality as in JSON Schema (contract section 5.2); in Python alone, True == 1."""
    if is_number(a) and is_number(b):
        return a == b
    if type(a) is not type(b):
        return False
    if isinstance(a, list):
        return len(a) == len(b) and all(json_equal(x, y) for x, y in zip(a, b))
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(json_equal(a[k], b[k]) for k in a)
    return a == b


def has_duplicates(values: list[Any]) -> bool:
    if all(isinstance(v, (str, bool)) or is_number(v) for v in values):
        # Python hashes 1 and 1.0 alike; the first part keeps true apart from 1.
        return len({(isinstance(v, bool), v) for v in values}) != len(values)
    return any(json_equal(a, b) for i, a in enumerate(values) for b in values[:i])


# --------------------------------------------------------------------------------------------
# The meta-schema
# --------------------------------------------------------------------------------------------


class MetaSchema:
    """Checks a value against the meta-schema file.

    Implements only the JSON Schema 2020-12 keywords that file uses. A keyword it does not know
    is an error when the file is loaded, so no rule there can be skipped in silence.
    """

    ANNOTATIONS = frozenset({"$schema", "$comment", "title", "$defs"})
    ASSERTIONS = frozenset({
        "$ref", "type", "const", "enum", "pattern", "maxLength", "minimum", "maximum",
        "exclusiveMinimum", "items", "minItems", "maxItems", "uniqueItems", "required",
        "properties", "additionalProperties", "propertyNames", "minProperties", "maxProperties",
        "dependentRequired", "allOf", "oneOf", "if", "then", "else", "unevaluatedProperties",
    })
    TYPES = {
        "null": lambda v: v is None,
        "boolean": lambda v: isinstance(v, bool),
        "integer": is_whole,
        "number": is_number,
        "string": lambda v: isinstance(v, str),
        "array": lambda v: isinstance(v, list),
        "object": lambda v: isinstance(v, dict),
    }

    def __init__(self, document: Any):
        self.document = document
        self.patterns: dict[str, re.Pattern[str]] = {}
        self._load(document, "#")
        for name, schema in document.get("$defs", {}).items():
            self._load(schema, f"#/$defs/{name}")

    def _load(self, schema: Any, where: str) -> None:
        if isinstance(schema, bool):
            return
        if not isinstance(schema, dict):
            raise CheckerError(f"meta-schema {where}: not a schema")
        unknown = schema.keys() - self.ANNOTATIONS - self.ASSERTIONS
        if unknown:
            raise CheckerError(f"meta-schema {where}: unknown keywords {sorted(unknown)}")
        if ("then" in schema or "else" in schema) and "if" not in schema:
            raise CheckerError(f"meta-schema {where}: then or else without if")
        if "$ref" in schema:
            self._target(schema["$ref"])
        types = schema.get("type", [])
        for name in [types] if isinstance(types, str) else types:
            if name not in self.TYPES:
                raise CheckerError(f"meta-schema {where}: unknown type {name}")
        if "pattern" in schema:
            pattern = schema["pattern"]
            if not (pattern.startswith("^") and pattern.endswith("$")):
                raise CheckerError(f"meta-schema {where}: a pattern must have ^ and $")
            # Python's $ also matches before a final newline: match the whole text instead.
            self.patterns[pattern] = re.compile(pattern[1:-1])
        for keyword in ("items", "additionalProperties", "propertyNames", "if", "then", "else",
                        "unevaluatedProperties"):
            if keyword in schema:
                self._load(schema[keyword], f"{where}/{keyword}")
        for keyword in ("allOf", "oneOf"):
            for i, child in enumerate(schema.get(keyword, [])):
                self._load(child, f"{where}/{keyword}/{i}")
        for name, child in schema.get("properties", {}).items():
            self._load(child, f"{where}/properties/{name}")

    def _target(self, ref: str) -> Any:
        name = ref.removeprefix("#/$defs/")
        if name == ref or name not in self.document["$defs"]:
            raise CheckerError(f"meta-schema: unknown reference {ref}")
        return self.document["$defs"][name]

    def check(self, value: Any, definition: str | None = None, where: str = "") -> list[Problem]:
        """Every place where `value` breaks the meta-schema, or its definition `definition`."""
        schema = self.document if definition is None else self._target(f"#/$defs/{definition}")
        problems: list[Problem] = []
        self._run(schema, value, where, problems)
        return problems

    def _run(self, schema: Any, value: Any, where: str, out: list[Problem]) -> set[str]:
        """Adds the problems to `out` and returns the object keys the schema looked at."""
        if isinstance(schema, bool):
            if not schema:
                out.append(Problem(where, "not allowed here"))
            return set()
        seen: set[str] = set()
        if "$ref" in schema:
            seen |= self._run(self._target(schema["$ref"]), value, where, out)
        for child in schema.get("allOf", []):
            seen |= self._run(child, value, where, out)
        if "oneOf" in schema:
            seen |= self._one_of(schema["oneOf"], value, where, out)
        if "if" in schema:
            failures: list[Problem] = []
            tested = self._run(schema["if"], value, where, failures)
            if not failures:
                seen |= tested
            branch = schema.get("else" if failures else "then", True)
            seen |= self._run(branch, value, where, out)
        self._scalar(schema, value, where, out)
        if isinstance(value, list):
            self._array(schema, value, where, out)
        if isinstance(value, dict):
            seen |= self._object(schema, value, where, out)
            if "unevaluatedProperties" in schema:
                for key in sorted(value.keys() - seen):
                    self._run(schema["unevaluatedProperties"], value[key], step(where, key), out)
                seen |= value.keys()
        return seen

    def _one_of(self, choices: list[Any], value: Any, where: str, out: list[Problem]) -> set[str]:
        matching = []
        for choice in choices:
            failures: list[Problem] = []
            seen = self._run(choice, value, where, failures)
            if not failures:
                matching.append(seen)
        if len(matching) == 1:
            return matching[0]
        names = [" and ".join(choice.get("required", ["?"])) for choice in choices]
        out.append(Problem(where, f"needs exactly one of: {', '.join(names)}"))
        return set()

    def _scalar(self, schema: dict[str, Any], value: Any, where: str, out: list[Problem]) -> None:
        def fail(message: str) -> None:
            out.append(Problem(where, message))

        if "type" in schema:
            types = schema["type"] if isinstance(schema["type"], list) else [schema["type"]]
            if not any(self.TYPES[name](value) for name in types):
                fail(f"must be of type {' or '.join(types)}")
        if "const" in schema and not json_equal(value, schema["const"]):
            fail(f"must be {show(schema['const'])}")
        if "enum" in schema and not any(json_equal(value, v) for v in schema["enum"]):
            fail(f"{show(value)} is not one of {', '.join(map(str, schema['enum']))}")
        if isinstance(value, str):
            if "maxLength" in schema and len(value) > schema["maxLength"]:
                fail(f"longer than {schema['maxLength']} characters")
            if "pattern" in schema and not self.patterns[schema["pattern"]].fullmatch(value):
                fail(f"{show(value)} does not have the right form")
        if is_number(value):
            if "minimum" in schema and value < schema["minimum"]:
                fail(f"must be at least {schema['minimum']}")
            if "maximum" in schema and value > schema["maximum"]:
                fail(f"must be at most {schema['maximum']}")
            if "exclusiveMinimum" in schema and value <= schema["exclusiveMinimum"]:
                fail(f"must be greater than {schema['exclusiveMinimum']}")

    def _array(self, schema: dict[str, Any], value: list[Any], where: str,
               out: list[Problem]) -> None:
        if len(value) < schema.get("minItems", 0):
            out.append(Problem(where, f"needs at least {schema['minItems']} items"))
        if "maxItems" in schema and len(value) > schema["maxItems"]:
            out.append(Problem(where, f"more than {schema['maxItems']} items"))
        if schema.get("uniqueItems") and has_duplicates(value):
            out.append(Problem(where, "has a repeated value"))
        if "items" in schema:
            for i, item in enumerate(value):
                self._run(schema["items"], item, step(where, i), out)

    def _object(self, schema: dict[str, Any], value: dict[str, Any], where: str,
                out: list[Problem]) -> set[str]:
        for key in schema.get("required", []):
            if key not in value:
                out.append(Problem(where, f"needs {key}"))
        for key, others in schema.get("dependentRequired", {}).items():
            for other in others:
                if key in value and other not in value:
                    out.append(Problem(where, f"{key} needs {other} next to it"))
        if len(value) < schema.get("minProperties", 0):
            out.append(Problem(where, "is empty"))
        if "maxProperties" in schema and len(value) > schema["maxProperties"]:
            out.append(Problem(where, f"more than {schema['maxProperties']} entries"))
        if "propertyNames" in schema:
            for key in value:
                self._run(schema["propertyNames"], key, step(where, key), out)
        known = schema.get("properties", {})
        for key, child in known.items():
            if key in value:
                self._run(child, value[key], step(where, key), out)
        seen = value.keys() & known.keys()
        if "additionalProperties" in schema:
            for key in sorted(value.keys() - known.keys()):
                self._run(schema["additionalProperties"], value[key], step(where, key), out)
            seen = set(value)
        return set(seen)


# --------------------------------------------------------------------------------------------
# Text rules (contract section 10)
# --------------------------------------------------------------------------------------------

URL_RE = re.compile(r"[A-Za-z]://")
WWW_RE = re.compile(r"(?:^|[^A-Za-z0-9])www\.")
TAG_RE = re.compile(r"<[A-Za-z/!?]")
BIDI_RE = re.compile("[\u202a-\u202e\u2066-\u2069]")


def is_control(ch: str) -> bool:
    return ch <= "\x1f" or "\x7f" <= ch <= "\x9f"


def text_problem(text: str, limit: int, newline: bool) -> str | None:
    """Why a schema text breaks the plain-text rules, or None."""
    if len(text) > limit:
        return f"longer than {limit} characters"
    if any(is_control(ch) and not (newline and ch == "\n") for ch in text):
        return "holds a control character"
    if URL_RE.search(text) or WWW_RE.search(text):
        return "looks like a link"
    if TAG_RE.search(text):
        return "looks like markup"
    if BIDI_RE.search(text):
        return "holds a bidirectional control character"
    return None


def check_text(text: str, where: str, *, long: bool) -> Iterator[Problem]:
    problem = text_problem(text, 1000 if long else 80, long)
    if problem:
        yield Problem(where, problem)


def check_keywords(words: list[str], where: str) -> Iterator[Problem]:
    for i, word in enumerate(words):
        problem = text_problem(word, 32, False)
        if problem:
            yield Problem(step(where, i), problem)


# --------------------------------------------------------------------------------------------
# Values against a node (contract sections 5.2 to 5.5 and 5.8)
# --------------------------------------------------------------------------------------------

COLOR_RE = re.compile(r"#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?")
MONITOR_RE = re.compile(r"[A-Za-z0-9_.-]{1,64}")
IDENTIFIER_RE = re.compile(r"[A-Za-z][A-Za-z0-9_-]*")
HYPRLAND_SEGMENT_RE = re.compile(r"[a-z]([a-z0-9_.-]*[a-z0-9_])?")
MONITOR_MODE_RE = re.compile(
    r"preferred|highres|highrr|[1-9][0-9]{0,4}x[1-9][0-9]{0,4}(@[1-9][0-9]{0,3}(\.[0-9]{1,3})?)?"
)
MONITOR_POSITION_RE = re.compile(r"auto(-(left|right|up|down))?|-?[0-9]{1,6}x-?[0-9]{1,6}")
KEY_RE = re.compile(r"[A-Za-z0-9_]{1,64}")
KEY_NUMBER_RE = re.compile(r"(code|mouse):([1-9][0-9]{0,4})")
# Codes of the keyboard's settings, with a `,` between them. A variant can be empty.
XKB_RES = {
    "xkb-layouts": re.compile(r"([A-Za-z0-9_-]{1,64}(,[A-Za-z0-9_-]{1,64})*)?"),
    "xkb-variants": re.compile(r"[A-Za-z0-9_-]{0,64}(,[A-Za-z0-9_-]{0,64})*"),
    "xkb-options": re.compile(r"([A-Za-z0-9_:+.-]{1,64}(,[A-Za-z0-9_:+.-]{1,64})*)?"),
}

# The modifiers of a key combination, in the one order they can have.
MODIFIERS = ("SUPER", "CTRL", "ALT", "SHIFT")
# No key: what Hyprland takes for a modifier, for every shortcut there is, or for any key.
NO_KEYS = frozenset(
    (*MODIFIERS, "CONTROL", "CAPS", "WIN", "LOGO", "META", *(f"MOD{i}" for i in range(1, 6)))
    + ("ALL", "CATCHALL")
)


def is_color(text: str, alpha: bool) -> bool:
    return bool(COLOR_RE.fullmatch(text)) and (
        alpha or len(text) == 7 or text[7:].lower() == "ff"
    )


def is_monitor_name(text: str) -> bool:
    return bool(MONITOR_RE.fullmatch(text)) and text not in (".", "..")


def is_hyprland_option(text: str) -> bool:
    segments = text.split(":")
    return len(text) <= 128 and len(segments) <= 8 and all(
        HYPRLAND_SEGMENT_RE.fullmatch(s) and "--" not in s and ".." not in s for s in segments
    )


def is_key_combination(text: str) -> bool:
    *modifiers, key = text.split(" + ")
    if modifiers != [m for m in MODIFIERS if m in modifiers]:
        return False
    if number := KEY_NUMBER_RE.fullmatch(key):
        return (272 if number[1] == "mouse" else 1) <= int(number[2]) <= 65535
    return bool(KEY_RE.fullmatch(key)) and key.upper() not in NO_KEYS


# Only a number at the start has a rule of its own: Hyprland 0.56 crashes with one that does not fit
# in 32 bits, and cuts spaces and the word `silent` around it before it reads the number.
def is_workspace(text: str) -> bool:
    number = re.match(r"[ \t\n]*([0-9]+)(?![^ \t\n])", text)
    if not number:
        return True
    return number[1][0] != "0" and len(number[1]) <= 10 and int(number[1]) <= 2147483647


# Letters, marks and symbols for Unicode, but nothing on the screen.
BLANK_RANGES = (
    (0x034F, 0x034F), (0x115F, 0x1160), (0x17B4, 0x17B5), (0x180B, 0x180F), (0x2800, 0x2800),
    (0x3164, 0x3164), (0xFE00, 0xFE0F), (0xFFA0, 0xFFA0), (0xFFFC, 0xFFFC), (0x13441, 0x13442),
    (0x16FE4, 0x16FE4), (0x1D159, 0x1D159), (0xE0100, 0xE01EF),
)


def shows_on_screen(ch: str) -> bool:
    if ch == " ":
        return True
    return unicodedata.category(ch)[0] not in "ZC" \
        and not any(first <= ord(ch) <= last for first, last in BLANK_RANGES)


# Hyprland reads what is between a `[` at the start and the next `]` as rules for the window.
def is_command_form(text: str) -> bool:
    return text[:1] not in ("", " ", "[") and text[-1] != " "


def is_line(text: str, limit: int) -> bool:
    return 0 < len(text) <= limit and not any(is_control(ch) for ch in text)


def is_input_device(text: str) -> bool:
    return is_line(text, 128) and not any(ch in " ," or "A" <= ch <= "Z" for ch in text)


def is_global_shortcut(text: str) -> bool:
    app, _, name = text.partition(":")
    return is_line(text, 256) and bool(app) and bool(name)


def is_environment_value(text: str) -> bool:
    return is_line(text, 256) and "/" not in text


def matches_format(text: str, name: str | None, alpha: bool = True) -> bool:
    if name == "color":
        return is_color(text, alpha)
    if name == "monitor":
        return is_monitor_name(text)
    if name == "identifier":
        return bool(IDENTIFIER_RE.fullmatch(text))
    if name == "monitor-mode":
        return bool(MONITOR_MODE_RE.fullmatch(text))
    if name == "monitor-position":
        return bool(MONITOR_POSITION_RE.fullmatch(text))
    if name in XKB_RES:
        return bool(XKB_RES[name].fullmatch(text))
    checks = {
        "hyprland-option": is_hyprland_option,
        "key-combination": is_key_combination,
        "workspace": is_workspace,
        "input-device": is_input_device,
        "global-shortcut": is_global_shortcut,
        "environment-value": is_environment_value,
        "command": is_command_form,
    }
    if name in checks:
        return checks[name](text)
    return True  # the other formats have no syntax of their own


def wrong_xkb_format(formats: list[str | None]) -> tuple[int, str] | None:
    """Which of the nodes that are together, the fields of a group or the options of a section,
    breaks the rule about the `xkb-` formats (section 5.3), and why."""
    for i, name in enumerate(formats):
        if name in XKB_RES and name in formats[:i]:
            return i, f"another one here has the format {name}"
    if "xkb-variants" in formats and "xkb-layouts" not in formats:
        return formats.index("xkb-variants"), "needs one with the format xkb-layouts next to it"
    return None


def fold(text: str) -> str:
    """ASCII case folding, and nothing else."""
    return "".join(ch.lower() if "A" <= ch <= "Z" else ch for ch in text)


Path_ = tuple[Any, ...]
Issue = tuple[Path_, str]  # where inside the value, and the issue code of ui-bridge section 9.4


def string_issue(text: str, rules: dict[str, Any], format_name: str | None) -> str | None:
    is_command = format_name == "command"
    if not all(shows_on_screen(ch) for ch in text) if is_command \
            else any(is_control(ch) and ch not in "\t\n" for ch in text):
        return "BadCharacter"
    if len(text) < max(rules.get("minLength", 0), 1 if is_command else 0):
        return "TooShort"
    if len(text) > min(rules.get("maxLength", MAX_STRING_LENGTH),
                       MAX_COMMAND_LENGTH if is_command else MAX_STRING_LENGTH):
        return "TooLong"
    if not matches_format(text, format_name, rules.get("x-alpha", True)):
        return "BadFormat"
    return None


def number_issue(value: Any, rules: dict[str, Any], integer: bool) -> str | None:
    if not is_number(value) or (integer and not is_whole(value)):
        return "WrongType"
    if integer and value < -MAX_SAFE_INTEGER:
        return "BelowMinimum"
    if integer and value > MAX_SAFE_INTEGER:
        return "AboveMaximum"
    if value < rules.get("minimum", -math.inf) or value <= rules.get("exclusiveMinimum", -math.inf):
        return "BelowMinimum"
    if value > rules.get("maximum", math.inf) or value >= rules.get("exclusiveMaximum", math.inf):
        return "AboveMaximum"
    return None


def picked_type(node: dict[str, Any], value: Any) -> str | None:
    """The type `value` is checked as: `type`, or the x-anyType name it picks (section 5.8)."""
    if "type" in node:
        return node["type"]
    names = node["x-anyType"]
    if isinstance(value, bool):
        name = "boolean"
    elif is_number(value):
        name = "integer" if is_whole(value) and "integer" in names else "number"
    elif isinstance(value, str):
        name = "string"
    elif isinstance(value, list):
        name = "array-of-string"
    else:
        return None
    return name if name in names else None


def scalar_issue(node: dict[str, Any], kind: str | None, value: Any) -> str | None:
    """The first problem of a value checked as the scalar type `kind`, `enum` included."""
    code: str | None = "WrongType"
    if kind == "boolean" and isinstance(value, bool):
        code = None
    elif kind in ("integer", "number"):
        code = number_issue(value, node, kind == "integer")
    elif kind == "string" and isinstance(value, str):
        code = string_issue(value, node, node.get("format"))
    if code is None and "enum" in node and not any(json_equal(value, v) for v in node["enum"]):
        ignore_case = node.get("x-enumCaseInsensitive", False)
        if not ignore_case or fold(value) not in map(fold, node["enum"]):
            code = "NotAllowed"
    return code


class Values:
    """Checks values against nodes, with the file's `$defs`."""

    def __init__(self, defs: dict[str, Any]):
        self.defs = defs

    def can_resolve(self, node: dict[str, Any]) -> bool:
        return "$ref" not in node or node["$ref"].removeprefix("#/$defs/") in self.defs

    def resolve(self, node: dict[str, Any]) -> dict[str, Any]:
        return self.defs[node["$ref"].removeprefix("#/$defs/")] if "$ref" in node else node

    def format_of(self, node: dict[str, Any]) -> str | None:
        return self.resolve(node).get("format") if self.can_resolve(node) else None

    def issues(self, node: dict[str, Any], value: Any, at: Path_ = (), *,
               is_default: bool = False) -> Iterator[Issue]:
        """Every problem of `value`, in the order the core reports them.

        A default is checked more strictly than a value from the target's file: a group in it may
        only set fields the schema lists.
        """
        node = self.resolve(node)
        kind = picked_type(node, value)
        if kind == "array":
            yield from self._list(node, value, at, is_default)
        elif kind == "object" and "properties" in node:
            yield from self._group(node, value, at, is_default)
        elif kind == "object":
            yield from self._map(node, value, at, is_default)
        elif kind == "array-of-string":
            yield from self._strings(node, value, at)
        else:
            code = scalar_issue(node, kind, value)
            if code:
                yield at, code

    @staticmethod
    def _count(value: Any, low: int, high: int, few: str, many: str) -> str | None:
        if len(value) < low:
            return few
        return many if len(value) > high else None

    def _strings(self, node: dict[str, Any], value: list[Any], at: Path_) -> Iterator[Issue]:
        count = self._count(value, node.get("minItems", 0), node["maxItems"], "TooFewItems",
                            "TooManyItems")
        if count:
            yield at, count
        if count == "TooManyItems":
            return
        for i, item in enumerate(value):
            code = string_issue(item, node, None) if isinstance(item, str) else "WrongType"
            if code:
                yield (*at, i), code

    def _list(self, node: dict[str, Any], value: Any, at: Path_,
              is_default: bool) -> Iterator[Issue]:
        if not isinstance(value, list):
            yield at, "WrongType"
            return
        count = self._count(value, node.get("minItems", 0), node["maxItems"], "TooFewItems",
                            "TooManyItems")
        if count:
            yield at, count
        if count == "TooManyItems":
            return
        for i, item in enumerate(value):
            yield from self.issues(node["items"], item, (*at, i), is_default=is_default)
        if node.get("uniqueItems"):
            earlier: set[tuple[bool, Any]] = set()
            for i, item in enumerate(value):
                if isinstance(item, (list, dict)) or item is None:
                    continue  # reported above: the items are scalars
                key = (isinstance(item, bool), item)
                if key in earlier:
                    yield (*at, i), "DuplicateItem"
                earlier.add(key)
        if "x-uniqueBy" in node:
            things: set[tuple[Any, ...]] = set()
            for i, item in enumerate(value):
                thing = self._identity(node, item)
                if thing is not None and thing in things:
                    yield (*at, i), "DuplicateItem"
                things.add(thing or ())

    def _identity(self, node: dict[str, Any], item: Any) -> tuple[Any, ...] | None:
        """What the item has in the fields of x-uniqueBy, or None when a type there is wrong."""
        if not isinstance(item, dict):
            return None
        fields = self.resolve(node["items"])["properties"]
        found: list[Any] = []
        for name in node["x-uniqueBy"]:
            shape = self.resolve(fields[name])
            value = item.get(name, fields[name].get("default", shape.get("default")))
            if isinstance(value, (list, dict)) or (name in item and value is None):
                return None
            if isinstance(value, str) and (shape.get("format") == "key-combination"
                                           or shape.get("x-enumCaseInsensitive")):
                value = fold(value)
            found.append((isinstance(value, bool), value))
        return tuple(found)

    def _group(self, node: dict[str, Any], value: Any, at: Path_,
               is_default: bool) -> Iterator[Issue]:
        if not isinstance(value, dict):
            yield at, "WrongType"
            return
        for name, item in value.items():
            if name in node["properties"]:
                yield from self.issues(node["properties"][name], item, (*at, name),
                                       is_default=is_default)
        for name in node.get("x-order", node["properties"]):
            if name in node.get("required", []) and name not in value:
                yield (*at, name), "MissingField"
        if is_default:
            for name in sorted(value.keys() - node["properties"].keys()):
                yield (*at, name), "a field the schema does not list"

    def _map(self, node: dict[str, Any], value: Any, at: Path_,
             is_default: bool) -> Iterator[Issue]:
        if not isinstance(value, dict):
            yield at, "WrongType"
            return
        count = self._count(value, node.get("minProperties", 0), node["maxProperties"],
                            "TooFewEntries", "TooManyEntries")
        if count:
            yield at, count
        if count == "TooManyEntries":
            return
        names = node.get("propertyNames", {})
        for key, item in value.items():
            if string_issue(key, names, names.get("format", "identifier")):
                yield (*at, key), "BadKey"
            yield from self.issues(node["additionalProperties"], item, (*at, key),
                                   is_default=is_default)


# --------------------------------------------------------------------------------------------
# Nodes (contract section 5)
# --------------------------------------------------------------------------------------------

ANY_TYPE_KEYWORDS = {
    **dict.fromkeys(("minimum", "maximum", "exclusiveMinimum", "exclusiveMaximum", "x-unit",
                     "x-step"), ("integer", "number")),
    **dict.fromkeys(("minLength", "maxLength"), ("string", "array-of-string")),
    **dict.fromkeys(("minItems", "maxItems", "x-ordered"), ("array-of-string",)),
}


def leaves_a_number(node: dict[str, Any], integer: bool, number: bool) -> bool:
    """Whether the bounds leave a value of the listed types, as the core's boundsLeaveAValue()."""
    if integer:
        low, high = -MAX_SAFE_INTEGER, MAX_SAFE_INTEGER
        if "minimum" in node:
            low = max(low, math.ceil(node["minimum"]))
        if "exclusiveMinimum" in node:
            low = max(low, math.floor(node["exclusiveMinimum"]) + 1)
        if "maximum" in node:
            high = min(high, math.floor(node["maximum"]))
        if "exclusiveMaximum" in node:
            high = min(high, math.ceil(node["exclusiveMaximum"]) - 1)
        if low <= high:
            return True
    if number:
        low, high = -sys.float_info.max, sys.float_info.max
        if "minimum" in node:
            low = float(node["minimum"])
        if "exclusiveMinimum" in node:
            low = math.nextafter(float(node["exclusiveMinimum"]), math.inf)
        if "maximum" in node:
            high = float(node["maximum"])
        if "exclusiveMaximum" in node:
            high = math.nextafter(float(node["exclusiveMaximum"]), -math.inf)
        if integer:  # only a value with a fractional part is checked as a number
            edge = math.nextafter(2.0**52, 0)
            low, high = max(low, -edge), min(high, edge)
            return low <= high and (not low.is_integer() or low < high)
        return low <= high
    return not integer


def compared_values(condition: dict[str, Any], node: dict[str, Any], name: str,
                    where: str) -> Iterator[Problem]:
    """The values that a condition compares with `name`, which `node` describes (section 8)."""
    for key in ("equals", "notEquals", "in", "notIn"):
        if key not in condition:
            continue
        for value in condition[key] if key in ("in", "notIn") else [condition[key]]:
            right_type = {
                "boolean": isinstance(value, bool),
                "integer": is_whole(value),
                "number": is_number(value),
                "string": isinstance(value, str),
            }[node["type"]]
            if not right_type:
                yield Problem(step(where, key), f"{show(value)} is not a value of {name}")
            elif "enum" in node and not any(json_equal(value, v) for v in node["enum"]):
                yield Problem(step(where, key), f"{show(value)} is not in the enum of {name}")


class Nodes:
    """The rules of value nodes that the meta-schema cannot express."""

    def __init__(self, defs: dict[str, Any]):
        self.defs = defs
        self.values = Values(defs)

    def check(self, node: dict[str, Any], where: str, *, in_defs: bool = False,
              depth: int = 0) -> Iterator[Problem]:
        yield from self._texts(node, where)
        if "$ref" in node and "field" in node.get("x-when", {}):
            yield Problem(step(where, "x-when"), "not allowed next to $ref")
            return
        if "$ref" in node:
            if in_defs:
                yield Problem(where, "a $ref inside $defs")
                return
            name = node["$ref"].removeprefix("#/$defs/")
            if name not in self.defs:
                yield Problem(where, f"no $defs entry {show(name)}")
                return
            if depth + self.levels(self.defs[name]) > MAX_NESTING:
                yield Problem(where, f"lists, groups and maps nested more than {MAX_NESTING} deep")
                return
        else:
            shape = list(self._shape(node, where, in_defs, depth))
            yield from shape
            if shape:
                return  # the default cannot be checked against a broken node
        if "default" in node:
            for at, code in self.values.issues(node, node["default"], is_default=True):
                place = step(where, "default")
                for part in at:
                    place = step(place, part)
                yield Problem(place, f"the default is not valid: {code}")

    @staticmethod
    def _texts(node: dict[str, Any], where: str) -> Iterator[Problem]:
        for key, long in (("title", False), ("description", True), ("$comment", True)):
            if key in node:
                yield from check_text(node[key], step(where, key), long=long)
        for key, long in (("x-enumLabels", False), ("x-enumDescriptions", True)):
            for i, text in enumerate(node.get(key, [])):
                yield from check_text(text, step(step(where, key), i), long=long)

    def levels(self, node: dict[str, Any]) -> int:
        """How many lists, groups and maps the node holds on its deepest path (section 5.5)."""
        node = self.values.resolve(node)
        if "x-anyType" in node:
            return int("array-of-string" in node["x-anyType"])
        children = [*node.get("properties", {}).values()]
        children += [node[key] for key in ("items", "additionalProperties") if key in node]
        if not children:
            return 0
        return 1 + max(self.levels(child) for child in children)

    def _shape(self, node: dict[str, Any], where: str, in_defs: bool,
               depth: int) -> Iterator[Problem]:
        types = node.get("x-anyType", [node.get("type")])
        if "x-anyType" in node:
            for keyword, needed in ANY_TYPE_KEYWORDS.items():
                if keyword in node and not set(needed) & set(types):
                    yield Problem(step(where, keyword), "fits none of the types in x-anyType")
            if "array-of-string" in types and "maxItems" not in node:
                yield Problem(where, "needs maxItems, because x-anyType lists array-of-string")
            if node.get("x-executes") is not None and not set(types) <= {"string",
                                                                         "array-of-string"}:
                yield Problem(step(where, "x-executes"),
                              "only allowed when x-anyType lists just string and array-of-string")
        if (types[0] in ("array", "object") or "array-of-string" in types) and depth >= MAX_NESTING:
            yield Problem(where, f"lists, groups and maps nested more than {MAX_NESTING} deep")
            return
        yield from self._bounds(node, types, where)
        if "x-alpha" in node and node.get("format") != "color":
            yield Problem(step(where, "x-alpha"), "only allowed with format color")
        if "enum" in node:
            yield from self._enum(node, where)
        if node.get("type") == "array":
            yield from self.check(node["items"], step(where, "items"), in_defs=in_defs,
                                  depth=depth + 1)
            yield from self._list(node, where)
        elif "properties" in node:
            for name, child in node["properties"].items():
                yield from self.check(child, step(step(where, "properties"), name),
                                      in_defs=in_defs, depth=depth + 1)
            yield from self._group(node, where)
        elif "additionalProperties" in node:
            yield from self.check(node["additionalProperties"],
                                  step(where, "additionalProperties"), in_defs=in_defs,
                                  depth=depth + 1)

    @staticmethod
    def _bounds(node: dict[str, Any], types: list[Any], where: str) -> Iterator[Problem]:
        for plain, exclusive in (("minimum", "exclusiveMinimum"), ("maximum", "exclusiveMaximum")):
            if plain in node and exclusive in node:
                yield Problem(step(where, exclusive), f"cannot stand next to {plain}")
                return
        if {"integer", "number"} & set(types):
            if not leaves_a_number(node, "integer" in types, "number" in types):
                yield Problem(where, "the bounds leave no valid value")
        for rules, place in ((node, where),
                             (node.get("propertyNames", {}), step(where, "propertyNames"))):
            longest = MAX_COMMAND_LENGTH if rules.get("format") == "command" else MAX_STRING_LENGTH
            if rules.get("minLength", 0) > longest:
                yield Problem(step(place, "minLength"), f"greater than {longest}")
                continue
            for low, high, limit in (("minLength", "maxLength", MAX_STRING_LENGTH),
                                     ("minItems", "maxItems", None),
                                     ("minProperties", "maxProperties", None)):
                if low in rules and rules[low] > rules.get(high, limit or math.inf):
                    yield Problem(step(place, low), f"greater than {high}")

    @staticmethod
    def _enum(node: dict[str, Any], where: str) -> Iterator[Problem]:
        values = node["enum"]
        rules = {key: value for key, value in node.items() if key != "enum"}
        for i, value in enumerate(values):
            code = scalar_issue(rules, node["type"], value)
            if code:
                yield Problem(step(step(where, "enum"), i), f"not valid for the option: {code}")
        folded = [fold(v) for v in values] if node.get("x-enumCaseInsensitive") else values
        if has_duplicates(folded):
            yield Problem(step(where, "enum"), "has a repeated value")
        for key in ("x-enumLabels", "x-enumDescriptions"):
            if key in node and len(node[key]) != len(values):
                yield Problem(step(where, key), "must be as long as enum")

    def _list(self, node: dict[str, Any], where: str) -> Iterator[Problem]:
        if not self.values.can_resolve(node["items"]):
            return  # already reported
        items = self.values.resolve(node["items"])
        scalar = (items.get("type") not in ("array", "object")
                  and "array-of-string" not in items.get("x-anyType", []))
        if "uniqueItems" in node and not scalar:
            yield Problem(step(where, "uniqueItems"), "only allowed on a list of scalars")
        if "x-executes" in node and items.get("type") != "string":
            yield Problem(step(where, "x-executes"), "only allowed on a list of strings")
        if "x-itemKey" in node:
            place = step(where, "x-itemKey")
            key = node["x-itemKey"]
            if "properties" not in items:
                yield Problem(place, "only allowed on a list of groups")
            elif key not in items["properties"] or key not in items.get("required", []):
                yield Problem(place, "must name a required field of the items")
            else:
                named = items["properties"][key]
                if self.values.can_resolve(named) \
                        and self.values.resolve(named).get("type") not in ("string", "integer"):
                    yield Problem(place, "must name a string or integer field")
        if "x-uniqueBy" in node:
            place = step(where, "x-uniqueBy")
            if "properties" not in items:
                yield Problem(place, "only allowed on a list of groups")
                return
            for name in node["x-uniqueBy"]:
                if not self._is_single(items["properties"].get(name)):
                    yield Problem(place, f"{show(name)} is no field with a single value")

    def _is_single(self, node: dict[str, Any] | None) -> bool:
        """Whether the node is there and holds a single value of one known type."""
        return node is not None and self.values.can_resolve(node) and self.values.resolve(
            node).get("type") in ("boolean", "integer", "number", "string")

    def _field_condition(self, node: dict[str, Any], name: str, where: str) -> Iterator[Problem]:
        """The x-when of a field (contract section 5.5)."""
        condition = node["properties"][name]["x-when"]
        if name in node.get("required", []):
            yield Problem(where, "not allowed on a required field")
            return
        order = node.get("x-order", list(node["properties"]))
        other = condition["field"]
        if other not in order or name not in order or order.index(other) >= order.index(name) \
                or not self._is_single(node["properties"][other]):
            yield Problem(step(where, "field"), "must name an earlier field with a single value")
            return
        yield from compared_values(condition, self.values.resolve(node["properties"][other]),
                                   other, where)

    def _group(self, node: dict[str, Any], where: str) -> Iterator[Problem]:
        names = node["properties"].keys()
        for name, child in node["properties"].items():
            if "x-when" in child:
                yield from self._field_condition(
                    node, name, step(step(step(where, "properties"), name), "x-when"))
        formats = [self.values.format_of(child) for child in node["properties"].values()]
        if wrong := wrong_xkb_format(formats):
            yield Problem(step(step(where, "properties"), list(names)[wrong[0]]), wrong[1])
        for key in ("required", "x-order"):
            listed = node.get(key, [])
            if len(set(listed)) != len(listed):
                yield Problem(step(where, key), "has a repeated name")
            if not set(listed) <= names:
                yield Problem(step(where, key), "names a field that is not in properties")
        if len(names) >= 2 and "x-order" not in node:
            yield Problem(where, "needs x-order, because it has two or more fields")
        elif "x-order" in node and set(node["x-order"]) < names:
            yield Problem(step(where, "x-order"), "does not list every field")

    def below(self, node: dict[str, Any]) -> Iterator[dict[str, Any]]:
        """The node and every node below it, with `$ref` resolved.

        Nothing for a `$ref` to an entry that $defs does not have: check() reports it.
        """
        if not self.values.can_resolve(node):
            return
        node = self.values.resolve(node)
        yield node
        for child in node.get("properties", {}).values():
            yield from self.below(child)
        for key in ("items", "additionalProperties"):
            if key in node:
                yield from self.below(node[key])


# --------------------------------------------------------------------------------------------
# Paths in the target's files (contract section 9.2)
# --------------------------------------------------------------------------------------------


def paths_overlap(a: list[str], b: list[str]) -> bool:
    """Whether two paths with the same path root overlap.

    True when one is equal to the other or the start of it, and also when one has {monitor} where
    the other has a name, with the same segments before: the table that holds {monitor} holds
    only monitors.
    """
    for x, y in zip(a, b):
        if x != y:
            return MONITOR_PLACEHOLDER in (x, y)
    return True


class PathTree:
    """Every binding path of one path root, to find overlaps without comparing every pair."""

    def __init__(self) -> None:
        self.children: dict[str, PathTree] = {}
        self.owner: str | None = None  # the option whose path ends here

    def any_owner(self) -> str:
        node = self
        while node.owner is None:
            node = next(iter(node.children.values()))
        return node.owner

    def add(self, path: list[str], owner: str) -> str | None:
        """Adds a path. Returns the option it overlaps with, and then adds nothing."""
        node = self
        for i, segment in enumerate(path):
            if node.owner is not None:
                return node.owner
            if segment not in node.children:
                if node.children and (segment == MONITOR_PLACEHOLDER
                                      or MONITOR_PLACEHOLDER in node.children):
                    return node.any_owner()
                for rest in path[i:]:
                    node.children[rest] = PathTree()
                    node = node.children[rest]
                node.owner = owner
                return None
            node = node.children[segment]
        return node.any_owner()


# --------------------------------------------------------------------------------------------
# Versions
# --------------------------------------------------------------------------------------------

Version = tuple[int, int, int]


def parse_version(text: str) -> Version | None:
    """The version, or None when a part is above the limit. The form is already checked."""
    if any(len(part) > 10 for part in text.split(".")):
        return None
    major, minor, patch = (int(part) for part in text.split("."))
    return None if max(major, minor, patch) > MAX_VERSION_PART else (major, minor, patch)


# --------------------------------------------------------------------------------------------
# A schema file
# --------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class BoundPlace:
    """Where an option is stored for one scope."""

    option: str
    scope: str
    root: str  # the path root of its location
    path: list[str]
    command: bool  # the option holds a command somewhere in its value

    def meets(self, root: str | None, path: list[str]) -> bool:
        return self.root == root and paths_overlap(self.path, path)


@dataclass
class SchemaFile:
    """What the target needs to know about one of its files, after the file was checked."""

    name: str
    document: dict[str, Any] | None = None  # only when the structure is right
    places: list[BoundPlace] = field(default_factory=list)  # as document
    low: Version | None = None
    high: Version | None = None
    problems: list[Problem] = field(default_factory=list)


# An option called `target` would make the translation key `target:title` ambiguous (section 3).
RESERVED_OPTION_IDS = ("target", "group")


class DocumentChecker:
    """The rules about a whole schema file. The structure is already checked."""

    def __init__(self, document: dict[str, Any], locations: dict[str, dict[str, str]]):
        self.document = document
        self.locations = locations
        self.options: dict[str, Any] = document["options"]
        self.bindings: dict[str, Any] = document["storage"]["bindings"]
        self.defs: dict[str, Any] = document.get("$defs", {})
        self.nodes = Nodes(self.defs)
        self.low: Version | None = None
        self.high: Version | None = None

    def check(self) -> Iterator[Problem]:
        yield from check_text(self.document["title"], "/title", long=False)
        yield from self._versions()
        broken = False
        for name, node in self.defs.items():
            for problem in self.nodes.check(node, step("/$defs", name), in_defs=True):
                broken = True
                yield problem
        if broken:
            return  # nothing that uses a broken definition can be checked
        for name, option in self.options.items():
            if name in RESERVED_OPTION_IDS:
                yield Problem(step("/options", name), "a reserved word: translation keys start "
                                                      "with it, so an option can't have it as id")
            for problem in self.nodes.check(option, step("/options", name)):
                broken = True
                yield problem
        yield from self._groups()
        if broken:
            return
        for name, option in self.options.items():
            yield from self._option(option, step("/options", name))
        yield from self._condition_cycles()
        yield from self._bindings()
        yield from self._migrations()

    # Versions (section 11)

    def _version(self, text: str, where: str, out: list[Problem]) -> Version | None:
        version = parse_version(text)
        if version is None:
            out.append(Problem(where, f"a version part is above {MAX_VERSION_PART}"))
        return version

    def _versions(self) -> Iterator[Problem]:
        versions = self.document["versions"]
        problems: list[Problem] = []
        self.low = self._version(versions["min"], "/versions/min", problems)
        if versions["max"] is not None:
            self.high = self._version(versions["max"], "/versions/max", problems)
        yield from problems
        if self.low and self.high and self.high <= self.low:
            yield Problem("/versions/max", "must be greater than min")

    # Pages and sections (section 6)

    def _groups(self) -> Iterator[Problem]:
        pages: set[str] = set()
        placed: set[str] = set()
        for i, page in enumerate(self.document["groups"]):
            where = step("/groups", i)
            if page["id"] in pages:
                yield Problem(where, f"repeated page id {page['id']}")
            pages.add(page["id"])
            yield from self._page_texts(page, where)
            sections: set[str] = set()
            for j, section in enumerate(page["sections"]):
                place = step(step(where, "sections"), j)
                if section["id"] in sections:
                    yield Problem(place, f"repeated section id {section['id']}")
                sections.add(section["id"])
                yield from self._page_texts(section, place)
                for k, option in enumerate(section["options"]):
                    entry = step(step(place, "options"), k)
                    if option not in self.options:
                        yield Problem(entry, f"unknown option {option}")
                    elif option in placed:
                        yield Problem(entry, f"option {option} is already in a section")
                    placed.add(option)
                formats = [self.nodes.values.format_of(self.options.get(option, {}))
                           for option in section["options"]]
                if wrong := wrong_xkb_format(formats):
                    yield Problem(step(step(place, "options"), wrong[0]), wrong[1])
        for option in sorted(self.options.keys() - placed):
            yield Problem(step("/options", option), "is in no section")

    @staticmethod
    def _page_texts(item: dict[str, Any], where: str) -> Iterator[Problem]:
        for key, long in (("title", False), ("description", True)):
            if key in item:
                yield from check_text(item[key], step(where, key), long=long)

    # A command that the user chooses (section 5.3): only in the items of the option's own list, and
    # never one in the schema itself.

    def _commands(self, option: dict[str, Any]) -> int:
        return sum(node.get("format") == "command" for node in self.nodes.below(option))

    def _command(self, option: dict[str, Any], where: str) -> Iterator[Problem]:
        count = self._commands(option)
        if count == 0:
            return
        values = self.nodes.values
        items = values.resolve(option).get("items", {})
        item = values.resolve(items) if values.can_resolve(items) else {}
        fields = {name: child for name, child in item.get("properties", {}).items()
                  if values.format_of(child) == "command"}
        if len(fields) != 1 or count != 1:
            yield Problem(where, "a command can only be one field of the items of an option's list")
            return
        name, child = next(iter(fields.items()))
        both = (child, values.resolve(child))
        defaults = [*option.get("default", values.resolve(option).get("default", [])),
                    items.get("default", item.get("default", {}))]
        if any("default" in node or "enum" in node or node.get("x-executes") for node in both) \
                or any(name in value for value in defaults if isinstance(value, dict)):
            yield Problem(where, "a schema never has a command itself")
        elif option.get("x-sensitive") or option.get("x-tryFirst") \
                or "monitor" in option.get("x-scopes", []):
            yield Problem(where, "the user has to see a command and confirm it, so it can't be "
                                 "sensitive, tried first or set for one monitor")

    # The keywords of an option's root (sections 4, 8 and 11.2)

    def _option(self, option: dict[str, Any], where: str) -> Iterator[Problem]:
        yield from check_keywords(option.get("x-keywords", []), step(where, "x-keywords"))
        yield from self._since_until(option, where)
        if option.get("x-tryFirst") and "monitor" in option.get("x-scopes", []):
            yield Problem(step(where, "x-tryFirst"), "only allowed with just the global scope")
        yield from self._command(option, where)
        if "x-deprecation" in option:
            place = step(where, "x-deprecation")
            if option.get("deprecated") is not True:
                yield Problem(place, "only allowed with deprecated true")
            deprecation = option["x-deprecation"]
            if "message" in deprecation:
                yield from check_text(deprecation["message"], step(place, "message"), long=True)
            if "replacement" in deprecation and deprecation["replacement"] not in self.options:
                yield Problem(step(place, "replacement"), "names no option of this file")
        if "x-when" in option:
            yield from self._condition(option["x-when"], step(where, "x-when"), 1)
        if "x-whenHint" in option:
            place = step(where, "x-whenHint")
            if "x-when" not in option:
                yield Problem(place, "only allowed next to x-when")
            yield from check_text(option["x-whenHint"], place, long=True)

    def _since_until(self, option: dict[str, Any], where: str) -> Iterator[Problem]:
        problems: list[Problem] = []
        found: dict[str, Version | None] = {
            key: self._version(option[key], step(where, key), problems)
            for key in ("x-since", "x-until") if key in option
        }
        yield from problems
        since, until = found.get("x-since"), found.get("x-until")
        if since and self.low and (since < self.low or (self.high and since >= self.high)):
            yield Problem(step(where, "x-since"), "outside the version range of the file")
        if until and self.low and (until <= self.low or (self.high and until > self.high)):
            yield Problem(step(where, "x-until"), "outside the version range of the file")
        if since and until and since >= until:
            yield Problem(step(where, "x-since"), "must be less than x-until")

    # Conditions (section 8)

    def _condition(self, condition: dict[str, Any], where: str, depth: int) -> Iterator[Problem]:
        if depth > MAX_CONDITION_DEPTH:
            yield Problem(where, f"conditions nested more than {MAX_CONDITION_DEPTH} levels")
            return
        for key in ("all", "any"):
            for i, child in enumerate(condition.get(key, [])):
                yield from self._condition(child, step(step(where, key), i), depth + 1)
        if "option" not in condition:
            return
        name = condition["option"]
        if name not in self.options:
            yield Problem(where, f"unknown option {name}")
            return
        node = self.nodes.values.resolve(self.options[name])
        kind = node.get("type")
        if kind not in ("boolean", "integer", "number", "string"):
            yield Problem(where, f"cannot depend on {name}: it does not hold a single value")
            return
        if self.options[name].get("x-defaultFromTarget"):
            yield Problem(where, f"cannot depend on {name}: the target works out its default")
        yield from compared_values(condition, node, name, where)

    @staticmethod
    def _depends_on(condition: dict[str, Any]) -> Iterator[str]:
        if "option" in condition:
            yield condition["option"]
        for child in (*condition.get("all", []), *condition.get("any", [])):
            yield from DocumentChecker._depends_on(child)

    def _condition_cycles(self) -> Iterator[Problem]:
        """Removes options that depend on nothing left; what stays is in a cycle or needs one."""
        waiting = {
            name: {d for d in self._depends_on(option["x-when"]) if d in self.options}
            for name, option in self.options.items() if "x-when" in option
        }
        while free := [name for name, on in waiting.items() if not on & waiting.keys()]:
            for name in free:
                del waiting[name]
        for name in waiting:
            yield Problem(step(step("/options", name), "x-when"),
                          "is part of a cycle of conditions, or depends on one")

    # Bindings (section 9)

    def _bindings(self) -> Iterator[Problem]:
        trees: dict[str, PathTree] = {}
        for name in sorted(self.options.keys() - self.bindings.keys()):
            yield Problem(step("/options", name), "has no binding")
        for name, binding in self.bindings.items():
            where = step("/storage/bindings", name)
            if name not in self.options:
                yield Problem(where, "is not an option of this file")
                continue
            option = self.options[name]
            scopes = option.get("x-scopes", ["global"])
            places = {scope: binding[scope] for scope in ("global", "monitor") if scope in binding}
            if places.keys() != set(scopes):
                yield Problem(where, f"needs one entry for each scope: {', '.join(scopes)}")
            for scope, place in places.items():
                yield from self._place(name, option, scope, place, step(where, scope), trees)
            yield from self._color_encoding(option, binding, where)

    def _location(self, place: dict[str, Any], where: str) -> Iterator[Problem]:
        """The rules shared by bindings and migrations."""
        location = self.locations.get(place["location"])
        if location is None:
            yield Problem(step(where, "location"),
                          f"the module of this target has no location {place['location']}")
        elif location["format"] == "lua":
            for segment in place["path"]:
                if segment != MONITOR_PLACEHOLDER and not is_lua_name(segment):
                    yield Problem(step(where, "path"), f"{segment} is not a plain Lua name")

    def _place(self, name: str, option: dict[str, Any], scope: str, place: dict[str, Any],
               where: str, trees: dict[str, PathTree]) -> Iterator[Problem]:
        path = place["path"]
        yield from self._location(place, where)
        location = self.locations.get(place["location"])
        if location is None:
            return
        if location["scope"] != scope:
            yield Problem(step(where, "location"),
                          f"is a location for the {location['scope']} scope")
            return
        if (option.get("x-tryFirst") or self._commands(option)) and not location.get("joins"):
            yield Problem(step(where, "location"),
                          "does not join, so x-tryFirst and commands are not allowed")
            return
        in_keys = location.get("monitorsIn") == "keys"
        if path.count(MONITOR_PLACEHOLDER) != (1 if in_keys else 0):
            yield Problem(step(where, "path"),
                          f"needs {MONITOR_PLACEHOLDER} exactly once" if in_keys else
                          f"{MONITOR_PLACEHOLDER} is only for locations with monitors in keys")
            return
        if location["format"] == "lua":
            for node in self.nodes.below(option):
                for field_name in node.get("properties", {}):
                    if not is_lua_name(field_name):
                        yield Problem(where, f"the field {field_name} is not a plain Lua name")
        other = trees.setdefault(location["pathRoot"], PathTree()).add(path, name)
        if other is not None:
            yield Problem(step(where, "path"), f"overlaps a path of {other}")

    def _color_encoding(self, option: dict[str, Any], binding: dict[str, Any],
                        where: str) -> Iterator[Problem]:
        if "colorEncoding" not in binding:
            return
        colors = [n for n in self.nodes.below(option) if n.get("format") == "color"]
        place = step(where, "colorEncoding")
        if not colors:
            yield Problem(place, "the option holds no color")
        elif binding["colorEncoding"] == "hex_rgb" and any(c.get("x-alpha", True) for c in colors):
            yield Problem(place, "hex_rgb needs x-alpha false on every color")

    # Migrations (section 11.3)

    def _migrations(self) -> Iterator[Problem]:
        ids: set[str] = set()
        places = self.places()
        commands = [place for place in places if place.command]
        for i, migration in enumerate(self.document["storage"].get("migrations", [])):
            where = step("/storage/migrations", i)
            if migration["id"] in ids:
                yield Problem(where, f"repeated migration id {migration['id']}")
            ids.add(migration["id"])
            problems: list[Problem] = []
            self._version(migration["in"], step(where, "in"), problems)
            yield from problems
            if "note" in migration:
                yield from check_text(migration["note"], step(where, "note"), long=True)
            for key in ("from", "to", "at"):
                if key in migration:
                    yield from self._location(migration[key], step(where, key))
                    location = self.locations.get(migration[key]["location"], {})
                    if location.get("monitorsIn") == "keys":
                        yield Problem(step(step(where, key), "location"),
                                      "keeps its monitors in keys, so it can't be migrated")
            if migration["op"] == "rename":
                yield from self._rename(migration, step(where, "to"))
            for name in changed_commands(migration, commands, self.locations):
                yield Problem(where, f"only a remove may touch {name}, which holds a command")
            if "convert" in migration:
                key = "to" if "to" in migration else "at"
                if not self.stored_at(migration[key], places):
                    yield Problem(step(where, key), "no option of this file is stored there")
            if migration["op"] == "rename_value":
                yield from self._renamed_values(migration, places, where)

    def places(self) -> list[BoundPlace]:
        """Where each option is stored, in the order of the options."""
        return [
            BoundPlace(name, scope, location["pathRoot"], place["path"],
                       any(node.get("x-executes") or node.get("format") == "command"
                           for node in self.nodes.below(option)))
            for name, option in self.options.items()
            for scope, place in self.bindings.get(name, {}).items()
            if scope != "colorEncoding"
            and (location := self.locations.get(place["location"])) is not None
        ]

    def stored_at(self, place: dict[str, Any], places: list[BoundPlace]) -> list[str]:
        """The options stored at the place of a migration."""
        root = self.locations.get(place["location"], {}).get("pathRoot")
        return [p.option for p in places if (p.root, p.path) == (root, place["path"])]

    def _rename(self, migration: dict[str, Any], where: str) -> Iterator[Problem]:
        old, new = migration["from"], migration["to"]
        first, second = (self.locations.get(place["location"]) for place in (old, new))
        if first is None or second is None:
            return
        if first["scope"] != second["scope"]:
            yield Problem(step(where, "location"), f"has another scope than {old['location']}")
        if first["pathRoot"] == second["pathRoot"] and paths_overlap(old["path"], new["path"]):
            yield Problem(step(where, "path"), "overlaps the path in from")

    def _renamed_values(self, migration: dict[str, Any], places: list[BoundPlace],
                        where: str) -> Iterator[Problem]:
        values = migration["values"]
        place = step(where, "values")
        for name, value in values.items():
            if string_issue(value, {}, None):
                yield Problem(step(place, name), "is not a valid string value")
        if values.keys() & set(values.values()):
            yield Problem(place, "uses a value both as an old and as a new one")
        stored = self.stored_at(migration["at"], places)
        if not stored:
            yield Problem(step(where, "at"), "no option of this file is stored there")
        for name in stored:
            node = self.nodes.values.resolve(self.options[name])
            if node.get("type") != "string" or "enum" not in node:
                yield Problem(place, f"{name} has no string enum")
            elif not set(values.values()) <= set(node["enum"]):
                yield Problem(place, f"a new value is not in the enum of {name}")


def changed_commands(migration: dict[str, Any], commands: list[BoundPlace],
                     locations: dict[str, dict[str, str]]) -> list[str]:
    """The options of `commands` that the migration would change (section 11.3)."""
    if migration["op"] == "remove":
        return []
    touched = [(locations.get(migration[key]["location"], {}).get("pathRoot"),
                migration[key]["path"]) for key in ("from", "to", "at") if key in migration]
    names = [place.option for place in commands
             if any(place.meets(root, path) for root, path in touched)]
    return list(dict.fromkeys(names))


def is_lua_name(segment: str) -> bool:
    return "-" not in segment and segment not in LUA_RESERVED_WORDS


# --------------------------------------------------------------------------------------------
# Translations (contract section 10)
# --------------------------------------------------------------------------------------------


def node_text_keys(node: dict[str, Any], prefix: str) -> Iterator[str]:
    for key in ("title", "description"):
        if key in node:
            yield f"{prefix}:{key}"
    for value, _ in zip(node.get("enum", []), node.get("x-enumLabels", [])):
        yield f"{prefix}:enum.{enum_text(value)}"
    for value, _ in zip(node.get("enum", []), node.get("x-enumDescriptions", [])):
        yield f"{prefix}:enumDescription.{enum_text(value)}"
    for name, child in node.get("properties", {}).items():
        yield from node_text_keys(child, f"{prefix}/properties/{name}")
    for key in ("items", "additionalProperties"):
        if key in node:
            yield from node_text_keys(node[key], f"{prefix}/{key}")


def enum_text(value: Any) -> str:
    return value if isinstance(value, str) else str(int(value))


def text_keys(document: dict[str, Any]) -> Iterator[str]:
    """The translation key of every text in a schema file."""
    yield "target:title"
    for page in document["groups"]:
        for item, prefix in [(page, f"group/{page['id']}")] + [
            (section, f"group/{page['id']}/{section['id']}") for section in page["sections"]
        ]:
            for key in ("title", "description"):
                if key in item:
                    yield f"{prefix}:{key}"
    for name, node in document.get("$defs", {}).items():
        yield from node_text_keys(node, f"$defs/{name}")
    for name, option in document["options"].items():
        yield from node_text_keys(option, name)
        if "x-keywords" in option:
            yield f"{name}:keywords"
        if "x-whenHint" in option:
            yield f"{name}:whenHint"
        if "message" in option.get("x-deprecation", {}):
            yield f"{name}:deprecation"
    for migration in document["storage"].get("migrations", []):
        if "note" in migration:
            yield f"migration/{migration['id']}:note"


def check_translation(document: dict[str, Any], locale: str,
                      known: set[str]) -> Iterator[Problem]:
    if document["locale"] != locale:
        yield Problem("/locale", f"must be {show(locale)}, like the file name")
    for key, value in document["strings"].items():
        where = step("/strings", key)
        field_name = key.partition(":")[2]
        if (field_name == "keywords") != isinstance(value, list):
            yield Problem(where, "must be a list of words" if field_name == "keywords"
                          else "must be a text")
        elif isinstance(value, list):
            yield from check_keywords(value, where)
        else:
            short = field_name == "title" or field_name.startswith("enum.")
            yield from check_text(value, where, long=not short)
        if key not in known:
            yield Problem(where, "matches no text of the schema files", warning=True)


# --------------------------------------------------------------------------------------------
# Targets and files
# --------------------------------------------------------------------------------------------

SCHEMA_NAME_RE = re.compile(r"[0-9][0-9A-Za-z._-]*\.json")
LOCALE_NAME_RE = re.compile(r"([a-z]{2,3}(?:_[A-Z]{2})?)\.json")


def load_locations(files: list[Path]) -> dict[str, dict[str, dict[str, str]]]:
    """The locations each target's module defines (contract section 9.1)."""
    result: dict[str, dict[str, dict[str, str]]] = {}
    for file in files:
        try:
            document = read_json_file(file, MAX_TRANSLATION_BYTES)
        except (JsonProblem, OSError) as err:
            raise CheckerError(f"{file}: {err}") from None
        for target, locations in document["targets"].items():
            formats: dict[str, str] = {}
            for name, location in locations.items():
                monitors = location.get("scope") == "monitor"
                if location.keys() - {"joins"} != {"format", "scope", "pathRoot",
                                                   *(["monitorsIn"] if monitors else [])} \
                        or location.get("joins", True) is not True \
                        or (monitors and "joins" in location) \
                        or location["format"] not in ("json", "toml", "lua") \
                        or location["scope"] not in ("global", "monitor") \
                        or (monitors and location["monitorsIn"] not in ("files", "keys")) \
                        or formats.setdefault(location["pathRoot"],
                                              location["format"]) != location["format"]:
                    raise CheckerError(f"{file}: {target}/{name} is not a valid location")
            result[target] = locations
    return result


class Checker:
    def __init__(self, locations: dict[str, dict[str, dict[str, str]]]):
        self.locations = locations
        self.meta = MetaSchema(json.loads(META_SCHEMA_FILE.read_text(encoding="utf-8")))

    def check_document(self, document: Any, target: str) -> tuple[list[Problem], SchemaFile]:
        result = SchemaFile(name="")
        problems = self.meta.check(document)
        if not problems:
            result.document = document
            if document["target"] != target:
                problems.append(Problem("/target", f"must be {show(target)}, like the folder"))
            if target not in self.locations:
                problems.append(Problem("/target", "no locations are listed for this target"))
            checker = DocumentChecker(document, self.locations.get(target, {}))
            problems += checker.check()
            result.places = checker.places()
            result.low, result.high = checker.low, checker.high
        return problems, result

    def check_schema_file(self, path: Path, target: str) -> SchemaFile:
        try:
            document = read_json_file(path, MAX_SCHEMA_BYTES)
        except JsonProblem as err:
            return SchemaFile(name=path.name, problems=[Problem("", str(err))])
        problems, result = self.check_document(document, target)
        result.name = path.name
        result.problems = problems
        return result

    def check_translation_file(self, path: Path, known: set[str]) -> list[Problem]:
        try:
            document = read_json_file(path, MAX_TRANSLATION_BYTES)
        except JsonProblem as err:
            return [Problem("", str(err))]
        problems = self.meta.check(document, "translation")
        if not problems:
            problems += check_translation(document, path.stem, known)
        return problems

    def check_target(self, folder: Path) -> dict[Path, list[Problem]]:
        """Every problem of a target's files, by file."""
        results: dict[Path, list[Problem]] = {}
        files: list[SchemaFile] = []
        for path in sorted(folder.iterdir()):
            if path.name == "README.md" or (path.name == "i18n" and path.is_dir()
                                            and not path.is_symlink()):
                continue
            if not SCHEMA_NAME_RE.fullmatch(path.name):
                results[path] = [Problem("", "not <range>.json, README.md or i18n/")]
                continue
            checked = self.check_schema_file(path, folder.name)
            results[path] = checked.problems
            files.append(checked)
        if not files:
            results[folder] = [Problem("", "holds no schema file")]
        self._check_ranges(folder, files, results)
        self._check_commands(folder, files, results)

        translations = folder / "i18n"
        if translations.is_dir() and not translations.is_symlink():
            # With a broken schema file, every key of it would look unknown.
            complete = all(file.document is not None for file in files)
            known = {key for file in files if file.document for key in text_keys(file.document)}
            for path in sorted(translations.iterdir()):
                if not LOCALE_NAME_RE.fullmatch(path.name):
                    results[path] = [Problem("", "not a translation file (<locale>.json)")]
                    continue
                problems = self.check_translation_file(path, known)
                results[path] = [p for p in problems if complete or not p.warning]
        return results

    @staticmethod
    def _check_ranges(folder: Path, files: list[SchemaFile],
                      results: dict[Path, list[Problem]]) -> None:
        ranges = sorted((f for f in files if f.low), key=lambda f: f.low or (0, 0, 0))
        for first, second in zip(ranges, ranges[1:]):
            if first.high is None or (second.low and first.high > second.low):
                results[folder / second.name].append(
                    Problem("/versions", f"overlaps the range of {first.name}"))

    def _check_commands(self, folder: Path, files: list[SchemaFile],
                        results: dict[Path, list[Problem]]) -> None:
        """Compares each file with the commands of the others (section 11.3).

        The core runs the migrations of every file, so an old key of a command counts for all.
        """
        locations = self.locations.get(folder.name, {})
        for file in files:
            storage = file.document["storage"] if file.document else {}
            problems = results[folder / file.name]
            for other in files:
                if other is file:
                    continue
                commands = [place for place in other.places if place.command]
                for i, migration in enumerate(storage.get("migrations", [])):
                    for name in changed_commands(migration, commands, locations):
                        problems.append(Problem(
                            step("/storage/migrations", i),
                            f"only a remove may touch {name}, which holds a command in "
                            f"{other.name}"))
                for place in file.places:
                    met = [c.option for c in commands if c.meets(place.root, place.path)]
                    if met and not place.command:
                        where = step(step("/storage/bindings", place.option), place.scope)
                        problems.append(Problem(
                            where, f"holds no command, but {met[0]} of {other.name} does there",
                            warning=True))


def target_folders(root: Path) -> list[Path]:
    """The target folders of a schema root. Anything else there but README.md is an error."""
    folders = []
    for path in sorted(root.iterdir()):
        if path.name == "README.md":
            continue
        if path.is_symlink() or not path.is_dir():
            raise CheckerError(f"{path}: only target folders and README.md belong here")
        folders.append(path)
    return folders


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Check HyprConfig schema files against docs/contracts/schema-format.md."
    )
    parser.add_argument("root", type=Path, nargs="?",
                        help="a folder with one folder per target (default: schemas/)")
    parser.add_argument("--target", type=Path, action="append", default=[],
                        help="check only this target folder; can be repeated")
    parser.add_argument("--locations", type=Path, action="append", default=[],
                        help="a file with more module locations, for test targets")
    args = parser.parse_args(argv)

    try:
        checker = Checker(load_locations([LOCATIONS_FILE, *args.locations]))
        folders = list(args.target)
        if args.root is not None or not folders:
            folders += target_folders(args.root or DEFAULT_ROOT)
        results: dict[Path, list[Problem]] = {}
        for folder in folders:
            results |= checker.check_target(folder.resolve(strict=True))
    except (CheckerError, OSError) as err:
        print(f"error: {err}", file=sys.stderr)
        return 2

    errors = 0
    for path, problems in results.items():
        errors += sum(not p.warning for p in problems)
        for problem in problems[:MAX_PROBLEMS_SHOWN]:
            kind = "warning" if problem.warning else "error"
            place = f"{show_path(path)}: {problem.where}" if problem.where else show_path(path)
            print(f"{kind}: {place}: {problem.message}")
        if len(problems) > MAX_PROBLEMS_SHOWN:
            print(f"{show_path(path)}: {len(problems) - MAX_PROBLEMS_SHOWN} more")
    print(f"{len(folders)} targets, {len(results)} files, {errors} errors")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
