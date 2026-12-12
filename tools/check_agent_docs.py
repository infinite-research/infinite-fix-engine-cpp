#!/usr/bin/env python3
"""Enforce AGENTS.md size cap, .omp/RULES.md parity and hard-rule coverage, and no tracked .env files."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys

AGENT_INSTRUCTIONS_MAX_BYTES = 32_768
STICKY_RULES_MAX_BYTES = 4_096
ALLOWED_ENV_TEMPLATES = frozenset({".env.example", ".env.sample", ".env.template"})
HARD_RULES_HEADING = "## Infinite RFQ Hard Rules"


def extract_markdown_bullets(text: str) -> set[str]:
    bullets: set[str] = set()
    current: list[str] | None = None
    for line in text.splitlines():
        if line.startswith("- "):
            if current is not None:
                bullets.add(" ".join(" ".join(current).split()))
            current = [line[2:].strip()]
        elif current is not None and line.startswith("  ") and line.strip():
            current.append(line.strip())
        else:
            if current is not None:
                bullets.add(" ".join(" ".join(current).split()))
                current = None
    if current is not None:
        bullets.add(" ".join(" ".join(current).split()))
    return bullets


def extract_section_bullets(text: str, heading: str) -> set[str] | None:
    """Require a unique heading so a repeated section cannot hide later rules."""
    lines = text.splitlines()
    starts = [i for i, line in enumerate(lines) if " ".join(line.split()).rstrip("# ") == heading]
    if len(starts) != 1:
        return None
    body: list[str] = []
    for line in lines[starts[0] + 1 :]:
        if line.startswith(("# ", "## ")):
            break
        body.append(line)
    return extract_markdown_bullets("\n".join(body))


def check_repo(root: Path) -> list[str]:
    errors: list[str] = []
    agents_path = root / "AGENTS.md"
    rules_path = root / ".omp" / "RULES.md"

    agents_text: str | None = None
    hard_rules: set[str] = set()
    if not agents_path.is_file() or agents_path.is_symlink():
        errors.append("AGENTS.md must exist as a regular file")
    else:
        raw_agents = agents_path.read_bytes()
        if len(raw_agents) > AGENT_INSTRUCTIONS_MAX_BYTES:
            errors.append(
                f"AGENTS.md is {len(raw_agents)} bytes "
                f"(limit {AGENT_INSTRUCTIONS_MAX_BYTES} bytes)"
            )
        agents_text = raw_agents.decode("utf-8")
        hard_rules = extract_section_bullets(agents_text, HARD_RULES_HEADING) or set()
        if not hard_rules:
            errors.append(f"AGENTS.md must have `- ` rule bullets under `{HARD_RULES_HEADING}` exactly once")

    if not rules_path.is_file() or rules_path.is_symlink():
        errors.append(".omp/RULES.md must exist as a regular file")
    else:
        raw_rules = rules_path.read_bytes()
        if len(raw_rules) > STICKY_RULES_MAX_BYTES:
            errors.append(
                f".omp/RULES.md is {len(raw_rules)} bytes "
                f"(limit {STICKY_RULES_MAX_BYTES} bytes)"
            )
        rules_bullets = extract_markdown_bullets(raw_rules.decode("utf-8"))
        if not rules_bullets:
            errors.append(".omp/RULES.md has no `- ` rule bullets")
        elif agents_text is not None:
            agents_bullets = extract_markdown_bullets(agents_text)
            for bullet in sorted(rules_bullets):
                if bullet not in agents_bullets:
                    errors.append(
                        f".omp/RULES.md bullet missing verbatim from AGENTS.md: {bullet[:80]}"
                    )
            for bullet in sorted(hard_rules - rules_bullets):
                errors.append(f".omp/RULES.md is missing hard rule from AGENTS.md: {bullet[:80]}")

    if (root / ".git").exists():
        try:
            proc = subprocess.run(
                [
                    "git",
                    "-C",
                    str(root),
                    "ls-files",
                    "--",
                    ".env",
                    ".env.*",
                    "**/.env",
                    "**/.env.*",
                ],
                capture_output=True,
                text=True,
                check=True,
            )
            tracked_env = [
                p
                for p in proc.stdout.splitlines()
                if p and Path(p).name not in ALLOWED_ENV_TEMPLATES
            ]
            if tracked_env:
                errors.append("tracked .env file(s): " + ", ".join(tracked_env))
        except (OSError, subprocess.CalledProcessError) as exc:
            if os.environ.get("INFINITE_RFQ_HYGIENE_ALLOW_UNREACHABLE_GITDIR") == "1":
                print(
                    f"SKIPPED: tracked-.env git check (unreadable .git; opt-in set): {exc}",
                    file=sys.stderr,
                )
            else:
                errors.append(
                    f"cannot verify tracked .env files via git ({exc}); "
                    "fix gitdir or set INFINITE_RFQ_HYGIENE_ALLOW_UNREACHABLE_GITDIR=1"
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
