#!/usr/bin/env python3
"""Draft a HyprConfig schema for Caelestia from a local checkout of its source.

Usage:

    python3 -I tools/gen_caelestia_schema.py --version 2.6.0 \\
        --output caelestia-draft.json /path/to/caelestia-shell

The script reads the official Caelestia shell source (``caelestia-dots/shell``), checked out
by hand at a released tag, and writes two files:

- a draft schema in the format of ``docs/contracts/schema-format.md``, which a maintainer
  finishes and reviews before it goes into ``schemas/caelestia/``;
- a report (Markdown) listing every value the script guessed or could not decide.

What it reads:

- ``plugin/src/Caelestia/Config/*.hpp``: one ``CONFIG_*`` macro per option, with its name,
  C++ type, default and scope. Enum names come from ``enums.hpp``.
- ``modules/nexus/**/*.qml``: the shell's settings window. Slider limits (``from``, ``to``,
  ``stepSize``) become ``minimum``, ``maximum`` and ``x-step``. Labels only go into
  ``$comment`` as hints, since schema texts are written in our own words.

Safety: the source is untrusted. The script only reads it as text. It never imports, runs,
builds or evaluates anything from it, starts no process and opens no network connection.
Symbolic links in the source are refused. Run it with ``python3 -I``.

This is a developer tool. It is never shipped with HyprConfig and the app never calls it.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

# --------------------------------------------------------------------------------------------
# Limits and constants
# --------------------------------------------------------------------------------------------

MAX_SOURCE_FILE_BYTES = 1024 * 1024
MAX_SOURCE_FILES = 2000
CONFIG_DIR = Path("plugin/src/Caelestia/Config")
NEXUS_DIR = Path("modules/nexus")
ROOT_CLASS = "ConfigRoot"

LOCATION_GLOBAL = "main"
LOCATION_MONITOR = "main_monitor"

INT32_MIN = -(2**31)
INT32_MAX = 2**31 - 1

# Placeholders for limits the source does not give. Every use is listed in the report.
PLACEHOLDER_MAX_ITEMS = 100
PLACEHOLDER_MAX_PROPERTIES = 100

# Qt's QFont::Weight values (qfont.h). The font macros use these names as defaults.
QFONT_WEIGHTS = {
    "Thin": 100,
    "ExtraLight": 200,
    "Light": 300,
    "Normal": 400,
    "Medium": 500,
    "DemiBold": 600,
    "Bold": 700,
    "ExtraBold": 800,
    "Black": 900,
}

# Example values for QStandardPaths locations, used for defaults the shell works out at run
# time. They are only examples: such options get "x-defaultFromTarget": true.
STANDARD_PATH_EXAMPLES = {
    "HomeLocation": "~",
    "PicturesLocation": "~/Pictures",
    "MusicLocation": "~/Music",
    "MoviesLocation": "~/Videos",
    "DocumentsLocation": "~/Documents",
    "DownloadLocation": "~/Downloads",
}

ID_SEGMENT_RE = re.compile(r"^[a-z][A-Za-z0-9_]*$")
PATH_SEGMENT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_-]{0,63}$")
IDENTIFIER_KEY_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_-]*$")
HYPRLAND_OPTION_SEGMENT_RE = re.compile(r"[a-z]([a-z0-9_.-]*[a-z0-9_])?")
VERSION_RE = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")

# Option names that hold a command the shell runs. Matching options get "x-executes": true,
# which makes them read-only in HyprConfig. Marking too many is safe; too few is not.
EXECUTES_NAME_RE = re.compile(r"(?i)(cmd|command|action)$")
EXECUTES_PARENTS = {"apps", "commands"}


class DraftError(Exception):
    """The source cannot be understood. The script stops instead of guessing."""


# --------------------------------------------------------------------------------------------
# Reading files
# --------------------------------------------------------------------------------------------


def read_source_file(path: Path) -> str:
    """Read one source file as UTF-8 text. Symbolic links and huge files are refused."""
    if path.is_symlink():
        raise DraftError(f"refusing symbolic link in the source: {path}")
    if not path.is_file():
        raise DraftError(f"not a regular file: {path}")
    size = path.stat().st_size
    if size > MAX_SOURCE_FILE_BYTES:
        raise DraftError(f"file too large ({size} bytes): {path}")
    try:
        return path.read_bytes().decode("utf-8")
    except UnicodeDecodeError as err:
        raise DraftError(f"not UTF-8: {path}: {err}") from err


def list_files(directory: Path, suffix: str, recursive: bool) -> list[Path]:
    """List files with a suffix, sorted, without following symbolic links."""
    if directory.is_symlink():
        raise DraftError(f"refusing symbolic link in the source: {directory}")
    if not directory.is_dir():
        raise DraftError(f"missing directory: {directory}")
    found: list[Path] = []
    if recursive:
        for root, dirs, files in os.walk(directory, followlinks=False):
            dirs[:] = sorted(d for d in dirs if not (Path(root) / d).is_symlink())
            found.extend(Path(root) / f for f in files if f.endswith(suffix))
    else:
        found = [p for p in directory.iterdir() if p.name.endswith(suffix)]
    if len(found) > MAX_SOURCE_FILES:
        raise DraftError(f"too many files under {directory}")
    return sorted(found)


# --------------------------------------------------------------------------------------------
# C and C++ text helpers
# --------------------------------------------------------------------------------------------


def strip_comments(text: str) -> str:
    """Remove // and /* */ comments, keeping string and character literals intact."""
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                if text[j] == "\\":
                    j += 1
                elif text[j] == "\n":
                    break
                j += 1
            out.append(text[i : j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            if j < 0:
                raise DraftError("unterminated block comment")
            out.append(" ")
            i = j + 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def drop_preprocessor(text: str) -> str:
    """Join continued lines and drop preprocessor directives (#define, #include, ...)."""
    text = text.replace("\\\r\n", " ").replace("\\\n", " ")
    return "\n".join("" if line.lstrip().startswith("#") else line for line in text.split("\n"))


TOKEN_RE = re.compile(
    r"""
    (?P<space>\s+)
  | (?P<string>(?:u8|u|U|L)?"(?:[^"\\\n]|\\.)*"(?:_s)?)
  | (?P<char>'(?:[^'\\\n]|\\.)*')
  | (?P<number>(?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?[fFlLuU]*)
  | (?P<ident>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<scope>::)
  | (?P<punct>[{}()\[\],;:<>=+\-*/.&|!?~%^#])
    """,
    re.VERBOSE,
)


@dataclass(frozen=True)
class Token:
    kind: str
    text: str

    def __repr__(self) -> str:
        return self.text


def tokenize(text: str) -> list[Token]:
    tokens: list[Token] = []
    pos = 0
    while pos < len(text):
        m = TOKEN_RE.match(text, pos)
        if not m:
            raise DraftError(f"cannot read source text near: {text[pos:pos + 40]!r}")
        pos = m.end()
        kind = m.lastgroup or ""
        if kind != "space":
            tokens.append(Token(kind, m.group()))
    return tokens


def decode_string_literal(text: str) -> str:
    """Decode a C++ string literal such as u"a\\tb"_s. Only simple escapes are allowed."""
    if text.endswith("_s"):
        text = text[:-2]
    start = text.index('"')
    body = text[start + 1 : -1]
    simple = {"n": "\n", "t": "\t", "\\": "\\", '"': '"', "'": "'", "0": "\0", "r": "\r"}
    out: list[str] = []
    i = 0
    while i < len(body):
        c = body[i]
        if c != "\\":
            out.append(c)
            i += 1
            continue
        nxt = body[i + 1]
        if nxt in simple:
            out.append(simple[nxt])
            i += 2
        elif nxt == "u" and re.fullmatch(r"[0-9a-fA-F]{4}", body[i + 2 : i + 6]):
            out.append(chr(int(body[i + 2 : i + 6], 16)))
            i += 6
        elif nxt == "U" and re.fullmatch(r"[0-9a-fA-F]{8}", body[i + 2 : i + 10]):
            out.append(chr(int(body[i + 2 : i + 10], 16)))
            i += 10
        else:
            raise DraftError(f"unsupported escape in string literal: {text}")
    return "".join(out)


def split_args(tokens: list[Token]) -> list[list[Token]]:
    """Split tokens at top-level commas, keeping (), {}, [] and <> groups together."""
    args: list[list[Token]] = [[]]
    depth = 0
    for tok in tokens:
        if tok.text in "({[<":
            depth += 1
        elif tok.text in ")}]>":
            depth -= 1
            if depth < 0:
                raise DraftError("unbalanced brackets in macro arguments")
        if tok.text == "," and depth == 0:
            args.append([])
        else:
            args[-1].append(tok)
    if depth != 0:
        raise DraftError("unbalanced brackets in macro arguments")
    if args == [[]]:
        return []
    return args


def find_closing(tokens: list[Token], start: int) -> int:
    """Index of the bracket that closes tokens[start] ('(' or '{')."""
    opening = tokens[start].text
    closing = {"(": ")", "{": "}"}[opening]
    depth = 0
    for i in range(start, len(tokens)):
        if tokens[i].text == opening:
            depth += 1
        elif tokens[i].text == closing:
            depth -= 1
            if depth == 0:
                return i
    raise DraftError(f"unclosed '{opening}'")


def tokens_text(tokens: list[Token]) -> str:
    return " ".join(t.text for t in tokens)


# --------------------------------------------------------------------------------------------
# Default values: a small reader for the C++ expressions used as defaults
# --------------------------------------------------------------------------------------------


class Empty:
    """The C++ empty initializer {}: an empty string, list or map, depending on the type."""

    def __repr__(self) -> str:
        return "{}"


EMPTY = Empty()


@dataclass(frozen=True)
class EnumValue:
    enum: str
    name: str


@dataclass(frozen=True)
class RuntimeValue:
    """A default the shell works out at run time. `example` stands in for it."""

    example: Any
    source: str


@dataclass(frozen=True)
class Designated:
    """A designated initializer such as { .size = 32, .weight = QFont::Medium }."""

    fields: tuple[tuple[str, Any], ...]

    def get(self, name: str, fallback: Any) -> Any:
        for key, value in self.fields:
            if key == name:
                return value
        return fallback


class ExprReader:
    """Reads one C++ default expression into Python values. Nothing is ever executed."""

    def __init__(self, tokens: list[Token], enums: dict[str, list[str]]):
        self.tokens = tokens
        self.pos = 0
        self.enums = enums

    def read(self) -> Any:
        value = self.expr()
        if self.pos != len(self.tokens):
            raise DraftError(f"cannot read default value: {tokens_text(self.tokens)}")
        return value

    def peek(self, offset: int = 0) -> Token | None:
        i = self.pos + offset
        return self.tokens[i] if i < len(self.tokens) else None

    def at(self, *texts: str) -> bool:
        tok = self.peek()
        return tok is not None and tok.text in texts

    def take(self, text: str | None = None) -> Token:
        tok = self.peek()
        if tok is None or (text is not None and tok.text != text):
            raise DraftError(
                f"expected {text or 'a token'} in default value: {tokens_text(self.tokens)}"
            )
        self.pos += 1
        return tok

    def expr(self) -> Any:
        value = self.term()
        while self.at(*"+-"):
            op = self.take().text
            value = self.binary(op, value, self.term())
        return value

    def term(self) -> Any:
        value = self.unary()
        while self.at(*"*/"):
            op = self.take().text
            value = self.binary(op, value, self.unary())
        return value

    def unary(self) -> Any:
        if self.at("-"):
            self.take()
            value = self.unary()
            if isinstance(value, bool) or not isinstance(value, (int, float)):
                raise DraftError(f"cannot negate default value: {tokens_text(self.tokens)}")
            return -value
        return self.primary()

    def binary(self, op: str, left: Any, right: Any) -> Any:
        if isinstance(left, RuntimeValue) or isinstance(right, RuntimeValue):
            lv = left.example if isinstance(left, RuntimeValue) else left
            rv = right.example if isinstance(right, RuntimeValue) else right
            return RuntimeValue(self.binary(op, lv, rv), tokens_text(self.tokens))
        if op == "+" and isinstance(left, str) and isinstance(right, str):
            return left + right
        numbers = (int, float)
        if (
            isinstance(left, numbers)
            and isinstance(right, numbers)
            and not isinstance(left, bool)
            and not isinstance(right, bool)
        ):
            if op == "+":
                return left + right
            if op == "-":
                return left - right
            if op == "*":
                return left * right
            if right == 0:
                raise DraftError("division by zero in default value")
            if isinstance(left, int) and isinstance(right, int):
                return int(left / right)  # C++ integer division truncates toward zero
            return left / right
        raise DraftError(f"cannot combine default values: {tokens_text(self.tokens)}")

    def primary(self) -> Any:
        tok = self.take()
        if tok.kind == "number":
            text = tok.text.rstrip("fFlLuU")
            if re.fullmatch(r"\d+", text):
                return int(text)
            return float(text)
        if tok.kind == "string":
            return decode_string_literal(tok.text)
        if tok.text == "true":
            return True
        if tok.text == "false":
            return False
        if tok.text == "(":
            value = self.expr()
            self.take(")")
            return value
        if tok.text == "{":
            return self.brace()
        if tok.kind == "ident":
            return self.name_or_call(tok)
        raise DraftError(f"unexpected '{tok.text}' in default value: {tokens_text(self.tokens)}")

    def brace(self) -> Any:
        """Reads after '{' up to the matching '}'."""
        if self.at("}"):
            self.take()
            return EMPTY
        if self.at("."):
            fields: list[tuple[str, Any]] = []
            while True:
                self.take(".")
                name = self.take().text
                self.take("=")
                fields.append((name, self.expr()))
                if self.at(","):
                    self.take()
                    if self.at("}"):
                        break
                    continue
                break
            self.take("}")
            return Designated(tuple(fields))
        items: list[Any] = []
        while True:
            items.append(self.expr())
            if self.at(","):
                self.take()
                if self.at("}"):
                    break
                continue
            break
        self.take("}")
        return items

    def qualified_name(self, first: Token) -> list[str]:
        parts = [first.text]
        while self.at("::"):
            self.take()
            parts.append(self.take().text)
        return parts

    def call_args(self) -> list[Any]:
        self.take("(")
        args: list[Any] = []
        if self.at(")"):
            self.take()
            return args
        while True:
            args.append(self.expr())
            if self.at(","):
                self.take()
                continue
            break
        self.take(")")
        return args

    def raw_call_args(self) -> list[list[Token]]:
        """Arguments as tokens, for macros that take a bare name (LIST_ENTRY(logo, true))."""
        start = self.pos
        end = find_closing(self.tokens, start)
        self.pos = end + 1
        return split_args(self.tokens[start + 1 : end])

    def name_or_call(self, first: Token) -> Any:
        parts = self.qualified_name(first)
        name = parts[-1]
        nxt = self.peek()

        # Template arguments, as in static_cast<int>(...) or QList<qreal>{...}.
        template: list[Token] = []
        if nxt is not None and nxt.text == "<":
            depth = 0
            while True:
                tok = self.take()
                if tok.text == "<":
                    depth += 1
                elif tok.text == ">":
                    depth -= 1
                if depth == 0:
                    break
                if tok.text not in "<>":
                    template.append(tok)
            nxt = self.peek()

        if nxt is not None and nxt.text == "{":
            self.take()
            value = self.brace()
            return [] if value is EMPTY else value

        if nxt is not None and nxt.text == "(":
            return self.call(parts, template)

        # A plain name: an enum value, a QFont weight, or an unknown constant.
        if len(parts) >= 2 and parts[-2] in self.enums:
            if name not in self.enums[parts[-2]]:
                raise DraftError(f"unknown value {name} of enum {parts[-2]}")
            return EnumValue(parts[-2], name)
        if len(parts) == 2 and parts[0] == "QFont" and name in QFONT_WEIGHTS:
            return QFONT_WEIGHTS[name]
        if len(parts) == 2 and parts[0] == "QStandardPaths":
            return parts[1]
        raise DraftError(f"unknown name in default value: {'::'.join(parts)}")

    def call(self, parts: list[str], template: list[Token]) -> Any:
        name = parts[-1]
        if name == "LIST_ENTRY":
            args = self.raw_call_args()
            if len(args) != 2 or len(args[0]) != 1 or args[0][0].kind != "ident":
                raise DraftError("LIST_ENTRY expects (name, enabled)")
            enabled = ExprReader(args[1], self.enums).read()
            return {"id": args[0][0].text, "enabled": enabled}

        args = self.call_args()
        if name in ("DEFAULT_ARG", "QStringLiteral", "FONT", "ARG") and len(args) == 1:
            return args[0]
        if name == "mark" and len(args) == 1:
            return args[0]
        if name == "markCtx" and len(args) == 2:
            return args[0]
        if name == "vmap" and len(args) == 1:
            pairs = [] if args[0] is EMPTY else args[0]
            result: dict[str, Any] = {}
            for pair in pairs:
                if not (isinstance(pair, list) and len(pair) == 2 and isinstance(pair[0], str)):
                    raise DraftError("vmap expects { key, value } pairs")
                if pair[0] in result:
                    raise DraftError(f"duplicate key {pair[0]!r} in vmap")
                result[pair[0]] = pair[1]
            return result
        if name == "ICON_RULE_EXACT" and len(args) == 2:
            return {"name": args[0], "icon": args[1]}
        if name == "ICON_RULE_REGEX" and len(args) == 2:
            return {"regex": args[0], "icon": args[1]}
        if name == "ICON_RULE_REGEX_FLAGS" and len(args) == 3:
            return {"regex": args[0], "flags": args[1], "icon": args[2]}
        if name == "static_cast" and [t.text for t in template] == ["int"] and len(args) == 1:
            value = args[0]
            if isinstance(value, bool) or not isinstance(value, (int, float)):
                raise DraftError("static_cast<int> of a value that is not a number")
            return int(value)  # C++ truncates toward zero
        if parts[-2:] == ["QStandardPaths", "writableLocation"] and len(args) == 1:
            example = STANDARD_PATH_EXAMPLES.get(str(args[0]), "")
            return RuntimeValue(example, f"QStandardPaths::writableLocation({args[0]})")
        raise DraftError(f"unknown function in default value: {'::'.join(parts)}")


# --------------------------------------------------------------------------------------------
# Reading the Config headers
# --------------------------------------------------------------------------------------------


@dataclass
class Member:
    macro: str
    ctype: str
    name: str
    default: Any
    union_types: list[str] | None
    is_global: bool
    file: str
    error: str | None = None  # why the default could not be read


@dataclass
class ConfigClass:
    name: str
    file: str
    members: list[Member] = field(default_factory=list)


@dataclass
class SourceModel:
    classes: dict[str, ConfigClass]
    list_types: dict[str, str]
    enums: dict[str, list[str]]


PROPERTY_MACROS = {
    "CONFIG_PROPERTY": False,
    "CONFIG_GLOBAL_PROPERTY": True,
    "CONFIG_ENUM_PROPERTY": False,
    "CONFIG_GLOBAL_ENUM_PROPERTY": True,
    "CONFIG_SUBOBJECT": False,
    "CONFIG_GLOBAL_SUBOBJECT": True,
    "CONFIG_LIST": False,
    "CONFIG_GLOBAL_LIST": True,
}
IGNORED_CLASS_MACROS = {"CONFIG_NODE", "CONFIG_NODE_NO_CTOR"}
FONT_SIZES = ("Large", "Medium", "Small")


def prepare(text: str) -> list[Token]:
    return tokenize(drop_preprocessor(strip_comments(text)))


def read_enums(tokens: list[Token]) -> dict[str, list[str]]:
    enums: dict[str, list[str]] = {}
    i = 0
    while i < len(tokens):
        if tokens[i].text == "ENUM" and i + 1 < len(tokens) and tokens[i + 1].text == "(":
            end = find_closing(tokens, i + 1)
            args = split_args(tokens[i + 2 : end])
            if args and not args[-1]:
                args.pop()  # trailing comma
            names = [a[0].text for a in args if len(a) == 1 and a[0].kind == "ident"]
            if len(names) != len(args) or len(names) < 2:
                raise DraftError("cannot read an ENUM(...) declaration")
            enums[names[0]] = names[1:]
            i = end + 1
        else:
            i += 1
    return enums


def read_font_struct(tokens: list[Token], enums: dict[str, list[str]]) -> dict[str, Any]:
    """Defaults of `struct FontConfig { ... }`, which the font macros start from."""
    for i, tok in enumerate(tokens):
        if tok.text == "struct" and i + 2 < len(tokens) and tokens[i + 1].text == "FontConfig":
            start = i + 2
            if tokens[start].text != "{":
                continue
            end = find_closing(tokens, start)
            fields: dict[str, Any] = {}
            stmt: list[Token] = []
            for t in tokens[start + 1 : end]:
                if t.text != ";":
                    stmt.append(t)
                    continue
                if "=" in [s.text for s in stmt]:
                    eq = [s.text for s in stmt].index("=")
                    fields[stmt[eq - 1].text] = ExprReader(stmt[eq + 1 :], enums).read()
                elif stmt:
                    fields[stmt[-1].text] = None  # no default: each use must set it
                stmt = []
            return fields
    return {}


def font_classes(
    tokens: list[Token], enums: dict[str, list[str]], file: str
) -> dict[str, ConfigClass]:
    """Expand FONT_STYLE(...) and FONT_CONFIG(...) into the classes they declare."""
    base = read_font_struct(tokens, enums)
    classes: dict[str, ConfigClass] = {}

    def size_class(style: str, size: str, arg: list[Token]) -> None:
        props = ExprReader(arg, enums).read()
        if not isinstance(props, Designated):
            raise DraftError(f"FONT_CONFIG({style}, {size}, ...) expects FONT({{ ... }})")
        known = set(base)
        for key, _ in props.fields:
            if key not in known:
                raise DraftError(f"unknown font field .{key} in FONT_CONFIG({style}, {size})")
        values = {key: props.get(key, base[key]) for key in base}
        if any(v is None for v in values.values()):
            raise DraftError(f"font field without a default in FONT_CONFIG({style}, {size})")
        name = f"FontConfig{style}{size}"
        cls = ConfigClass(name, file)
        ctypes = {"family": "QString", "size": "int", "weight": "int", "italic": "bool",
                  "vaxes": "QVariantMap"}
        for key in base:
            if key not in ctypes:
                raise DraftError(f"unknown font field {key} in struct FontConfig")
            cls.members.append(
                Member("CONFIG_PROPERTY", ctypes[key], key, values[key], None, False, file)
            )
        classes[name] = cls

    i = 0
    while i < len(tokens):
        name = tokens[i].text
        if name in ("FONT_STYLE", "FONT_CONFIG") and i + 1 < len(tokens) and tokens[i + 1].text == "(":
            end = find_closing(tokens, i + 1)
            args = split_args(tokens[i + 2 : end])
            if name == "FONT_CONFIG":
                if len(args) != 3:
                    raise DraftError("FONT_CONFIG expects 3 arguments")
                size_class(args[0][0].text, args[1][0].text, args[2])
            else:
                if len(args) != 5:
                    raise DraftError("FONT_STYLE expects 5 arguments")
                style = args[0][0].text
                for size, arg in zip(FONT_SIZES, args[2:]):
                    size_class(style, size, arg)
                cls = ConfigClass(f"FontStyle{style}", file)
                family = ExprReader(args[1], enums).read()
                cls.members.append(
                    Member("CONFIG_PROPERTY", "QString", "family", family, None, False, file)
                )
                for size in FONT_SIZES:
                    cls.members.append(
                        Member("CONFIG_SUBOBJECT", f"FontConfig{style}{size}",
                               size[0].lower() + size[1:], None, None, False, file)
                    )
                classes[cls.name] = cls
            i = end + 1
        else:
            i += 1
    return classes


def read_union(tokens: list[Token]) -> list[str]:
    """Read `.allowedTypes = settings::unionTypes<QString, QStringList>()`."""
    texts = [t.text for t in tokens]
    if texts[:3] != [".", "allowedTypes", "="] or "unionTypes" not in texts:
        raise DraftError(f"unknown extra macro argument: {tokens_text(tokens)}")
    start = texts.index("unionTypes") + 1
    if texts[start] != "<":
        raise DraftError("unionTypes without template arguments")
    end = texts.index(">", start)
    names = [t for t in texts[start + 1 : end] if t != ","]
    return names


def read_class_body(
    cls: ConfigClass, body: list[Token], enums: dict[str, list[str]]
) -> None:
    i = 0
    while i < len(body):
        tok = body[i]
        if tok.kind == "ident" and tok.text.startswith(("CONFIG_", "SETTINGS_")):
            if i + 1 >= len(body) or body[i + 1].text != "(":
                raise DraftError(f"{tok.text} without arguments in class {cls.name}")
            end = find_closing(body, i + 1)
            args = split_args(body[i + 2 : end])
            macro = tok.text
            if macro in IGNORED_CLASS_MACROS:
                pass
            elif macro in PROPERTY_MACROS:
                cls.members.append(read_member(macro, args, cls, enums))
            else:
                raise DraftError(
                    f"unknown macro {macro} in class {cls.name} ({cls.file}). "
                    "Caelestia may have changed its config macros: update this script."
                )
            i = end + 1
        else:
            i += 1


def read_member(
    macro: str, args: list[list[Token]], cls: ConfigClass, enums: dict[str, list[str]]
) -> Member:
    is_global = PROPERTY_MACROS[macro]
    where = f"{macro} in class {cls.name} ({cls.file})"
    if len(args) < 2:
        raise DraftError(f"too few arguments: {where}")
    ctype = "".join(t.text for t in args[0])
    if len(args[1]) != 1 or args[1][0].kind != "ident":
        raise DraftError(f"cannot read the option name: {where}")
    name = args[1][0].text
    if "SUBOBJECT" in macro:
        if len(args) != 2:
            raise DraftError(f"unexpected arguments: {where}")
        return Member(macro, ctype, name, None, None, is_global, cls.file)
    if len(args) < 3:
        raise DraftError(f"missing default: {where}")
    union: list[str] | None = None
    for extra in args[3:]:
        union = read_union(extra)
    if "ENUM" in macro and ctype not in enums:
        raise DraftError(f"unknown enum {ctype}: {where}")
    # A default the script cannot read only matters if the option is reachable from the
    # root, so the error is kept and reported when the option is drafted.
    try:
        default = ExprReader(args[2], enums).read()
    except DraftError as err:
        return Member(macro, ctype, name, None, union, is_global, cls.file, error=str(err))
    return Member(macro, ctype, name, default, union, is_global, cls.file)


def read_headers(source: Path) -> SourceModel:
    config_dir = source / CONFIG_DIR
    files = list_files(config_dir, ".hpp", recursive=False)
    token_lists = {p.name: prepare(read_source_file(p)) for p in files}

    enums: dict[str, list[str]] = {}
    for tokens in token_lists.values():
        enums.update(read_enums(tokens))

    classes: dict[str, ConfigClass] = {}
    list_types: dict[str, str] = {}
    for fname, tokens in token_lists.items():
        classes.update(font_classes(tokens, enums, fname))
        i = 0
        while i < len(tokens):
            tok = tokens[i]
            if tok.text == "CONFIG_LIST_TYPE" and i + 1 < len(tokens) and tokens[i + 1].text == "(":
                end = find_closing(tokens, i + 1)
                args = split_args(tokens[i + 2 : end])
                if len(args) != 2:
                    raise DraftError(f"CONFIG_LIST_TYPE expects 2 arguments ({fname})")
                list_types[args[1][0].text] = args[0][0].text
                i = end + 1
            elif tok.text == "class" and i + 1 < len(tokens) and tokens[i + 1].kind == "ident":
                j = i + 2
                while j < len(tokens) and tokens[j].text not in ("{", ";"):
                    j += 1
                if j >= len(tokens) or tokens[j].text == ";":
                    i = j + 1  # forward declaration
                    continue
                end = find_closing(tokens, j)
                cls = ConfigClass(tokens[i + 1].text, fname)
                read_class_body(cls, tokens[j + 1 : end], enums)
                if cls.members:
                    if cls.name in classes:
                        raise DraftError(f"class {cls.name} declared twice")
                    classes[cls.name] = cls
                i = end + 1
            else:
                i += 1
    if ROOT_CLASS not in classes:
        raise DraftError(f"class {ROOT_CLASS} not found under {CONFIG_DIR}")
    return SourceModel(classes, list_types, enums)


# --------------------------------------------------------------------------------------------
# Reading Nexus (the shell's settings window)
# --------------------------------------------------------------------------------------------

# `value: GlobalConfig.a.b`, or a scaled form such as `Math.round(GlobalConfig.a.b * 100)`
# when Nexus shows a fraction as a percent. Anything else is not used.
NEXUS_BINDING_RE = re.compile(
    r"^(?P<round>Math\.round\()?\s*(?:GlobalConfig|Config)\.(?P<path>[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)"
    r"(?:\s*(?P<op>[*/])\s*(?P<factor>\d+(?:\.\d+)?))?\s*(?(round)\))$"
)
NEXUS_NUMBER_RE = re.compile(r"^-?(?:\d+\.?\d*|\.\d+)$")
NEXUS_TR_RE = re.compile(r'^(?:qsTr|Tr\.tr|Tr\.trCtx)\("((?:[^"\\]|\\.)*)"(?:\s*,\s*"(?:[^"\\]|\\.)*")?\)$')
NEXUS_PROP_RE = re.compile(r"^\s*([A-Za-z_][\w.]*)\s*:\s*(.*?)\s*;?\s*$")


@dataclass
class NexusRow:
    path: str
    file: str
    minimum: float | None = None
    maximum: float | None = None
    step: float | None = None
    label: str | None = None
    help: str | None = None
    scale: str | None = None  # how Nexus converts the stored value, e.g. "* 100"


def nexus_blocks(text: str) -> list[str]:
    """Return the direct text (without nested blocks) of every { } block."""
    blocks: list[str] = []
    stack: list[list[str]] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c in "\"'`":
            j = i + 1
            while j < n and text[j] != c:
                if text[j] == "\\":
                    j += 1
                j += 1
            if stack:
                stack[-1].append(text[i : j + 1])
            i = j + 1
            continue
        if c == "{":
            stack.append([])
        elif c == "}":
            if stack:
                blocks.append("".join(stack.pop()))
        elif stack:
            stack[-1].append(c)
        i += 1
    return blocks


def tidy_number(value: float) -> float | int:
    """Round away float noise from scaling (0.30000000000000004 -> 0.3)."""
    value = round(value, 9)
    return int(value) if float(value).is_integer() else value


def number(text: str) -> float | int | None:
    if not NEXUS_NUMBER_RE.match(text):
        return None
    value = float(text)
    return int(value) if value.is_integer() and "." not in text else value


def read_nexus(source: Path) -> tuple[list[NexusRow], list[str]]:
    nexus_dir = source / NEXUS_DIR
    notes: list[str] = []
    if not nexus_dir.exists():
        notes.append(f"`{NEXUS_DIR}` not found: no limits or labels from Nexus.")
        return [], notes
    rows: list[NexusRow] = []
    for path in list_files(nexus_dir, ".qml", recursive=True):
        rel = path.relative_to(source).as_posix()
        for block in nexus_blocks(strip_comments(read_source_file(path))):
            props: dict[str, str] = {}
            for line in block.split("\n"):
                m = NEXUS_PROP_RE.match(line)
                if m:
                    props[m.group(1)] = m.group(2)
            bound = props.get("value") or props.get("checked") or ""
            m = NEXUS_BINDING_RE.match(bound)
            if not m:
                continue
            row = NexusRow(m.group("path"), rel)
            row.minimum = number(props.get("from", ""))
            row.maximum = number(props.get("to", ""))
            row.step = number(props.get("stepSize", ""))
            if m.group("op"):
                # Nexus shows value * factor (or value / factor); the file stores value.
                factor = float(m.group("factor"))
                if factor == 0:
                    continue
                row.scale = f"{m.group('op')} {m.group('factor')}"
                inverse = (lambda v: v / factor) if m.group("op") == "*" else (lambda v: v * factor)
                row.minimum, row.maximum, row.step = (
                    None if v is None else tidy_number(inverse(v))
                    for v in (row.minimum, row.maximum, row.step)
                )
            for key, attr in (("label", "label"), ("text", "label"), ("subtext", "help")):
                tm = NEXUS_TR_RE.match(props.get(key, ""))
                if tm and getattr(row, attr) is None:
                    setattr(row, attr, decode_string_literal('"' + tm.group(1) + '"'))
            rows.append(row)
    return rows, notes


# --------------------------------------------------------------------------------------------
# Building the draft
# --------------------------------------------------------------------------------------------


def humanize(name: str) -> str:
    """showOnHover -> Show on hover, LRCLIB -> LRCLIB, TwelveHour -> Twelve hour."""
    words = re.findall(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+|[0-9]+", name.replace("_", " "))
    if not words:
        return name
    out = []
    for i, word in enumerate(words):
        if word.isupper() and len(word) > 1:
            out.append(word)
        elif i == 0:
            out.append(word[0].upper() + word[1:].lower())
        else:
            out.append(word.lower())
    return " ".join(out)


CTYPE_ANYTYPE = {
    "bool": "boolean",
    "int": "integer",
    "qreal": "number",
    "QString": "string",
    "QStringList": "array-of-string",
}


@dataclass
class Report:
    entries: dict[str, list[str]] = field(default_factory=dict)
    notes: list[str] = field(default_factory=list)

    def add(self, kind: str, text: str) -> None:
        self.entries.setdefault(kind, []).append(text)


REPORT_SECTIONS = [
    ("executes", "Marked `x-executes` (read-only commands). Check every one, and look for "
                 "commands the name rule missed."),
    ("runtime", "Defaults the shell works out at run time (`x-defaultFromTarget`). The "
                "default is only an example."),
    ("empty_default", "Strings whose default is empty. Empty often means \"worked out at run "
                      "time\" (for example the system language): check each one."),
    ("int_range", "Integers with no official limits: the draft uses Caelestia's 32-bit range. "
                  "Choose real limits and write them down in the PR."),
    ("number_range", "Numbers with no limits at all. Choose limits."),
    ("max_items", f"Lists with a placeholder `maxItems` of {PLACEHOLDER_MAX_ITEMS}."),
    ("max_props", f"Maps with a placeholder `maxProperties` of {PLACEHOLDER_MAX_PROPERTIES}."),
    ("map_values", "Map value types guessed from the default (strings are never allowed in "
                   "maps the shell may paste into code)."),
    ("ordered", "Lists of groups marked `x-ordered`: check the order matters."),
    ("item_key", "`x-itemKey` chosen for lists of groups."),
    ("format", "Formats guessed from the name or default."),
    ("nexus_applied", "Limits taken from Nexus."),
    ("nexus_skipped", "Nexus rows not used."),
    ("text_dropped", "Texts left out because they break the text rules of the contract."),
    ("skipped", "Options left out of the draft."),
]


class Builder:
    def __init__(self, model: SourceModel, report: Report):
        self.model = model
        self.report = report
        self.options: dict[str, dict[str, Any]] = {}
        self.bindings: dict[str, dict[str, Any]] = {}
        self.order: list[tuple[list[str], str]] = []  # (path, file)

    # -- walking the classes -----------------------------------------------------------------

    def build(self) -> None:
        self.walk(self.model.classes[ROOT_CLASS], [], False, 0)

    def walk(self, cls: ConfigClass, path: list[str], is_global: bool, depth: int) -> None:
        if depth > 16:
            raise DraftError("config classes nest too deep")
        for member in cls.members:
            sub_path = path + [member.name]
            sub_global = is_global or member.is_global
            if "SUBOBJECT" in member.macro:
                sub = self.model.classes.get(member.ctype)
                if sub is None:
                    raise DraftError(f"class {member.ctype} not found (used by {cls.name})")
                self.walk(sub, sub_path, sub_global, depth + 1)
            else:
                self.add_option(member, sub_path, sub_global)

    def add_option(self, member: Member, path: list[str], is_global: bool) -> None:
        option_id = ".".join(path)
        bad = [s for s in path if not ID_SEGMENT_RE.match(s) or not PATH_SEGMENT_RE.match(s)]
        if bad or len(path) > 8 or len(option_id) > 128:
            self.report.add("skipped", f"`{option_id}`: the key cannot be used as an option id.")
            return
        try:
            schema = self.value_schema(member, path, level=0, in_item=False)
        except DraftError as err:
            self.report.add("skipped", f"`{option_id}`: {err}")
            return
        schema["title"] = humanize(path[-1])[:80]
        schema["$comment"] = f"Drafted from {member.file}."
        scopes = ["global"] if is_global else ["global", "monitor"]
        if not is_global:
            schema["x-scopes"] = scopes
        self.options[option_id] = order_keys(schema)
        binding: dict[str, Any] = {"global": {"location": LOCATION_GLOBAL, "path": path}}
        if not is_global:
            binding["monitor"] = {"location": LOCATION_MONITOR, "path": path}
        self.bindings[option_id] = binding
        self.order.append((path, member.file))

    # -- value schemas -----------------------------------------------------------------------

    def value_schema(
        self, member: Member, path: list[str], level: int, in_item: bool
    ) -> dict[str, Any]:
        option_id = ".".join(path)
        if member.error:
            raise DraftError(member.error)
        ctype = member.ctype
        default = member.default
        executes = self.is_command(path)
        schema: dict[str, Any]

        if isinstance(default, RuntimeValue):
            self.report.add(
                "runtime", f"`{option_id}`: `{default.source}`, example `{default.example}`."
            )
            default = default.example
            schema_runtime = not in_item
        else:
            schema_runtime = False

        if "LIST" in member.macro:
            schema = self.list_of_groups(member, path, level)
        elif "ENUM" in member.macro:
            names = self.model.enums[ctype]
            if not isinstance(default, EnumValue) or default.enum != ctype:
                raise DraftError(f"enum default is not a {ctype} value")
            schema = {
                "type": "string",
                "enum": names,
                "x-enumLabels": [humanize(n)[:80] for n in names],
                "x-enumCaseInsensitive": True,
                "default": default.name,
            }
        elif ctype == "bool":
            schema = {"type": "boolean", "default": expect(default, bool, option_id)}
        elif ctype == "int":
            value = expect(default, int, option_id)
            schema = {"type": "integer", "minimum": INT32_MIN, "maximum": INT32_MAX,
                      "default": value}
            self.report.add("int_range", f"`{option_id}`")
        elif ctype == "qreal":
            value = default
            if isinstance(value, bool) or not isinstance(value, (int, float)):
                raise DraftError("default is not a number")
            schema = {"type": "number", "default": value}
            self.report.add("number_range", f"`{option_id}`")
        elif ctype == "QString":
            value = "" if default is EMPTY else expect(default, str, option_id)
            schema = {"type": "string", "default": value}
            if value == "" and not in_item:
                self.report.add("empty_default", f"`{option_id}`")
            fmt = self.string_format(path, value)
            if fmt:
                schema["format"] = fmt
                self.report.add("format", f"`{option_id}`: `{fmt}`.")
        elif ctype in ("QStringList", "QList<qreal>"):
            item_type = "string" if ctype == "QStringList" else "number"
            items = [] if default is EMPTY else default
            if not isinstance(items, list) or not all(
                check_scalar(v, item_type) for v in items
            ):
                raise DraftError(f"default is not a list of {item_type}s")
            schema = {"type": "array", "items": {"type": item_type},
                      "maxItems": PLACEHOLDER_MAX_ITEMS, "default": items}
            self.report.add("max_items", f"`{option_id}`")
        elif ctype == "QVariantMap":
            schema = self.map_schema(default, option_id)
        elif ctype == "QVariant" and member.union_types:
            names = [CTYPE_ANYTYPE.get(t) for t in member.union_types]
            if None in names or len(set(names)) != len(names) or not 2 <= len(names) <= 5:
                raise DraftError(f"unsupported union {member.union_types}")
            schema = {"x-anyType": names}
            if "array-of-string" in names:
                schema["maxItems"] = PLACEHOLDER_MAX_ITEMS
                self.report.add("max_items", f"`{option_id}`")
            if default is EMPTY:
                if not in_item:
                    raise DraftError("union option without a default")
            else:
                schema["default"] = default
        else:
            raise DraftError(f"unsupported C++ type {ctype}")

        if executes and (
            schema.get("type") == "string"
            or (schema.get("type") == "array" and schema["items"].get("type") == "string")
            or set(schema.get("x-anyType", ["x"])) <= {"string", "array-of-string"}
        ):
            schema["x-executes"] = True
            if in_item:
                schema.pop("default", None)
            self.report.add("executes", f"`{option_id}`")
        if schema_runtime:
            schema["x-defaultFromTarget"] = True
        if in_item:
            schema["title"] = humanize(path[-1])[:80]
        return schema

    def is_command(self, path: list[str]) -> bool:
        return bool(EXECUTES_NAME_RE.search(path[-1])) or any(
            p in EXECUTES_PARENTS for p in path[:-1]
        )

    @staticmethod
    def string_format(path: list[str], value: str) -> str | None:
        name = path[-1]
        if name == "family" or (len(path) >= 3 and path[-2] == "font" and path[0] == "appearance"):
            return "font-family"
        if value.startswith("root:/") or re.search(r"(Dir|Gif|Pic)$", name):
            return "path"
        return None

    def map_schema(self, default: Any, option_id: str) -> dict[str, Any]:
        entries = as_map(default)
        keys = list(entries)
        is_hypr = bool(keys) and all(is_hyprland_option(k) and ":" in k for k in keys)
        schema: dict[str, Any] = {"type": "object"}
        if is_hypr:
            schema["propertyNames"] = {"format": "hyprland-option"}
            schema["additionalProperties"] = {
                "x-anyType": ["integer", "number", "boolean"], "title": "Value"}
            self.report.add(
                "map_values",
                f"`{option_id}`: keys are Hyprland options; values integer, number or "
                "boolean only.",
            )
        else:
            bad = [k for k in keys if not IDENTIFIER_KEY_RE.match(k)]
            if bad:
                raise DraftError(f"map keys {bad} fit no key format")
            schema["additionalProperties"] = {"type": "number", "title": "Value"}
            self.report.add("map_values", f"`{option_id}`: values are numbers.")
        for k, v in entries.items():
            if isinstance(v, str) or isinstance(v, (list, dict)) or (
                is_hypr is False and isinstance(v, bool)
            ):
                raise DraftError(f"map value for {k!r} does not fit the guessed value type")
        schema["maxProperties"] = PLACEHOLDER_MAX_PROPERTIES
        schema["default"] = entries
        self.report.add("max_props", f"`{option_id}`")
        return schema

    def list_of_groups(self, member: Member, path: list[str], level: int) -> dict[str, Any]:
        option_id = ".".join(path)
        item_class_name = self.model.list_types.get(member.ctype)
        if item_class_name is None:
            raise DraftError(f"list type {member.ctype} not declared with CONFIG_LIST_TYPE")
        item_class = self.model.classes.get(item_class_name)
        if item_class is None:
            raise DraftError(f"class {item_class_name} not found")
        properties: dict[str, Any] = {}
        order: list[str] = []
        for sub in item_class.members:
            if "SUBOBJECT" in sub.macro or "LIST" in sub.macro:
                raise DraftError("nested groups inside list items are not supported yet")
            if not PATH_SEGMENT_RE.match(sub.name):
                raise DraftError(f"item field {sub.name!r} is not a valid property name")
            properties[sub.name] = order_keys(
                self.value_schema(sub, path + [sub.name], level + 1, in_item=True))
            order.append(sub.name)
        default = [] if member.default is EMPTY else member.default
        if not isinstance(default, list) or not all(isinstance(d, dict) for d in default):
            raise DraftError("list default is not a list of groups")
        for item in default:
            unknown = [k for k in item if k not in properties]
            if unknown:
                raise DraftError(f"default items use unknown fields {unknown}")
        item_schema: dict[str, Any] = {"type": "object", "properties": properties}
        if len(order) >= 2:
            item_schema["x-order"] = order
        schema: dict[str, Any] = {"type": "array", "items": item_schema,
                                  "maxItems": PLACEHOLDER_MAX_ITEMS, "x-ordered": True}
        for key in ("id", "name"):
            prop = properties.get(key)
            if prop and prop.get("type") == "string" and all(key in d for d in default):
                schema["x-itemKey"] = key
                item_schema["required"] = [key]
                self.report.add("item_key", f"`{option_id}`: `{key}`.")
                break
        schema["default"] = default
        self.report.add("max_items", f"`{option_id}`")
        self.report.add("ordered", f"`{option_id}`")
        return schema

    # -- Nexus -------------------------------------------------------------------------------

    def apply_nexus(self, rows: list[NexusRow]) -> None:
        by_path: dict[str, list[NexusRow]] = {}
        for row in rows:
            by_path.setdefault(row.path, []).append(row)
        for path, group in sorted(by_path.items()):
            option = self.options.get(path)
            files = ", ".join(sorted({r.file for r in group}))
            if option is None:
                self.report.add("nexus_skipped", f"`{path}` ({files}): no such option.")
                continue
            hints = []
            label = next((r.label for r in group if r.label), None)
            help_text = next((r.help for r in group if r.help), None)
            if label:
                hints.append(f"Nexus label: {label}.")
            if help_text:
                hints.append(f"Nexus help: {help_text}.")
            if hints:
                comment = option["$comment"] + " " + " ".join(hints)
                problem = text_problem(comment, 1000, allow_newline=True)
                if problem:
                    self.report.add("text_dropped", f"`{path}`: Nexus hint ({problem}).")
                else:
                    option["$comment"] = comment
            limits = {(r.minimum, r.maximum, r.step) for r in group
                      if (r.minimum, r.maximum, r.step) != (None, None, None)}
            scales = sorted({r.scale for r in group if r.scale})
            if not limits:
                continue
            if len(limits) > 1:
                self.report.add("nexus_skipped", f"`{path}` ({files}): rows disagree on limits.")
                continue
            lo, hi, step = limits.pop()
            reason = self.limits_problem(option, lo, hi, step)
            if reason:
                self.report.add("nexus_skipped", f"`{path}` ({files}): {reason}.")
                continue
            option["minimum"], option["maximum"] = lo, hi
            if step is not None:
                option["x-step"] = step
            self.options[path] = order_keys(option)
            self.report.add("nexus_applied", f"`{path}`: {lo} to {hi}"
                            + (f", step {step}" if step is not None else "")
                            + (f"; Nexus shows the value {scales[0]}" if scales else "")
                            + f" ({files}).")
            for kind in ("int_range", "number_range"):
                entries = self.report.entries.get(kind, [])
                if f"`{path}`" in entries:
                    entries.remove(f"`{path}`")

    @staticmethod
    def limits_problem(option: dict[str, Any], lo: Any, hi: Any, step: Any) -> str | None:
        kind = option.get("type")
        if kind not in ("integer", "number"):
            return f"option is a {kind or 'union'}, not a number"
        if lo is None or hi is None:
            return "only one of from and to is a plain number"
        if lo > hi:
            return "from is greater than to"
        if kind == "integer" and not (float(lo).is_integer() and float(hi).is_integer()):
            return "limits are not whole numbers for an integer option"
        if step is not None and step <= 0:
            return "step is not positive"
        if not lo <= option["default"] <= hi:
            return f"default {option['default']} is outside {lo} to {hi}"
        return None

    # -- the document ------------------------------------------------------------------------

    def groups(self) -> list[dict[str, Any]]:
        pages: dict[str, dict[str, list[str]]] = {}
        top_keys = {p[0] for p, _ in self.order if len(p) >= 2}
        root_page = "shell_root" if "shell" in top_keys else "shell"
        for path, _ in self.order:
            option_id = ".".join(path)
            if option_id not in self.options:
                continue
            page = path[0] if len(path) >= 2 else root_page
            section = path[1] if len(path) >= 3 else "main"
            if len(path) >= 3 and section == "main":
                section = "main_options"
            pages.setdefault(page, {}).setdefault(section, []).append(option_id)
        result = []
        for page, sections in pages.items():
            result.append({
                "id": page,
                "title": humanize(page),
                "sections": [
                    {"id": sid, "title": "General" if sid == "main" else humanize(sid),
                     "options": opts}
                    for sid, opts in sections.items()
                ],
            })
        return result


def expect(value: Any, kind: type, option_id: str) -> Any:
    if kind is int and isinstance(value, float) and value.is_integer():
        value = int(value)
    if not isinstance(value, kind) or (kind is int and isinstance(value, bool)):
        raise DraftError(f"default {value!r} is not a {kind.__name__}")
    return value


def as_map(value: Any) -> dict[str, Any]:
    """A map default: vmap({...}), {} or a QVariantMap brace list { { key, value }, ... }."""
    if value is EMPTY:
        return {}
    if isinstance(value, dict):
        return value
    if isinstance(value, list) and all(
        isinstance(p, list) and len(p) == 2 and isinstance(p[0], str) for p in value
    ):
        keys = [p[0] for p in value]
        if len(set(keys)) != len(keys):
            raise DraftError("duplicate key in map default")
        return {p[0]: p[1] for p in value}
    raise DraftError("map default is not a map")


def check_scalar(value: Any, kind: str) -> bool:
    if kind == "string":
        return isinstance(value, str)
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def is_hyprland_option(name: str) -> bool:
    """The same rule as in tools/check_schemas.py and the core (schema contract, section 5.3)."""
    parts = name.split(":")
    return len(name) <= 128 and len(parts) <= 8 and all(
        HYPRLAND_OPTION_SEGMENT_RE.fullmatch(p) and "--" not in p and ".." not in p for p in parts
    )


KEY_ORDER = [
    "$ref", "type", "x-anyType", "enum", "x-enumLabels", "x-enumDescriptions",
    "x-enumCaseInsensitive", "format", "minimum", "maximum", "x-step", "x-unit",
    "minLength", "maxLength", "items", "minItems", "maxItems", "x-ordered", "x-itemKey",
    "properties", "x-order", "required", "propertyNames", "additionalProperties",
    "maxProperties", "default", "x-defaultFromTarget", "title", "description", "x-executes",
    "x-scopes", "$comment",
]


def order_keys(schema: dict[str, Any]) -> dict[str, Any]:
    rank = {k: i for i, k in enumerate(KEY_ORDER)}
    return {k: schema[k] for k in sorted(schema, key=lambda k: rank.get(k, len(rank)))}


def version_range(version: str) -> dict[str, str]:
    m = VERSION_RE.match(version)
    if not m:
        raise DraftError(f"--version must be MAJOR.MINOR.PATCH, got {version!r}")
    major, minor = int(m.group(1)), int(m.group(2))
    return {"min": f"{major}.{minor}.0", "max": f"{major}.{minor + 1}.0"}


def build_draft(source: Path, version: str) -> tuple[dict[str, Any], Report]:
    versions = version_range(version)
    report = Report()
    model = read_headers(source)
    builder = Builder(model, report)
    builder.build()
    rows, notes = read_nexus(source)
    report.notes.extend(notes)
    builder.apply_nexus(rows)
    document = {
        "hyprconfigSchema": 1,
        "target": "caelestia",
        "title": "Caelestia",
        "versions": versions,
        "groups": builder.groups(),
        "options": builder.options,
        "storage": {"bindings": builder.bindings},
    }
    problems = check_document(document)
    if problems:
        raise DraftError("the draft breaks the schema contract:\n  " + "\n  ".join(problems))
    return document, report


# --------------------------------------------------------------------------------------------
# Self-check: the parts of the contract the draft can break
# --------------------------------------------------------------------------------------------

URL_RE = re.compile(r"[A-Za-z]+://")
WWW_RE = re.compile(r"(?:^|[^A-Za-z0-9])www\.")
TAG_RE = re.compile(r"<[A-Za-z/!?]")
BIDI_RE = re.compile("[‪-‮⁦-⁩]")


def text_problem(text: str, limit: int, allow_newline: bool) -> str | None:
    """Return why a schema text breaks the contract's text rules (§10), or None."""
    if len(text) > limit:
        return f"longer than {limit} characters"
    for ch in text:
        cp = ord(ch)
        if (cp < 0x20 or 0x7F <= cp <= 0x9F) and not (allow_newline and ch == "\n"):
            return "control character"
    if URL_RE.search(text) or WWW_RE.search(text):
        return "looks like a link"
    if TAG_RE.search(text):
        return "looks like markup"
    if BIDI_RE.search(text):
        return "bidirectional control"
    return None


def value_problem(schema: dict[str, Any], value: Any, where: str) -> list[str]:
    """Check a value against the subset of schema keywords the draft emits."""
    problems: list[str] = []
    if "x-anyType" in schema:
        kinds = schema["x-anyType"]
        ok = (
            (isinstance(value, bool) and "boolean" in kinds)
            or (isinstance(value, int) and not isinstance(value, bool)
                and ("integer" in kinds or "number" in kinds))
            or (isinstance(value, float) and math.isfinite(value) and "number" in kinds)
            or (isinstance(value, str) and "string" in kinds)
            or (isinstance(value, list) and "array-of-string" in kinds
                and all(isinstance(v, str) for v in value))
        )
        return [] if ok else [f"{where}: {value!r} fits none of {kinds}"]
    kind = schema.get("type")
    if kind == "boolean":
        if not isinstance(value, bool):
            problems.append(f"{where}: not a boolean")
    elif kind == "integer":
        if isinstance(value, bool) or not isinstance(value, int) or abs(value) > 2**53 - 1:
            problems.append(f"{where}: not an integer")
    elif kind == "number":
        if isinstance(value, bool) or not isinstance(value, (int, float)) or (
            isinstance(value, float) and not math.isfinite(value)
        ):
            problems.append(f"{where}: not a number")
    elif kind == "string":
        if not isinstance(value, str):
            problems.append(f"{where}: not a string")
        elif len(value) > 4096 or any(
            (ord(c) < 0x20 and c not in "\t\n") or 0x7F <= ord(c) <= 0x9F for c in value
        ):
            problems.append(f"{where}: string too long or with control characters")
        elif "enum" in schema and value not in schema["enum"]:
            problems.append(f"{where}: {value!r} is not in the enum")
    elif kind == "array":
        if not isinstance(value, list):
            problems.append(f"{where}: not a list")
        else:
            if len(value) > schema["maxItems"]:
                problems.append(f"{where}: more than maxItems")
            for i, item in enumerate(value):
                problems += value_problem(schema["items"], item, f"{where}[{i}]")
    elif kind == "object":
        if not isinstance(value, dict):
            problems.append(f"{where}: not an object")
        elif "properties" in schema:
            for key in schema.get("required", []):
                if key not in value:
                    problems.append(f"{where}: missing required {key}")
            for key, item in value.items():
                if key in schema["properties"]:
                    problems += value_problem(schema["properties"][key], item, f"{where}.{key}")
        else:
            if len(value) > schema["maxProperties"]:
                problems.append(f"{where}: more than maxProperties")
            for key, item in value.items():
                fmt = schema.get("propertyNames", {}).get("format", "identifier")
                ok = is_hyprland_option(key) if fmt == "hyprland-option" else bool(
                    IDENTIFIER_KEY_RE.match(key))
                if not ok:
                    problems.append(f"{where}: key {key!r} is not a valid {fmt}")
                problems += value_problem(schema["additionalProperties"], item, f"{where}.{key}")
    else:
        problems.append(f"{where}: unknown type {kind!r}")
    if not problems and isinstance(value, (int, float)) and not isinstance(value, bool):
        if "minimum" in schema and value < schema["minimum"]:
            problems.append(f"{where}: below minimum")
        if "maximum" in schema and value > schema["maximum"]:
            problems.append(f"{where}: above maximum")
    return problems


def composite_depth(schema: dict[str, Any]) -> int:
    if "x-anyType" in schema:
        return 1 if "array-of-string" in schema["x-anyType"] else 0
    kind = schema.get("type")
    if kind == "array":
        return 1 + composite_depth(schema["items"])
    if kind == "object":
        children = list(schema.get("properties", {}).values())
        if "additionalProperties" in schema:
            children.append(schema["additionalProperties"])
        return 1 + max((composite_depth(c) for c in children), default=0)
    return 0


def check_schema_texts(schema: dict[str, Any], where: str) -> list[str]:
    problems: list[str] = []
    for key, limit, newline in (("title", 80, False), ("description", 1000, True),
                                ("$comment", 1000, True)):
        if key in schema:
            problem = text_problem(schema[key], limit, newline)
            if problem:
                problems.append(f"{where} {key}: {problem}")
    for label in schema.get("x-enumLabels", []):
        problem = text_problem(label, 80, False)
        if problem:
            problems.append(f"{where} enum label: {problem}")
    for child in schema.get("properties", {}).values():
        problems += check_schema_texts(child, where)
    for key in ("items", "additionalProperties"):
        if isinstance(schema.get(key), dict):
            problems += check_schema_texts(schema[key], where)
    return problems


def check_document(doc: dict[str, Any]) -> list[str]:
    problems: list[str] = []
    options = doc["options"]
    if len(options) > 5000:
        problems.append("more than 5000 options")
    for option_id, schema in options.items():
        segments = option_id.split(".")
        if not all(ID_SEGMENT_RE.match(s) for s in segments) or len(segments) > 8 \
                or len(option_id) > 128:
            problems.append(f"{option_id}: invalid option id")
        if "title" not in schema or "default" not in schema:
            problems.append(f"{option_id}: missing title or default")
            continue
        problems += value_problem(schema, schema["default"], option_id)
        problems += check_schema_texts(schema, option_id)
        if composite_depth(schema) > 3:
            problems.append(f"{option_id}: lists, groups and maps nest more than 3 levels")
        if len(schema.get("enum", [])) > 256:
            problems.append(f"{option_id}: more than 256 enum values")
        scopes = schema.get("x-scopes", ["global"])
        binding = doc["storage"]["bindings"].get(option_id)
        if binding is None or sorted(binding) != sorted(scopes):
            problems.append(f"{option_id}: binding does not match x-scopes")
        else:
            for scope in scopes:
                if not all(PATH_SEGMENT_RE.match(s) for s in binding[scope]["path"]):
                    problems.append(f"{option_id}: invalid path segment")
    seen: list[str] = []
    for page in doc["groups"]:
        problems += [f"page {page['id']}: {p}"
                     for p in [text_problem(page["title"], 80, False)] if p]
        for section in page["sections"]:
            seen += section["options"]
    if sorted(seen) != sorted(options):
        problems.append("every option must appear in exactly one section")
    paths = sorted(tuple(b["global"]["path"]) for b in doc["storage"]["bindings"].values())
    for a, b in zip(paths, paths[1:]):
        if b[: len(a)] == a:
            problems.append(f"binding paths overlap: {'.'.join(a)} and {'.'.join(b)}")
    return problems


# --------------------------------------------------------------------------------------------
# Output
# --------------------------------------------------------------------------------------------


def render_report(report: Report, doc: dict[str, Any], source_version: str) -> str:
    options = doc["options"]
    monitor = sum(1 for o in options.values() if "monitor" in o.get("x-scopes", []))
    lines = [
        "# Caelestia schema draft: review report",
        "",
        f"Generated by `tools/gen_caelestia_schema.py` from Caelestia {source_version}.",
        "This draft is a starting point. A maintainer finishes and reviews it before it goes",
        "into `schemas/caelestia/`.",
        "",
        f"- Options: {len(options)} ({monitor} also per monitor).",
        f"- Pages: {len(doc['groups'])}. Titles are made from the key names: rewrite them,",
        "  and add descriptions in our own words.",
        f"- Version range: {doc['versions']['min']} to {doc['versions']['max']} (exclusive).",
        "",
    ]
    for note in report.notes:
        lines.append(f"Note: {note}")
    if report.notes:
        lines.append("")
    for kind, title in REPORT_SECTIONS:
        entries = report.entries.get(kind, [])
        if not entries:
            continue
        lines.append(f"## {title} ({len(entries)})")
        lines.append("")
        lines.extend(f"- {e}" for e in entries)
        lines.append("")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Draft a HyprConfig schema from a local Caelestia shell checkout."
    )
    parser.add_argument("source", type=Path,
                        help="local checkout of caelestia-dots/shell at a released tag")
    parser.add_argument("--version", required=True,
                        help="the Caelestia version of the checkout, e.g. 2.6.0")
    parser.add_argument("--output", "-o", type=Path, required=True,
                        help="where to write the draft schema (JSON)")
    parser.add_argument("--report", type=Path,
                        help="where to write the review report (default: next to the output, "
                             "with .report.md)")
    args = parser.parse_args(argv)

    report_path = args.report or args.output.with_suffix(".report.md")
    try:
        source = args.source.resolve(strict=True)
        doc, report = build_draft(source, args.version)
    except (DraftError, OSError) as err:
        print(f"error: {err}", file=sys.stderr)
        return 1

    args.output.write_text(json.dumps(doc, indent=2, ensure_ascii=False) + "\n",
                           encoding="utf-8")
    report_path.write_text(render_report(report, doc, args.version), encoding="utf-8")
    print(f"wrote {args.output} ({len(doc['options'])} options) and {report_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
