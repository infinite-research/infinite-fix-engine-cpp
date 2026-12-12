#!/usr/bin/env python3
"""Enforce AGENTS.md size cap, .omp/RULES.md parity and hard-rule coverage, and no tracked .env files.

Rule bullets are `- ` items at column 0. A bullet continues on indented lines that
directly follow it. In `.omp/RULES.md` and the AGENTS.md hard-rule section, any other
list syntax, and any text after the first bullet that is not such a continuation, is
rejected so that no rule text can be dropped or left ambiguous.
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


def extract_markdown_bullets(
    lines: list[str], label: str = "", errors: list[str] | None = None, first_line: int = 1
) -> list[str]:
    """Whitespace-folded `- ` bullets. With `errors`, report syntax that could hide rule text."""
    bullets: list[list[str]] = []
    attached = False
    for number, line in enumerate(lines, first_line):
        text = line.strip()
        if line.startswith("- ") and text != "-" and not re.fullmatch(r"(?:-[ \t]*){3,}", line):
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
    """Require a unique heading so a repeated section cannot hide later rules."""
    wanted = heading(heading_text)
    assert wanted is not None
    starts = [i for i, line in enumerate(lines) if (heading(line) or (0, ""))[1] == wanted[1]]
    if len(starts) != 1 or heading(lines[starts[0]]) != wanted:
        return None
    end = starts[0] + 1
    while end < len(lines) and (heading(lines[end]) or (9, ""))[0] > wanted[0]:
        end += 1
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
