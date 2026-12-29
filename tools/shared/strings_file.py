r"""Reads and writes the plain text game strings files.

Each line holds one `key = value` entry. Lines that start with `#` and blank
lines are skipped. The key is the text before the first `=`, the value the
text after it, both with spaces and tabs trimmed. In a value, `\n` stands for
a line break, `\f` for a page break and `\\` for a backslash; other
backslashes, such as the one in the `\{review}` marker, stay as they are. A
value in double quotes keeps its leading and trailing spaces.

The engine reads the same format in src/trx/game/game_strings/text.c.
"""

from collections.abc import Iterable

BOM = chr(0xFEFF)
SPACE = " \t\r"
ESCAPES = {"n": "\n", "f": "\f", "\\": "\\"}
HEADER = (
    "# For usage, refer to the documentation here:",
    "# https://lostartefacts.dev/trx/docs/stable/game_strings",
)


class StringsFileError(ValueError):
    pass


def unescape_value(value: str) -> str:
    if len(value) >= 2 and value[0] == '"' and value[-1] == '"':
        value = value[1:-1]
    result: list[str] = []
    i = 0
    while i < len(value):
        if value[i] == "\\" and i + 1 < len(value) and value[i + 1] in ESCAPES:
            result.append(ESCAPES[value[i + 1]])
            i += 2
        else:
            result.append(value[i])
            i += 1
    return "".join(result)


def escape_value(value: str) -> str:
    result: list[str] = []
    for i, char in enumerate(value):
        if char == "\n":
            result.append("\\n")
        elif char == "\f":
            result.append("\\f")
        elif char == "\\" and i + 1 < len(value) and value[i + 1] in ESCAPES:
            result.append("\\\\")
        else:
            result.append(char)
    escaped = "".join(result)
    if escaped != escaped.strip(SPACE) or (
        len(escaped) >= 2 and escaped[0] == '"' and escaped[-1] == '"'
    ):
        escaped = f'"{escaped}"'
    return escaped


def parse_strings(text: str, name: str = "<strings>") -> dict[str, str]:
    """Return the entries of a strings file in file order. A later entry with
    the same key replaces an earlier one.
    """
    entries: dict[str, str] = {}
    text = text.removeprefix(BOM)
    for line_num, line in enumerate(text.split("\n"), start=1):
        line = line.strip(SPACE)
        if not line or line.startswith("#"):
            continue
        key, sep, value = line.partition("=")
        key = key.strip(SPACE)
        if not sep or not key:
            raise StringsFileError(f"{name}:{line_num}: expected 'key = value'")
        entries[key] = unescape_value(value.strip(SPACE))
    return entries


def check_key(key: str) -> None:
    if (
        not key
        or key != key.strip(SPACE)
        or "=" in key
        or "\n" in key
        or key.startswith("#")
    ):
        raise StringsFileError(f"invalid game string key: {key!r}")


def format_strings(groups: Iterable[Iterable[tuple[str, str]]]) -> str:
    """Return the text of a strings file that holds the given groups of
    entries, with a blank line between groups.
    """
    blocks = ["\n".join(HEADER)]
    for group in groups:
        lines = []
        for key, value in group:
            check_key(key)
            if not isinstance(value, str):
                raise StringsFileError(f"{key}: value is not a string: {value!r}")
            escaped = escape_value(value)
            lines.append(f"{key} = {escaped}" if escaped else f"{key} =")
        if lines:
            blocks.append("\n".join(lines))
    return "\n\n".join(blocks) + "\n"
