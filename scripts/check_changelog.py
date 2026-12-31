#!/usr/bin/env python3
"""Check that CHANGELOG.md welcomes people, as "Make a changelog feel like good news" asks.

With a version, it checks that entry. Without one, it checks every entry that
changed since the published main branch. It reads ./CHANGELOG.md.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

from check_writing import git, plain, problems

READER = re.compile(r"\byou(r|rs|'\w+)?\b", re.IGNORECASE)
COLD = re.compile(r"\b(must|not allowed|(refus|reject|forbid|prohibit|den(y|ie))\w*)\b", re.IGNORECASE)
TITLE = re.compile(r"\*\*(.+?)\.\*\*\s+(.*)", re.DOTALL)
# The Web UI cuts a longer one (MAX_OPENING in scripts/internal/online-update).
OPENING_MAX = 400
OUR_WORK = re.compile(r"(bug|fix|chang|remov|minor|misc|various)", re.IGNORECASE)


def entries(changelog: str) -> dict[str, str]:
    """The text of each version, without its heading."""
    parts = re.split(r"^## (\S+).*$", changelog, flags=re.MULTILINE)
    return dict(zip(parts[1::2], parts[2::2], strict=True))


def entry_problems(entry: str) -> list[str]:
    """Name everything that makes a version's entry cold, dry or hard to follow."""
    opening, *items = re.split(r"^- ", entry, flags=re.MULTILINE)
    found = []
    if not READER.search(plain(opening)):
        found.append("needs an opening before the list: tell people what this version gives them")
    if len(plain(opening)) > OPENING_MAX:
        found.append(f"has an opening of more than {OPENING_MAX} characters: the Web UI would cut it")
    if plain(entry).count("!") > 1:
        found.append("has more than one exclamation mark: let the good news speak")
    for item in items:
        title = TITLE.match(item)
        name, text = map(plain, title.groups() if title else (item[:60], ""))
        if not title or not 2 <= len(name.split()) <= 8:
            found.append(f"needs a title in bold, of two to eight words, that ends with a period: {name}")
        elif OUR_WORK.match(name):
            found.append(f"has a title about our work: say what people get: {name}")
        elif not READER.search(name + " " + re.split(r"(?<=[.!?])\s", text)[0]):
            found.append(f'needs "you" in its title or first sentence, what the Web UI shows: {name}')
    for text in map(plain, re.split(r"^\s*- |\n\s*\n", entry, flags=re.MULTILINE)):
        cold = COLD.search(text)
        if cold:
            found.append(f'sounds hostile with "{cold[0]}": say what people can do: {text}')
        found += [f"{why}: {text}" for why in problems(text)]
    return found


def main(versions: list[str]) -> int:
    current = entries(Path("CHANGELOG.md").read_text())
    if not versions:
        base = git("merge-base", "HEAD", "main@{upstream}").strip() or "HEAD"
        published = entries(git("show", f"{base}:CHANGELOG.md"))
        versions = [version for version in current if current[version] != published.get(version)]
    found = [
        f"CHANGELOG.md {version}: {why}"
        for version in versions
        for why in (entry_problems(current[version]) if version in current else ["has no entry"])
    ]
    print("\n".join(found), end="\n" if found else "")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
