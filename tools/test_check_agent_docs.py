"""Run with python3 -m unittest discover -s tools -p 'test_check_agent_docs.py'."""

from __future__ import annotations

import os
from pathlib import Path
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


if __name__ == "__main__":
    unittest.main()
