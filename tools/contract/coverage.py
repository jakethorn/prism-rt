"""The settings coverage table (tests/contract/setting_coverage.json): for
each render setting, its CLI flag, its prism: RenderSettings key, its C++ SDK
field and its Python attribute, or why a front end has none.

check(table, live) lists what is wrong:
  - a column that is neither filled nor explained (na: by design, gap: missing);
  - a name that the build does not have;
  - a key, a field of the settings structures, a Python attribute or a CLI
    flag that the build has and the table does not list.
render_markdown(table) is the page docs/settings_reference.md.
"""

from __future__ import annotations

import json
import re
from pathlib import Path

COLUMNS = ("cli", "key", "sdk", "python")
TITLES = {"cli": "CLI flag", "key": "`prism:` key", "sdk": "C++ field", "python": "Python"}


def snake(name: str) -> str:
    return re.sub(r"(?<=[a-z0-9])([A-Z])", r"_\1", name.replace("MiB", "Mib")).lower()


def _names(value) -> list[str]:
    if value is None:
        return []
    return [value] if isinstance(value, str) else list(value)


def python_names(row: dict) -> list[str]:
    """The Python names of a row: its own, else the SDK fields' snake_case."""
    if "python" in row:
        return _names(row["python"])
    names = []
    for spec in _names(row.get("sdk")):
        parts = spec.split("::")
        names.append(".".join(parts[:-1]) + "." + snake(parts[-1]) if len(parts) > 1 else snake(spec))
    return names


def columns(row: dict) -> dict[str, list[str]]:
    return {"cli": _names(row.get("cli")), "key": _names(row.get("key")), "sdk": _names(row.get("sdk")),
            "python": python_names(row)}


def load(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def _cpp_key(spec: str) -> str:
    return "prism::" + spec


def _python_key(spec: str) -> str:
    return "prismrt." + spec


def _cpp_exists(spec: str, cpp: dict, headers: str) -> bool:
    if _cpp_key(spec) in cpp:
        return True
    # A type the extractor skips (the backdrop's options): the member's name in the type's declaration.
    owner, _, member = spec.rpartition("::")
    block = re.search(r"struct\s+" + re.escape(owner.split("::")[-1]) + r"\s*\{(.*?)\n\};", headers, re.S)
    return bool(block and re.search(r"\b" + re.escape(member) + r"\b", block.group(1)))


def _python_exists(spec: str, python: dict) -> bool:
    function = re.fullmatch(r"([\w.]+)\((\w+)\)", spec)
    if function:
        entry = python.get(_python_key(function.group(1)))
        if not entry or "overloads" not in entry:
            return False
        return any(p["name"] == function.group(2) for overload in entry["overloads"] for p in overload["params"])
    return _python_key(spec) in python


def check(table: dict, live: dict) -> list[str]:
    """Problems of the table against the live names: live has cli (set of
    flags), keys (set), cpp (declarations), python (declarations or None when
    the package is not built) and headers (text of include/prism)."""
    problems: list[str] = []
    used = {column: set() for column in COLUMNS}
    for row in table["settings"]:
        label = row["setting"]
        cols = columns(row)
        for column in COLUMNS:
            names = cols[column]
            explained = (row.get("na") or {}).get(column) or (row.get("gap") or {}).get(column)
            if names and explained:
                problems.append(f"{label}: {column} is listed and also marked na or gap")
            if not names and not explained:
                problems.append(f"{label}: {column} is neither listed nor explained (na or gap)")
            for column_check in ((row.get("na") or {}), (row.get("gap") or {})):
                for name in column_check:
                    if name not in COLUMNS:
                        problems.append(f"{label}: unknown column {name} in na or gap")
            used[column].update(names)
            for name in names:
                if column == "cli" and name not in live["cli"]:
                    problems.append(f"{label}: the CLI has no flag {name}")
                elif column == "key" and name not in live["keys"]:
                    problems.append(f"{label}: no render setting {name}")
                elif column == "sdk" and not _cpp_exists(name, live["cpp"], live["headers"]):
                    problems.append(f"{label}: no C++ field {name}")
                elif column == "python" and live["python"] is not None and not _python_exists(name, live["python"]):
                    problems.append(f"{label}: no Python attribute {name}")
    # What the build has and the table does not list.
    for key in sorted(live["keys"] - used["key"]):
        problems.append(f"render setting {key} is not in the table")
    containers = {"prism::" + k for k in table["containers"]}
    for struct in table["cpp_structs"]:
        prefix = "prism::" + struct + "::"
        for name, entry in live["cpp"].items():
            if name.startswith(prefix) and entry["kind"] == "field" and "::" not in name[len(prefix):]:
                spec = name[len("prism::"):]
                if spec not in used["sdk"] and name not in containers:
                    problems.append(f"C++ field {spec} is not in the table")
    if live["python"] is not None:
        containers_python = {_python_key(k.replace("::", ".")) for k in table["containers"]}
        for cls in table["python_classes"]:
            prefix = "prismrt." + cls + "."
            for name, entry in live["python"].items():
                if name.startswith(prefix) and entry["kind"] == "property" and "." not in name[len(prefix):]:
                    if name[len("prismrt."):] not in used["python"] and name not in containers_python:
                        problems.append(f"Python attribute {name[len('prismrt.'):]} is not in the table")
    listed = used["cli"] | set(table["flags"])
    for flag in sorted(live["cli"] - listed):
        problems.append(f"CLI flag {flag} is not in the table (a setting row, or flags with its reason)")
    for flag in sorted(set(table["flags"]) - live["cli"]):
        problems.append(f"flags lists {flag}, which the CLI does not have")
    for name, target in table["containers"].items():
        if _cpp_key(name) not in live["cpp"]:
            problems.append(f"containers lists {name}, which does not exist")
    return problems


def render_markdown(table: dict) -> str:
    def cell(row: dict, column: str, names: list[str]) -> str:
        if names:
            return ", ".join(f"`{name}`" for name in names)
        return "none" if (row.get("na") or {}).get(column) else "**missing**"

    lines = [
        "# Settings by front end",
        "",
        "Where each setting lives in the command line, the `prism:` attributes of a `RenderSettings` prim"
        " (Hydra and the command line), the C++ SDK and Python. \"none\" means the front end has no such setting,"
        " with the reason in the last column. **missing** is a gap that is not closed yet.",
        "",
        "This page is generated from `tests/contract/setting_coverage.json`; `tools/contract/check_coverage.py`"
        " fails when a flag, key, field or attribute is not listed there. "
        "Python names are the C++ field names in snake_case unless listed otherwise.",
        "",
        "| Setting | " + " | ".join(TITLES[c] for c in COLUMNS) + " | Notes |",
        "| --- | " + " | ".join("---" for _ in COLUMNS) + " | --- |",
    ]
    for row in table["settings"]:
        cols = columns(row)
        notes = []
        for column in COLUMNS:
            reason = (row.get("na") or {}).get(column) or (row.get("gap") or {}).get(column)
            if reason:
                notes.append(f"{TITLES[column].replace('`', '')}: {reason}")
        cells = [cell(row, c, cols[c]) for c in COLUMNS]
        lines.append(f"| {row['setting']} | " + " | ".join(cells) + " | " + "; ".join(notes).replace("|", "/") + " |")
    lines += ["", "## Command-line flags that are not settings", "", "| Flag | What it is |", "| --- | --- |"]
    for flag, reason in sorted(table["flags"].items()):
        lines.append(f"| `{flag}` | {reason} |")
    return "\n".join(lines) + "\n"
