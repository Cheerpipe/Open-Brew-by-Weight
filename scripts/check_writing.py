#!/usr/bin/env python3
"""Check the texts people read against "Writing for people" in AGENTS.md.

With no arguments, or with the changed paths, it checks the whole README and
every paragraph of a user guide that changed since the published main branch.
With --texts it checks a JSON object of screen texts read from standard input.
The firmware owns this file; the companion keeps an identical copy.
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RULES = [
    (r";", "has a semicolon: write two sentences"),
    (r"(^|[.] )(On|Off): ", "explains On and Off like a manual: say what people get"),
    (
        r"\b(could|did|does|do|is|are|was|were|has|have|will|can) ?not\b",
        "sounds stiff: use a contraction",
    ),
    (
        r"\b((?<!power )cycles?|extractions?|activator|control is busy|master switch)\b",
        "uses an internal word: see the word table",
    ),
    (r"\bdevice'?s? (password|name)\b", 'calls the controller a device: say "controller"'),
    (r"\bsoftap\b|spare slot", "names something people never see"),
    (r"\b60[ -]s(econd)? (\w+ )?limit\b", "names a limit nobody explained: say what happens"),
]
# Sections written for developers or in legal terms.
OTHER_SECTIONS = {
    "Credits",
    "Developer map",
    "Development",
    "Disclaimer",
    "Key policies",
    "License",
    "Repository boundaries",
}
SCREEN_TEXTS = {
    "src/web/locales/en.json",
    "companion/page.html",
    "companion/ui-off.html",
    "gateway/setup.html",
    "gateway/strings.json",
}
REMINDER = (
    "warning: texts for people changed: your final report needs the text report "
    "(docs/UX_WRITING.md in the firmware, step 10)"
)


def problems(text: str) -> list[str]:
    """Name every writing rule a paragraph breaks."""
    sentences = re.split(r"(?<=[.!?])\**\s+", text)
    found = [why for pattern, why in RULES if re.search(pattern, text, re.IGNORECASE)]
    if text.count("(") != text.count(")"):
        found.append("has an open parenthesis: it looks cut off")
    if len(sentences) > 5:
        found.append("has more than 5 sentences: split it or cut it")
    lengths = [len(sentence.split()) for sentence in sentences]
    if any(length > 30 for length in lengths):
        found.append("has a sentence of more than 30 words")
    if any(max(row) < 6 for row in zip(lengths, lengths[1:], lengths[2:], strict=False)):
        found.append("sounds chopped: join the short sentences")
    return found


def screen_problems(text: str) -> list[str]:
    """Check a screen text, which also has to be short."""
    parts = [part for part in re.split(r"\||\n+", text) if part]
    long = ["is too long: keep what people need now"] if any(len(p) > 250 for p in parts) else []
    return [why for part in parts for why in problems(part)] + long


def sections(markdown: str) -> str:
    """Blank the code examples, comments and sections that follow other rules."""
    markdown = re.sub(
        r"<!--.*?-->|^ *(`{3,}|~{3,}).*?^ *\1",
        lambda match: "\n" * match[0].count("\n"),
        markdown,
        flags=re.DOTALL | re.MULTILINE,
    )
    lines, keep = [], True
    for line in markdown.splitlines():
        if line.startswith("## "):
            keep = line[3:].strip() not in OTHER_SECTIONS
        lines.append(line if keep else "")
    return "\n".join(lines)


def plain(markdown: str) -> str:
    """Return what a person reads: no code, link targets or tags."""
    text = re.sub(r"`[^`]*`", "code", markdown)
    text = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", text)
    return " ".join(re.sub(r"<[^>]+>|&\w+;|\[!\w+\]", " ", text).split())


def paragraphs(markdown: str) -> list[tuple[int, str]]:
    """Split a guide into paragraphs, list items and table cells, with their lines."""
    found: list[tuple[int, str]] = []
    start, lines = 0, list[str]()
    for number, raw in enumerate([*sections(markdown).splitlines(), ""], 1):
        line = re.sub(r"^(\s*>)+", "", raw).strip()
        item = re.match(r"([-*]|\d+\.|#+)\s+", line)
        table = line.startswith("|")
        if lines and (not line or item or table):
            found.append((start, plain(" ".join(lines))))
            lines = []
        if table:
            found += [(number, cell.strip()) for cell in plain(line).split("|") if cell.strip()]
        elif line:
            start = start if lines else number
            lines.append(line[item.end() :] if item else line)
            if line.startswith("#"):
                found.append((start, plain(lines.pop())))
    return found


def guides() -> set[str]:
    """The user guides: what the README and the docs index link outside those sections."""
    found = set()
    for index in (ROOT / "README.md", ROOT / "docs/README.md"):
        if index.is_file():
            for link in re.findall(r"\]\(([\w./-]+\.md)[#)]", sections(index.read_text())):
                target = (index.parent / link).resolve()
                if target.is_file() and target.is_relative_to(ROOT):
                    found.add(str(target.relative_to(ROOT)))
    return found - {"README.md", "docs/README.md"}


def git(*args: str) -> str:
    result = subprocess.run(["git", *args], cwd=ROOT, text=True, capture_output=True, check=False)
    return result.stdout if result.returncode == 0 else ""


def guide_problems() -> list[str]:
    """Check the README, and in the guides each paragraph that isn't published yet."""
    base = git("merge-base", "HEAD", "main@{upstream}").strip() or "HEAD"
    changed = set(git("diff", "--name-only", base, "--", "*.md").splitlines())
    changed |= set(git("ls-files", "--others", "--exclude-standard", "--", "*.md").splitlines())
    published = {text for name in changed for _, text in paragraphs(git("show", f"{base}:{name}"))}
    return [
        f"{name}:{line}: {why}: {text}"
        for name in ["README.md", *sorted(guides() & changed)]
        for line, text in paragraphs((ROOT / name).read_text())
        if name == "README.md" or text not in published
        for why in problems(text)
    ]


def main(args: list[str]) -> int:
    if args == ["--texts"]:
        texts: dict[str, str] = json.load(sys.stdin)
        found = [f"{key} {why}: {t}" for key, t in texts.items() for why in screen_problems(t)]
    else:
        found = guide_problems()
        if {re.sub(r"^\./", "", path) for path in args} & (guides() | SCREEN_TEXTS | {"README.md"}):
            print(REMINDER)
    print("\n".join(found), end="\n" if found else "")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
