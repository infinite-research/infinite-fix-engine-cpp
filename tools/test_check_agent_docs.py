"""Run with python3 -m unittest discover -s tools -p 'test_check_agent_docs.py'."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

import check_agent_docs as checker

REPO_ROOT = Path(__file__).resolve().parents[1]
AGENTS_FIXTURE = """# AGENTS

## CI / PR Checklist

- Checklist one.
- Checklist two.

## Infinite RFQ Hard Rules

Run the checker after instruction edits.

- Hard rule one.
- Hard rule two,
  wrapped.

## Later

- Not a hard rule.
"""
RULES_FIXTURE = "# Rules\n\n- Checklist one.\n- Hard rule one.\n- Hard rule two, wrapped.\n"


def write_docs(root: Path, agents: str = AGENTS_FIXTURE, rules: str = RULES_FIXTURE) -> None:
    (root / ".omp").mkdir(exist_ok=True)
    (root / "AGENTS.md").write_text(agents, encoding="utf-8")
    (root / ".omp/RULES.md").write_text(rules, encoding="utf-8")


class AgentDocsHygieneTests(unittest.TestCase):
    def test_repository_passes(self) -> None:
        self.assertEqual([], checker.check_repo(REPO_ROOT))

    def test_requires_every_repository_hard_rule(self) -> None:
        agents = (REPO_ROOT / "AGENTS.md").read_text(encoding="utf-8")
        rules = (REPO_ROOT / ".omp/RULES.md").read_text(encoding="utf-8")
        hard_rules = checker.extract_section_bullets(agents, checker.HARD_RULES_HEADING)
        self.assertTrue(hard_rules)
        sticky = checker.extract_markdown_bullets(rules)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            for rule in sorted(hard_rules or ()):
                self.assertIn(rule, sticky)
                kept = "".join(f"- {bullet}\n" for bullet in sorted(sticky - {rule}))
                write_docs(root, agents, kept)
                errors = checker.check_repo(root)
                self.assertTrue(
                    any("missing hard rule" in e and rule[:80] in e for e in errors), rule
                )

    def test_hard_rules_are_whole_normalized_bullets_with_extra_checklist_allowed(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            write_docs(root)
            self.assertEqual([], checker.check_repo(root))

            # Omitting a mandatory hard rule fails even though checklist bullets remain
            write_docs(root, rules="# Rules\n\n- Checklist one.\n- Hard rule two, wrapped.\n")
            errors = checker.check_repo(root)
            self.assertEqual(
                [".omp/RULES.md is missing hard rule from AGENTS.md: Hard rule one."], errors
            )

            # A truncated bullet is neither parity-compliant nor a hard rule
            write_docs(root, rules="# Rules\n\n- Hard rule one.\n- Hard rule two,\n")
            errors = checker.check_repo(root)
            self.assertIn(".omp/RULES.md bullet missing verbatim from AGENTS.md: Hard rule two,", errors)
            self.assertTrue(any("missing hard rule" in e and "wrapped." in e for e in errors))

            # A duplicate heading must not hide later rules.
            for agents in (
                AGENTS_FIXTURE.replace(checker.HARD_RULES_HEADING, "## Other Rules"),
                AGENTS_FIXTURE.replace("- Hard rule two,", "## Infinite RFQ Hard Rules\n\n- Hard rule two,"),
                AGENTS_FIXTURE.replace("- Hard rule two,", "##  Infinite RFQ Hard Rules  \n\n- Hard rule two,"),
                "# AGENTS\n\n- Checklist one.\n\n## Infinite RFQ Hard Rules\n\nNo bullets.\n",
            ):
                write_docs(root, agents, "# Rules\n\n- Checklist one.\n")
                errors = checker.check_repo(root)
                self.assertTrue(any("under `## Infinite RFQ Hard Rules`" in e for e in errors))

    def test_enforces_size_parity_and_fail_closed_git_env_guard(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            write_docs(root)
            self.assertEqual([], checker.check_repo(root))

            # Bullet drift fails
            (root / ".omp/RULES.md").write_text(
                RULES_FIXTURE + "- Unmatched rule.\n", encoding="utf-8"
            )
            errors = checker.check_repo(root)
            self.assertTrue(any("missing verbatim from AGENTS.md" in e for e in errors))

            # Oversized AGENTS.md fails
            write_docs(root, AGENTS_FIXTURE + "x" * checker.AGENT_INSTRUCTIONS_MAX_BYTES)
            errors = checker.check_repo(root)
            self.assertTrue(any("AGENTS.md is" in e for e in errors))

            # Unreachable .git fails closed unless opt-in env is set
            write_docs(root)
            (root / ".git").write_text("gitdir: /nonexistent/worktree\n", encoding="utf-8")
            with mock.patch.dict(os.environ, {}, clear=False):
                os.environ.pop("INFINITE_RFQ_HYGIENE_ALLOW_UNREACHABLE_GITDIR", None)
                errors = checker.check_repo(root)
            self.assertTrue(any("cannot verify tracked .env" in e for e in errors))
            with mock.patch.dict(
                os.environ, {"INFINITE_RFQ_HYGIENE_ALLOW_UNREACHABLE_GITDIR": "1"}
            ):
                self.assertEqual([], checker.check_repo(root))

            # Oversized .omp/RULES.md fails
            (root / ".git").unlink()
            (root / ".omp/RULES.md").write_text(
                RULES_FIXTURE + "- " + ("x" * checker.STICKY_RULES_MAX_BYTES) + "\n",
                encoding="utf-8",
            )
            errors = checker.check_repo(root)
            self.assertTrue(any(".omp/RULES.md is" in e for e in errors))

            # Missing .omp/RULES.md fails
            (root / ".omp/RULES.md").unlink()
            errors = checker.check_repo(root)
            self.assertTrue(any(".omp/RULES.md must exist" in e for e in errors))

    def test_detects_tracked_env_despite_global_excludes_while_allowing_templates(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory).resolve()
            excludes = base / "global-excludes"
            excludes.write_text(".env\n.env.*\n", encoding="utf-8")
            global_config = base / "global-gitconfig"
            global_config.write_text(f"[core]\n\texcludesFile = {excludes}\n", encoding="utf-8")
            root = base / "repo"
            ambient = {"GIT_CONFIG_GLOBAL": str(global_config), "GIT_CONFIG_NOSYSTEM": "1"}
            with mock.patch.dict(os.environ, ambient):
                subprocess.run(["git", "init", "-q", str(root)], check=True)
                write_docs(root)

                def track(*paths: str) -> None:
                    for path in paths:
                        (root / path).parent.mkdir(parents=True, exist_ok=True)
                        (root / path).write_text("KEY=placeholder\n", encoding="utf-8")
                    subprocess.run(["git", "-C", str(root), "add", "-f", "--", *paths], check=True)

                # The ambient global exclude is active: a plain add refuses the template
                (root / ".env.example").write_text("KEY=example\n", encoding="utf-8")
                refused = subprocess.run(
                    ["git", "-C", str(root), "add", "--", ".env.example"], capture_output=True
                )
                self.assertNotEqual(0, refused.returncode)

                templates = [".env.example", ".env.sample", ".env.template", "sub/.env.example"]
                track(*templates)
                self.assertEqual([], checker.check_repo(root))

                secrets = [".env", ".env.local", "sub/.env", "sub/deep/.env.production"]
                track(*secrets)
                errors = checker.check_repo(root)
            self.assertEqual(1, len(errors))
            self.assertEqual(sorted(secrets), sorted(errors[0].split(": ", 1)[1].split(", ")))


if __name__ == "__main__":
    unittest.main()
