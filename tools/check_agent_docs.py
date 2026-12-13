#!/usr/bin/env python3
"""Enforce AGENTS.md size cap, .omp/RULES.md parity and hard-rule coverage, and no tracked .env files.

Rule bullets are `- ` items at column 0. A bullet continues on indented lines that
directly follow it. In `.omp/RULES.md` and the AGENTS.md hard-rule section, any other
list syntax, and any text after the first bullet that is not such a continuation, is
rejected so that no rule text can be dropped or left ambiguous. Fenced code there is
rejected too; elsewhere it is an example and supplies no headings or bullets.
"""

from __future__ import annotations

import os
from pathlib import Path
import re
import subprocess
import sys

AGENT_INSTRUCTIONS_MAX_BYTES = 32_768
STICKY_RULES_MAX_BYTES = 4_096
MIN_HARD_RULES = 5
ALLOWED_ENV_TEMPLATES = frozenset({".env.example", ".env.sample", ".env.template"})
HARD_RULES_HEADING = "## Infinite RFQ Hard Rules"
ALLOW_SKIP_ENV = "INFINITE_RFQ_HYGIENE_ALLOW_UNREACHABLE_GITDIR"
# `git rev-parse --local-env-vars` plus the pathspec switches: none may redirect the check.
GIT_OVERRIDE_ENV = frozenset(
    {
        "GIT_ALTERNATE_OBJECT_DIRECTORIES",
        "GIT_COMMON_DIR",
        "GIT_CONFIG",
        "GIT_CONFIG_COUNT",
        "GIT_CONFIG_PARAMETERS",
        "GIT_DIR",
        "GIT_GRAFT_FILE",
        "GIT_ICASE_PATHSPECS",
        "GIT_GLOB_PATHSPECS",
        "GIT_IMPLICIT_WORK_TREE",
        "GIT_INDEX_FILE",
        "GIT_LITERAL_PATHSPECS",
        "GIT_NOGLOB_PATHSPECS",
        "GIT_NO_REPLACE_OBJECTS",
        "GIT_OBJECT_DIRECTORY",
        "GIT_PREFIX",
        "GIT_REPLACE_REF_BASE",
        "GIT_SHALLOW_FILE",
        "GIT_WORK_TREE",
    }
)
ATX_HEADING = re.compile(r" {0,3}(#{1,6})(?:[ \t]+|$)(.*)")
LIST_ITEM = re.compile(r"[ \t]*(?:[-+*]|[0-9]{1,9}[.)])(?:[ \t]|$)")
# A marker followed by 1-4 spaces of padding; otherwise content starts one column after it.
LIST_MARKER = re.compile(r" {0,3}(?:[-+*]|([0-9]{1,9})[.)])(?: {1,4}(?=\S)| |$)")
FENCE = re.compile(r" {0,3}(`{3,}|~{3,})(.*)")
SETEXT_UNDERLINE = re.compile(r" {0,3}(?:=+|-+)[ \t]*")


def git_env() -> dict[str, str]:
    return {k: v for k, v in os.environ.items() if k not in GIT_OVERRIDE_ENV}


def heading(line: str) -> tuple[int, str] | None:
    """(level, normalized text) of a CommonMark ATX heading, else None."""
    match = ATX_HEADING.match(line)
    if match is None:
        return None
    words = match.group(2).split()
    if words and not words[-1].strip("#"):
        words.pop()  # closing sequence
    return len(match.group(1)), " ".join(words)


def fenced_lines(lines: list[str]) -> set[int]:
    """Indices of CommonMark fenced code lines, opener and closer included.

    A fence opens with 3+ backticks (info without backticks) or tildes, indented 0-3 columns
    past the open list item's content, and closes on an as-long run of the same character with
    nothing after it. An unclosed fence runs to the end of the document, or of its list item:
    a non-blank line indented less than the item's content ends both.
    """
    code: set[int] = set()
    fence: tuple[str, int] | None = None
    columns = [0]  # document root, then each open list item's content column
    paragraph = False
    for index, raw in enumerate(lines):
        line = raw.rstrip(" \t").expandtabs(4)
        if line and not line.startswith(" " * columns[-1]):
            if paragraph and not (LIST_ITEM.match(line) or heading(line) or FENCE.match(line)):
                continue
            while not line.startswith(" " * columns[-1]):
                columns.pop()
            fence = None
            paragraph = False
        content = line[columns[-1]:]
        if fence:
            code.add(index)
            match = FENCE.fullmatch(content)
            if match and match[1][0] == fence[0] and len(match[1]) >= fence[1] and not match[2]:
                fence = None
            continue
        # The first line of an item can open a fence itself. Only a nonempty
        # item (numbered 1 for ordered lists) can interrupt a paragraph.
        while marker := LIST_MARKER.match(content):
            empty = marker.end() == len(content)
            if paragraph and (empty or (marker[1] and int(marker[1]) != 1)):
                break
            if not empty or (index + 1 < len(lines) and lines[index + 1].strip(" \t")):
                columns.append(columns[-1] + marker.end() + int(empty))
            content = content[marker.end():]
            paragraph = False
        match = FENCE.fullmatch(content)
        if match and not (match[1][0] == "`" and "`" in match[2]):
            code.add(index)
            fence = (match[1][0], len(match[1]))
            paragraph = False
        else:
            paragraph = bool(content) and not heading(content) and not (
                paragraph and SETEXT_UNDERLINE.fullmatch(content)
            )
    return code


def setext_headings(lines: list[str], code: set[int]) -> list[str]:
    """Normalized text of setext headings: the paragraph lines directly above a `=`/`-` underline."""
    texts: list[str] = []
    paragraph: list[str] = []
    for index, line in enumerate(lines):
        if index in code or not line.strip() or heading(line):
            paragraph = []
        elif paragraph and SETEXT_UNDERLINE.fullmatch(line):
            texts.append(" ".join(" ".join(paragraph).split()))
            paragraph = []
        else:
            paragraph.append(line)
    return texts


def extract_markdown_bullets(
    lines: list[str], label: str = "", errors: list[str] | None = None, first_line: int = 1
) -> list[str]:
    """Whitespace-folded `- ` bullets. With `errors`, report syntax that could hide rule text."""
    bullets: list[list[str]] = []
    attached = False
    code = fenced_lines(lines)
    for index, line in enumerate(lines):
        number = first_line + index
        text = line.strip()
        if index in code:
            attached = False
            if errors is not None and index - 1 not in code:
                errors.append(f"{label}:{number}: fenced code is not allowed in rule text: {text!r}")
        elif line.startswith("- ") and text != "-" and not re.fullmatch(r"(?:-[ \t]*){3,}", line):
            bullets.append([text[2:]])
            attached = True
        elif not text or heading(line):
            if text and bullets and errors is not None:
                errors.append(f"{label}:{number}: heading inside rule list")
            attached = False
        elif LIST_ITEM.match(line):
            attached = False
            if errors is not None:
                errors.append(f"{label}:{number}: unsupported list syntax (use `- ` at column 0): {text!r}")
        elif attached and (errors is None or line[0] in " \t"):
            bullets[-1].append(text)
        elif bullets and errors is not None:
            errors.append(
                f"{label}:{number}: text after rule bullets must directly continue a bullet "
                f"on an indented line: {text!r}"
            )
    return [" ".join(" ".join(parts).split()) for parts in bullets]


def extract_section_bullets(
    lines: list[str], heading_text: str, label: str, errors: list[str]
) -> list[str] | None:
    """Require a unique heading so a repeated section cannot hide later rules.

    Fenced examples supply no headings; a setext heading with the same text is a repeat.
    """
    wanted = heading(heading_text)
    assert wanted is not None
    code = fenced_lines(lines)
    headings = {i: found for i, line in enumerate(lines) if i not in code and (found := heading(line))}
    starts = [i for i, found in headings.items() if found[1] == wanted[1]]
    if len(starts) != 1 or headings[starts[0]] != wanted or wanted[1] in setext_headings(lines, code):
        return None
    end = next((i for i, found in headings.items() if i > starts[0] and found[0] <= wanted[0]), len(lines))
    return extract_markdown_bullets(lines[starts[0] + 1 : end], label, errors, starts[0] + 2)


def read_doc(path: Path, label: str, limit: int, errors: list[str]) -> list[str] | None:
    """Lines of a regular UTF-8 file of at most `limit` bytes, read no further than the limit."""
    if not path.is_file() or path.is_symlink():
        errors.append(f"{label} must exist as a regular file")
        return None
    with path.open("rb") as source:
        raw = source.read(limit + 1)
    if len(raw) > limit:
        errors.append(f"{label} exceeds {limit} bytes")
        return None
    try:
        return raw.decode("utf-8").splitlines()
    except UnicodeDecodeError as exc:
        errors.append(f"{label} is not valid UTF-8 (byte {exc.start})")
        return None


def tracked_env_files(root: Path) -> list[str]:
    """Tracked `.env` / `.env.<suffix>` basenames, excluding the allowed templates."""
    proc = subprocess.run(
        ["git", "--git-dir", str(root / ".git"), "--work-tree", str(root), "-C", str(root), "ls-files", "-z"],
        capture_output=True,
        env=git_env(),
    )
    if proc.returncode:
        raise OSError(os.fsdecode(proc.stderr).strip() or f"git exited {proc.returncode}")
    paths = (os.fsdecode(p) for p in proc.stdout.split(b"\0") if p)
    return [
        p
        for p in paths
        if (name := p.rsplit("/", 1)[-1]) not in ALLOWED_ENV_TEMPLATES
        and (name == ".env" or name.startswith(".env."))
    ]


def check_repo(root: Path) -> list[str]:
    errors: list[str] = []
    agents = read_doc(root / "AGENTS.md", "AGENTS.md", AGENT_INSTRUCTIONS_MAX_BYTES, errors)
    rules = read_doc(root / ".omp" / "RULES.md", ".omp/RULES.md", STICKY_RULES_MAX_BYTES, errors)

    hard_rules: set[str] = set()
    if agents is not None:
        section = extract_section_bullets(agents, HARD_RULES_HEADING, "AGENTS.md", errors)
        if section is None or len(set(section)) < MIN_HARD_RULES:
            errors.append(
                f"AGENTS.md must have at least {MIN_HARD_RULES} distinct `- ` rule bullets "
                f"under `{HARD_RULES_HEADING}` exactly once"
            )
        hard_rules = set(section or ())

    if rules is not None:
        rules_bullets = set(extract_markdown_bullets(rules, ".omp/RULES.md", errors))
        if not rules_bullets:
            errors.append(".omp/RULES.md has no `- ` rule bullets")
        elif agents is not None:
            agents_bullets = set(extract_markdown_bullets(agents))
            for bullet in sorted(rules_bullets - agents_bullets):
                errors.append(f".omp/RULES.md bullet missing verbatim from AGENTS.md: {bullet}")
            for bullet in sorted(hard_rules - rules_bullets):
                errors.append(f".omp/RULES.md is missing hard rule from AGENTS.md: {bullet}")

    try:
        if not (root / ".git").exists():
            raise FileNotFoundError(f"no .git at {root}")
        tracked_env = tracked_env_files(root)
        if tracked_env:
            errors.append("tracked .env file(s): " + ", ".join(map(repr, tracked_env)))
    except OSError as exc:
        if os.environ.get(ALLOW_SKIP_ENV) == "1":
            print(f"SKIPPED: tracked-.env git check ({ALLOW_SKIP_ENV}=1): {exc}", file=sys.stderr)
        else:
            errors.append(
                f"cannot verify tracked .env files via git ({exc}); "
                f"use a Git checkout or set {ALLOW_SKIP_ENV}=1 to skip"
            )
    return errors


def main(argv: list[str] | None = None) -> int:
    args = argv if argv is not None else sys.argv[1:]
    root = Path(args[0]).resolve() if args else Path(__file__).resolve().parents[1]
    errors = check_repo(root)
    if errors:
        sys.stderr.write("agent docs hygiene check failed:\n" + "\n".join(errors) + "\n")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
