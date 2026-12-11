"""Run with python3 -m unittest discover -s tools -p 'test_check_agent_docs.py'."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

import check_agent_docs as checker


class AgentDocsHygieneTests(unittest.TestCase):
    def test_repository_passes(self) -> None:
        root = Path(__file__).resolve().parents[1]
        self.assertEqual([], checker.check_repo(root))

    def test_enforces_size_parity_and_fail_closed_git_env_guard(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            (root / ".omp").mkdir()
            (root / "AGENTS.md").write_text("# AGENTS\n\n- Keep rule one.\n", encoding="utf-8")
            (root / ".omp/RULES.md").write_text("# Rules\n\n- Keep rule one.\n", encoding="utf-8")
            self.assertEqual([], checker.check_repo(root))

            # Bullet drift fails
            (root / ".omp/RULES.md").write_text("# Rules\n\n- Unmatched rule.\n", encoding="utf-8")
            errors = checker.check_repo(root)
            self.assertTrue(any("missing verbatim from AGENTS.md" in e for e in errors))

            # Oversized AGENTS.md fails
            (root / "AGENTS.md").write_text(
                "x" * (checker.AGENT_INSTRUCTIONS_MAX_BYTES + 1), encoding="utf-8"
            )
            (root / ".omp/RULES.md").write_text("# Rules\n\n- Keep rule one.\n", encoding="utf-8")
            errors = checker.check_repo(root)
            self.assertTrue(any("AGENTS.md is" in e for e in errors))

            # Unreachable .git fails closed unless opt-in env is set
            (root / "AGENTS.md").write_text("# AGENTS\n\n- Keep rule one.\n", encoding="utf-8")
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
            (root / "AGENTS.md").write_text("# AGENTS\n\n- Keep rule one.\n", encoding="utf-8")
            (root / ".omp/RULES.md").write_text(
                "# Rules\n\n- " + ("x" * checker.STICKY_RULES_MAX_BYTES) + "\n",
                encoding="utf-8",
            )
            errors = checker.check_repo(root)
            self.assertTrue(any(".omp/RULES.md is" in e for e in errors))

            # Missing .omp/RULES.md fails
            (root / ".omp/RULES.md").unlink()
            errors = checker.check_repo(root)
            self.assertTrue(any(".omp/RULES.md must exist" in e for e in errors))
    def test_detects_root_and_nested_tracked_env_while_allowing_examples(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            subprocess.run(["git", "init", "-q", str(root)], check=True)
            (root / ".omp").mkdir()
            (root / "AGENTS.md").write_text("# AGENTS\n\n- Rule one.\n", encoding="utf-8")
            (root / ".omp/RULES.md").write_text("# Rules\n\n- Rule one.\n", encoding="utf-8")
            (root / ".env.example").write_text("KEY=example\n", encoding="utf-8")
            subprocess.run(["git", "-C", str(root), "add", ".env.example"], check=True)
            self.assertEqual([], checker.check_repo(root))

            (root / "sub").mkdir()
            (root / "sub/.env").write_text("SECRET=1\n", encoding="utf-8")
            subprocess.run(["git", "-C", str(root), "add", "-f", "sub/.env"], check=True)
            errors = checker.check_repo(root)
            self.assertTrue(any("sub/.env" in e for e in errors))


if __name__ == "__main__":
    unittest.main()
