"""Run with python3 -m unittest discover -s tools -p 'test_check_agent_docs.py'."""

from __future__ import annotations

import contextlib
import errno
import io
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import unittest
from unittest import mock

import check_agent_docs as checker

REPO_ROOT = Path(__file__).resolve().parents[1]
HARD_RULES = """- Hard rule one.
- Hard rule two,
  wrapped.
- Hard rule three.
- Hard rule four.
- Hard rule five.
"""
AGENTS_FIXTURE = f"""# AGENTS

## CI / PR Checklist

- Checklist one.
- Checklist two.

## Infinite RFQ Hard Rules

Run the checker after instruction edits.

{HARD_RULES}
## Later

- Not a hard rule.
"""
RULES_FIXTURE = "# Rules\n\n- Checklist one.\n" + HARD_RULES
SECTION_ERROR = "under `## Infinite RFQ Hard Rules`"


def git(*args: str) -> None:
    subprocess.run(["git", *args], env=checker.git_env(), capture_output=True, check=True)


def write_docs(root: Path, agents: str = AGENTS_FIXTURE, rules: str = RULES_FIXTURE) -> None:
    (root / ".omp").mkdir(exist_ok=True)
    (root / "AGENTS.md").write_text(agents, encoding="utf-8")
    (root / ".omp/RULES.md").write_text(rules, encoding="utf-8")


def track(root: Path, *paths: str) -> None:
    for path in paths:
        (root / path).parent.mkdir(parents=True, exist_ok=True)
        (root / path).write_text("KEY=placeholder\n", encoding="utf-8")
    git("-C", str(root), "add", "-f", "--", *paths)


class AgentDocsHygieneTests(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.base = Path(directory.name).resolve()
        isolated = {"GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"}
        patcher = mock.patch.dict(os.environ, isolated)
        patcher.start()
        self.addCleanup(patcher.stop)
        os.environ.pop(checker.ALLOW_SKIP_ENV, None)

    def make_repo(self, agents: str = AGENTS_FIXTURE, rules: str = RULES_FIXTURE, name: str = "repo") -> Path:
        root = self.base / name
        git("init", "-q", str(root))
        write_docs(root, agents, rules)
        return root

    def assert_docs(self, agents: str, rules: str, expected: str | None) -> None:
        write_docs(self.root, agents, rules)
        errors = checker.check_repo(self.root)
        if expected is None:
            self.assertEqual([], errors)
        else:
            self.assertTrue(any(expected in e for e in errors), (expected, errors))

    def test_repository_hard_rules_are_mandatory(self) -> None:
        agents = (REPO_ROOT / "AGENTS.md").read_text(encoding="utf-8")
        rules = (REPO_ROOT / ".omp/RULES.md").read_text(encoding="utf-8")
        self.root = self.make_repo(agents, rules)
        self.assertEqual([], checker.check_repo(self.root))
        hard_rules = checker.extract_section_bullets(
            checker.split_lines(agents), checker.HARD_RULES_HEADING, "AGENTS.md", []
        )
        self.assertGreaterEqual(len(set(hard_rules or ())), 5)
        sticky = checker.extract_markdown_bullets(checker.split_lines(rules))
        for rule in sorted(hard_rules or ()):
            kept = "".join(f"- {bullet}\n" for bullet in sorted(set(sticky) - {rule}))
            self.assert_docs(agents, kept, f"missing hard rule from AGENTS.md: {rule}")
        # Exercise the five-to-four floor without depending on real rule wrapping.
        moved_rule = "- Hard rule two,\n  wrapped.\n"
        moved = AGENTS_FIXTURE.replace(moved_rule, "").replace("## Later\n", "## Later\n" + moved_rule)
        self.assert_docs(moved, RULES_FIXTURE.replace(moved_rule, ""), "at least 5 distinct")
        for blank in ("\u00a0", "\u2028", "\v", "\f"):
            with self.subTest(blank=blank):
                self.assert_docs(AGENTS_FIXTURE.replace("Hard rule five.", blank),
                                 RULES_FIXTURE.replace("Hard rule five.", blank), "at least 5 distinct")
        for duplicate in ("Hard rule four.\u00a0", "Hard\u00a0rule four.", "Hard rule\u2028four."):
            with self.subTest(duplicate=duplicate):
                self.assert_docs(AGENTS_FIXTURE.replace("Hard rule five.", duplicate),
                                 RULES_FIXTURE.replace("Hard rule five.", duplicate), "at least 5 distinct")
        self.assert_docs(AGENTS_FIXTURE, RULES_FIXTURE.replace("rule five.", "rule\u00a0five."), None)
        sixth = "- A sixth rule,\n  continued.\n"
        self.assert_docs(AGENTS_FIXTURE.replace(HARD_RULES, HARD_RULES + sixth),
                         RULES_FIXTURE + "- A sixth rule, continued.\n", None)

    def test_hard_rule_section_boundaries(self) -> None:
        self.root = self.make_repo()
        heading = checker.HARD_RULES_HEADING
        # An H1, or an H2 with up to three leading spaces, ends the section before `- Not a hard rule.`
        for agents in (
            AGENTS_FIXTURE,
            AGENTS_FIXTURE.replace("## Later", "   ## Later"),
            AGENTS_FIXTURE.replace("## Later", "# Later"),
            AGENTS_FIXTURE.replace("## Later", "   # Later"),
            AGENTS_FIXTURE.replace("## Later", "\nLater\n-----"),
            AGENTS_FIXTURE.replace("## Later", "\nMore\nexamples\n==="),
            AGENTS_FIXTURE + "\n    Infinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\nOrdinary prose\n[ref]: /url\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[ref]: /url\nOrdinary prose\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[ref]: /a(b\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[ref]: /a)(b\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[ref]: <a\nb>\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[ref]: <a\\ \nb>\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[ref]: <a\\\t\nb>\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n> [ref]: <a\\\nb\\ \nc>\n> Infinite RFQ Hard Rules\n> ---\n",
            AGENTS_FIXTURE + "\n[a]: /a\n    prose\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + f"\n[ref]: AGENTS.md\n---\n<custom-tag>\n{heading}\n",
            AGENTS_FIXTURE + f"\n[ref]: AGENTS.md\n===\n<div>\n{heading}\n",
            AGENTS_FIXTURE.replace(heading, f"  {heading} ##"),
        ):
            self.assert_docs(agents, RULES_FIXTURE, None)
        # Optional checklist extras: none, some or all of them.
        for rules in (RULES_FIXTURE.replace("- Checklist one.\n", ""), RULES_FIXTURE + "- Checklist two.\n"):
            self.assert_docs(AGENTS_FIXTURE, rules, None)
        for divider in ("---", "***", "___", "    ***", "    ___", "\t***"):
            agents = AGENTS_FIXTURE.replace("- Checklist one.\n", f"- Checklist one.\n{divider}\nUnrelated paragraph.\n")
            self.assert_docs(agents, RULES_FIXTURE, None)
        self.assert_docs(AGENTS_FIXTURE, RULES_FIXTURE.replace("# Rules", "Rules\n-----"), None)
        # Four columns beyond the list prefix is paragraph text, even with spaced stars.
        wrapped = AGENTS_FIXTURE.replace("- Checklist one.", "- Checklist one.\n      * * *\nStill attached.")
        self.assert_docs(wrapped, RULES_FIXTURE, "missing verbatim")
        self.assert_docs(wrapped, RULES_FIXTURE.replace("Checklist one.", "Checklist one. * * * Still attached."), None)
        for quote in ("> Note.", "> Note.\ncontinued.", "  > Note.\n  > More.", "> - Note."):
            quoted = AGENTS_FIXTURE.replace("- Checklist one.", "- Checklist one.\n" + quote)
            self.assert_docs(quoted, RULES_FIXTURE, None)
        self.assert_docs(AGENTS_FIXTURE.replace("- Checklist one.", "- Checklist one.\n> - Note."),
                         RULES_FIXTURE + "- Note.\n", "missing verbatim")
        # Outside the strict areas a checklist bullet includes its unindented continuation.
        lazy = AGENTS_FIXTURE.replace("- Checklist two.\n", "- Checklist two,\ncontinued lazily.\n")
        self.assert_docs(lazy, RULES_FIXTURE + "- Checklist two, continued lazily.\n", None)
        self.assert_docs(lazy, RULES_FIXTURE + "- Checklist two,\n", "missing verbatim from AGENTS.md: Checklist two,")
        for agents in (
            AGENTS_FIXTURE.replace(heading, "## Other Rules"),
            AGENTS_FIXTURE.replace("- Hard rule two,", f"{heading}\n\n- Hard rule two,"),
            AGENTS_FIXTURE.replace("- Hard rule two,", "##  Infinite RFQ Hard Rules  \n\n- Hard rule two,"),
            AGENTS_FIXTURE.replace("## Later", f"   {heading}"),
            AGENTS_FIXTURE.replace("## Later", "### Infinite RFQ Hard Rules"),
            AGENTS_FIXTURE.replace(heading, "#" + heading),
            AGENTS_FIXTURE.replace("- Hard rule five.\n", ""),
            AGENTS_FIXTURE.replace("- Hard rule five.", "- Hard rule four."),
            AGENTS_FIXTURE.replace(HARD_RULES, "No bullets.\n"),
            # Setext headings with the same text repeat the section, single- or multi-line.
            AGENTS_FIXTURE + "\nInfinite RFQ Hard Rules\n-----------------------\n",
            AGENTS_FIXTURE + "\n  Infinite RFQ   Hard Rules\n  ===\n",
            AGENTS_FIXTURE + "\n## Infinite RFQ\u00a0Hard Rules\n\n- Unchecked rule.\n",
            AGENTS_FIXTURE + "\nInfinite RFQ\u00a0Hard Rules\n---\n\n- Unchecked rule.\n",
            AGENTS_FIXTURE + "\n## Intro\n\n  Infinite RFQ   Hard Rules\n===\n",
            AGENTS_FIXTURE + "\nInfinite RFQ\nHard Rules\n---\n",
            AGENTS_FIXTURE + "\n[ref]: /url\nInfinite RFQ Hard Rules\n---\n- Additional rule.\n",
            AGENTS_FIXTURE + f"\n[ref]: AGENTS.md\n===\n<custom-tag>\n{heading}\n",
            AGENTS_FIXTURE + f"\n[ref]: AGENTS.md\n--\n<custom-tag>\n{heading}\n",
            AGENTS_FIXTURE + "\n[ref]: /a(b)\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[a]: /a\n    [b]: /b\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[a]: /a\n\t[b]: /b\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n[read\\\nfirst]: /guide\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + '\n[guide]: /guide "Read\\\nfirst"\nInfinite RFQ Hard Rules\n---\n',
            AGENTS_FIXTURE + "\n[guide]: <read\\\nfirst>\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n> [ref]: <a\\\nb\\\nc>\n> Infinite RFQ Hard Rules\n> ---\n",
            AGENTS_FIXTURE + '\n[a]: /a\n[b]: <b b>\n  "caption"\nInfinite RFQ\nHard Rules\n===\n',
            AGENTS_FIXTURE + "\n## Examples\n---\nInfinite RFQ Hard Rules\n---\n",
            AGENTS_FIXTURE + "\n- Infinite RFQ Hard Rules\n  ---\n",
            AGENTS_FIXTURE + f"---\n    ```\n  {heading}\n  ```\n",
            AGENTS_FIXTURE.replace(HARD_RULES, "Later\n-----\n\n" + HARD_RULES),
            AGENTS_FIXTURE.replace(heading, "Infinite RFQ Hard Rules\n---"),
        ):
            self.assert_docs(agents, RULES_FIXTURE, SECTION_ERROR)
        # A detached definition before a new heading is still inside the strict section.
        self.assert_docs(AGENTS_FIXTURE.replace("## Later", "\n[ref]: /url\nLater\n-----"),
                         RULES_FIXTURE, "must directly continue a bullet")
        self.assert_docs(AGENTS_FIXTURE.replace("## Later", "\n[ref]: /url\n---"),
                         RULES_FIXTURE, "thematic break")
        # An unindented === after a list paragraph is lazy text, not its underline.
        # An unindented --- ends the list with a thematic break.
        for extra in (
            "\n  Infinite RFQ   Hard Rules\n===\n",
            "Infinite RFQ Hard Rules\n---\n",
            "\nIntro.\nInfinite RFQ Hard Rules\n---\n",
        ):
            self.assert_docs(AGENTS_FIXTURE + extra, RULES_FIXTURE, None)

    def test_fenced_examples_supply_no_headings_or_rules(self) -> None:
        self.root = self.make_repo()
        heading = checker.HARD_RULES_HEADING
        example = f"{heading}\n\n# Not a boundary\n- Hard rule one.\n- Example only.\nInfinite RFQ Hard Rules\n---\n"
        checklist = "## CI / PR Checklist"
        # Examples beside the real section: backtick or tilde, indented, longer and nested fences, in a list item.
        for fence in (
            f"```markdown\n{example}```\n",
            f"~~~\n{example}~~~~~\n",
            f"   ```\n{example}  ```   \n",
            f"````\n```\n{example}```\n~~~\n````\n",
            f"~~~\n```\n{example}~~~\n",
            f"- Example list.\n  ```\n  {heading}\n  - Example only.\n  ```\n",
            f"- ```md\n  {heading}\n  - Example only.\n  ```\n",
            f"1. ~~~\n   {heading}\n   - Example only.\n   ~~~\n",
            f"- Outer\n  - ```\n    {heading}\n    - Example only.\n  ```\n  {heading}\n  ```\n",
        ):
            self.assert_docs(AGENTS_FIXTURE.replace(checklist, fence + "\n" + checklist), RULES_FIXTURE, None)
            trailing = AGENTS_FIXTURE + "\n## Examples\n\n" + fence
            self.assert_docs(trailing, RULES_FIXTURE, None)
            # Checklist text inside an example is not a copyable bullet.
            self.assert_docs(trailing, RULES_FIXTURE + "- Example only.\n", "missing verbatim")
        # An unclosed fence in a list item ends with the item, so the root heading stays visible.
        unclosed_item = AGENTS_FIXTURE.replace("- Checklist two.\n", f"- Checklist two.\n  ```\n  {heading}\n")
        self.assert_docs(unclosed_item, RULES_FIXTURE, None)
        # Not fences: four-space indentation and backticks in a backtick info string.
        for opener in ("    ```\n", "``` a`b\n"):
            self.assert_docs(AGENTS_FIXTURE.replace(checklist, opener + "\n" + checklist), RULES_FIXTURE, None)
        # The heading or whole section only inside an example, or hidden by an open fence, does not count.
        for opener, closer in (
            ("```", "```"),
            ("~~~", "~~~"),
            ("```", ""),
            ("```", "~~~"),
            ("````", "```"),
            ("```", "```bash"),
            ("```", "    ```"),
            ("Text.\n2. example\n   ```", "```"),
        ):
            hidden = AGENTS_FIXTURE.replace(heading, f"{opener}\n{heading}").replace("## Later", f"{closer}\n## Later")
            self.assert_docs(hidden, RULES_FIXTURE, SECTION_ERROR)

    def test_html_blocks_cannot_supply_headings_or_rules(self) -> None:
        self.root = self.make_repo()
        for start, end in (
            ("<!--", "-->"), ("<pre>", "</PRE>"), ("<script>", "</script>"),
            ("<?xml", "?>"), ("<!DOCTYPE", ">"), ("<!doctype", ">"), ("<![CDATA[", "]]>"),
            ("<div>", ""), ('<custom-tag id="x">', ""),
        ):
            def block(text: str) -> str:
                return f"{start}\n{text}\n{end}\n\n"

            hidden = AGENTS_FIXTURE if end else AGENTS_FIXTURE.replace("\n\n", "\n")
            self.assert_docs(block(hidden), RULES_FIXTURE, SECTION_ERROR)
            example = block(checker.HARD_RULES_HEADING + "\n- Example only.\n~~~")
            self.assert_docs(example + AGENTS_FIXTURE, RULES_FIXTURE, None)
            self.assert_docs(example + AGENTS_FIXTURE, RULES_FIXTURE + "- Example only.\n", "missing verbatim")
        self.assert_docs("<!--\n" + AGENTS_FIXTURE, RULES_FIXTURE, SECTION_ERROR)
        self.assert_docs(AGENTS_FIXTURE, "<!--\n" + RULES_FIXTURE + "-->\n", "HTML block")
        self.assert_docs(AGENTS_FIXTURE.replace("- Hard rule one.", "<!--\n- Hard rule one.\n-->"),
                         RULES_FIXTURE, "HTML block")
        for prefix in ("- <!--\n  Example.\n", "> <pre>\n> Example.\n", "```\n<!--\n```\n"):
            self.assert_docs(prefix + AGENTS_FIXTURE, RULES_FIXTURE, None)
        heading = checker.HARD_RULES_HEADING
        for inline in ("<custom-tag id=>", "<em>Note</em>"):
            self.assert_docs(AGENTS_FIXTURE.replace(heading, f"{inline}\n{heading}"), RULES_FIXTURE, None)
        # Without a list prefix, a complete tag starts a new GFM block until the next blank.
        tagged = AGENTS_FIXTURE.replace("- Checklist two.", '<custom-tag id="x">\n- Checklist two.')
        self.assert_docs(tagged, RULES_FIXTURE, None)
        self.assert_docs(tagged, RULES_FIXTURE + "- Checklist two.\n", "missing verbatim")
        indented_tagged = AGENTS_FIXTURE.replace("- Checklist two.", '  <custom-tag id="x">\n- Checklist two.')
        self.assert_docs(
            indented_tagged,
            RULES_FIXTURE.replace("- Checklist one.\n", "") + "- Checklist two.\n",
            None,
        )
        # Exact outside custom tag after list starts an HTML block (only one heading in Pandoc GFM),
        # while a properly indented inline custom tag stays in the list paragraph and exposes a duplicate.
        outside_tag = AGENTS_FIXTURE + f"\n- Example.\n<custom-tag>\n{heading}\n- Additional rule.\n"
        self.assert_docs(outside_tag, RULES_FIXTURE, None)
        self.assert_docs(outside_tag, RULES_FIXTURE + "- Additional rule.\n", "missing verbatim")
        for indented_tag in (
            AGENTS_FIXTURE + f"\n- Example.\n  <custom-tag>\n  {heading}\n  - Additional rule.\n",
            AGENTS_FIXTURE + f"\n- Example.\n  <custom-tag>\n{heading}\n- Additional rule.\n",
        ):
            self.assert_docs(indented_tag, RULES_FIXTURE, SECTION_ERROR)

    def test_fenced_code_is_rejected_in_rule_text(self) -> None:
        self.root = self.make_repo()
        fenced = "fenced code is not allowed in rule text"
        for fence, closed in (
            ("```\n## Later\n- Hidden rule.\n```\n", True),
            ("  ```\n  - Hidden rule.\n  ```\n", True),
            ("~~~\nunclosed\n", False),
            ("- ~~~\n  - Hidden rule.\n  ~~~\n", True),
        ):
            # Preamble, between rules, and after the last rule; rules after a closed fence stay in the section.
            for agents in (
                AGENTS_FIXTURE.replace("Run the checker", fence + "\nRun the checker"),
                AGENTS_FIXTURE.replace("- Hard rule three.\n", "- Hard rule three.\n" + fence),
                AGENTS_FIXTURE.replace("- Hard rule five.\n", "- Hard rule five.\n" + fence),
            ):
                write_docs(self.root, agents, RULES_FIXTURE)
                errors = checker.check_repo(self.root)
                self.assertTrue(any(fenced in e for e in errors), errors)
                if closed:
                    self.assertFalse(any(SECTION_ERROR in e for e in errors), errors)
            self.assert_docs(AGENTS_FIXTURE, fence + RULES_FIXTURE, f".omp/RULES.md:1: {fenced}")
            self.assert_docs(AGENTS_FIXTURE, RULES_FIXTURE + fence, fenced)

    def test_rule_bullets_are_whole_and_unambiguous(self) -> None:
        self.root = self.make_repo()
        self.assert_docs(
            AGENTS_FIXTURE,
            RULES_FIXTURE.replace("- Hard rule one.\n", ""),
            "missing hard rule from AGENTS.md: Hard rule one.",
        )
        truncated = RULES_FIXTURE.replace("  wrapped.\n", "")
        self.assert_docs(AGENTS_FIXTURE, truncated, "missing verbatim from AGENTS.md: Hard rule two,")
        self.assert_docs(AGENTS_FIXTURE, truncated, "missing hard rule from AGENTS.md: Hard rule two, wrapped.")
        self.assert_docs(AGENTS_FIXTURE, RULES_FIXTURE + "- Unmatched rule.\n", "missing verbatim")
        # A backtick in the info string makes this lazy text, not a new fenced block.
        for underline in ("===", "  ---"):
            last = "- Hard rule five.\n"
            appended = f"{last}``` a`b\n{underline}\n- Hard rule six.\n"
            self.assert_docs(AGENTS_FIXTURE.replace(last, appended), RULES_FIXTURE,
                             "missing hard rule from AGENTS.md: Hard rule six.")
        for payload in (
            "[ref]: /url", "[ref]:\n  /url", "\t[ref]: /url", "[read\\\n  first]: /guide",
            '[guide]: /guide "Read\\\n  first"', "[guide]: <read\\\n  first>",
        ):
            write_docs(self.root, AGENTS_FIXTURE.replace("Hard rule one.", payload),
                       RULES_FIXTURE.replace("Hard rule one.", payload))
            errors = checker.check_repo(self.root)
            for label, source in (("AGENTS.md", AGENTS_FIXTURE), (".omp/RULES.md", RULES_FIXTURE)):
                line = checker.split_lines(source).index("- Hard rule one.") + 1
                self.assertTrue(any(f"{label}:{line}: link reference definition" in e for e in errors), errors)
            self.assertTrue(any(SECTION_ERROR in e for e in errors), errors)
        for payload in (
            "[ref](/url)", "`[ref]: /url`", "[guide]: <read\n  first>",
            "[guide]: <read\\ \n  first>", "[guide]: <read\\\t\n  first>",
            "[guide]: <read\\\n  more\\ \n  first>",
            "[Read guide](/guide)", "Read the [guide](/guide).", "Read the [](/guide) guide.",
            "\\[](/guide)", "[](/a) then [read](/b).",
        ):
            self.assert_docs(AGENTS_FIXTURE.replace("Hard rule one.", payload),
                             RULES_FIXTURE.replace("Hard rule one.", payload), None)
        # Links with empty or whitespace labels render no rule text, even when mirrored in both files.
        for payload in (
            "[](/guide)", "[ \t](/guide)", "[\u00a0](/guide)", '[](</a b> "Title")',
            "[](/a(b)c 'Title')", "[](/a) [ ](/b)", "[](/a)\n  [](/b)",
        ):
            write_docs(self.root, AGENTS_FIXTURE.replace("Hard rule one.", payload),
                       RULES_FIXTURE.replace("Hard rule one.", payload))
            errors = checker.check_repo(self.root)
            for label, source in (("AGENTS.md", AGENTS_FIXTURE), (".omp/RULES.md", RULES_FIXTURE)):
                line = checker.split_lines(source).index("- Hard rule one.") + 1
                self.assertIn(f"{label}:{line}: rule bullet has no visible text", errors, payload)
            self.assertTrue(any(SECTION_ERROR in e for e in errors), (payload, errors))
        # Matching text in both files cannot turn a heading into a rule.
        for underline in ("  ---", "  ==="):
            last = "- Hard rule five.\n"
            nested = last + underline + "\n"
            self.assert_docs(AGENTS_FIXTURE.replace(last, nested), RULES_FIXTURE.replace(last, nested),
                             "heading inside rule list")
        unsupported = "unsupported list syntax"
        ambiguous = "must directly continue a bullet"
        for extra, expected in (
            (" - Hard rule six.\n", unsupported),
            ("* Hard rule six.\n", unsupported),
            ("+ Hard rule six.\n", unsupported),
            ("1. Hard rule six.\n", unsupported),
            ("2) Hard rule six.\n", unsupported),
            ("-\tHard rule six.\n", unsupported),
            ("  - Nested rule.\n", unsupported),
            ("-\n", unsupported),
            ("- - -\n", unsupported),
            ("  ***\n", unsupported),
            ("  ___\n", unsupported),
            ("    ***\n", unsupported),
            ("    ___\n", unsupported),
            ("\t***\n", unsupported),
            ("  > Note.\n", "blockquote"),
            ("### Notes\n", "heading inside rule list"),
            ("lazy continuation.\n", ambiguous),
            ("\n  Second paragraph.\n", ambiguous),
            ("\nTrailing prose.\n", ambiguous),
        ):
            agents = AGENTS_FIXTURE.replace("- Hard rule five.\n", "- Hard rule five.\n" + extra)
            self.assert_docs(agents, RULES_FIXTURE, expected)
            self.assert_docs(AGENTS_FIXTURE, RULES_FIXTURE + extra, expected)
        rules_lines = RULES_FIXTURE.count("\n")
        self.assert_docs(AGENTS_FIXTURE, RULES_FIXTURE + "\nTrailing.\n", f".omp/RULES.md:{rules_lines + 2}: text after")
        # The section preamble may not hide a rule in another list syntax either.
        self.assert_docs(
            AGENTS_FIXTURE.replace("Run the checker", "* Hidden rule.\n\nRun the checker"),
            RULES_FIXTURE,
            unsupported,
        )
        # Directly nested markers (including `- - [ref]: /url`) and indented-code payloads are rejected.
        for payload in (
            "- [ref]: /url",
            "- Nested rule.",
            "* Nested rule.",
            "+ Nested rule.",
            "1. Nested rule.",
            "2) Nested rule.",
            "  - Nested rule.",
            "   - Nested rule.",
            "\t- Nested rule.",
            "-\tNested rule.",
            "-",
        ):
            write_docs(
                self.root,
                AGENTS_FIXTURE.replace("Hard rule one.", payload),
                RULES_FIXTURE.replace("Hard rule one.", payload),
            )
            errors = checker.check_repo(self.root)
            for label, source in (("AGENTS.md", AGENTS_FIXTURE), (".omp/RULES.md", RULES_FIXTURE)):
                line = checker.split_lines(source).index("- Hard rule one.") + 1
                self.assertTrue(any(f"{label}:{line}: {unsupported}" in e for e in errors), (payload, errors))
            self.assertTrue(any(SECTION_ERROR in e for e in errors), (payload, errors))
        self.assertEqual([], checker.extract_markdown_bullets(["- - [ref]: /url", "- - Nested rule."]))
        for payload in (
            "    Indented code rule.",
            "  \tIndented code rule.",
            "\t\tIndented code rule.",
            "\t  Indented code rule.",
            "    [ref]: /url",
            "    - Indented dash.",
        ):
            write_docs(
                self.root,
                AGENTS_FIXTURE.replace("Hard rule one.", payload),
                RULES_FIXTURE.replace("Hard rule one.", payload),
            )
            errors = checker.check_repo(self.root)
            for label, source in (("AGENTS.md", AGENTS_FIXTURE), (".omp/RULES.md", RULES_FIXTURE)):
                line = checker.split_lines(source).index("- Hard rule one.") + 1
                self.assertTrue(
                    any(f"{label}:{line}: indented code is not allowed in rule text" in e for e in errors),
                    (payload, errors),
                )
            self.assertTrue(any(SECTION_ERROR in e for e in errors), (payload, errors))
        self.assert_docs(
            AGENTS_FIXTURE + "\n-     Checklist code.\n",
            RULES_FIXTURE + "- Checklist code.\n",
            "missing verbatim",
        )
        # Positive controls: punctuation that is not a nested marker and 1-4 expanded padding spaces.
        for payload in (
            "-flag rule.",
            "*emphasized* rule.",
            "+1 rule.",
            "1.5x rule.",
            "1234567890. ten digits.",
            " Two-space padding.",
            "   Four-space padding.",
            "\tSpace-tab padding.",
            "\t Space-tab-space padding.",
        ):
            self.assert_docs(
                AGENTS_FIXTURE.replace("Hard rule one.", payload),
                RULES_FIXTURE.replace("Hard rule one.", payload),
                None,
            )
        # Wrapped lines must meet the marker's expanded content column in strict areas.
        base_wrap = "- Hard rule two,\n  wrapped.\n"
        for under_indented in (
            "- Hard rule two,\n wrapped.\n",
            "-  Hard rule two,\n  wrapped.\n",
            "-   Hard rule two,\n  wrapped.\n",
            "-   Hard rule two,\n   wrapped.\n",
            "- \tHard rule two,\n  wrapped.\n",
            "- \tHard rule two,\n   wrapped.\n",
            "-    Hard rule two,\n    wrapped.\n",
            "-    Hard rule two,\n\twrapped.\n",
        ):
            self.assert_docs(AGENTS_FIXTURE.replace(base_wrap, under_indented), RULES_FIXTURE, ambiguous)
            self.assert_docs(AGENTS_FIXTURE, RULES_FIXTURE.replace(base_wrap, under_indented), ambiguous)
        for valid_wrap in (
            "- Hard rule two,\n  wrapped.\n",
            "- Hard rule two,\n\twrapped.\n",
            "- Hard rule two,\n      wrapped.\n",
            "-  Hard rule two,\n   wrapped.\n",
            "-   Hard rule two,\n    wrapped.\n",
            "-   Hard rule two,\n\twrapped.\n",
            "- \tHard rule two,\n    wrapped.\n",
            "- \tHard rule two,\n\twrapped.\n",
            "-    Hard rule two,\n     wrapped.\n",
            "-    Hard rule two,\n\t wrapped.\n",
        ):
            self.assert_docs(
                AGENTS_FIXTURE.replace(base_wrap, valid_wrap),
                RULES_FIXTURE.replace(base_wrap, valid_wrap),
                None,
            )

    def test_markdown_line_endings_use_only_cr_lf_crlf(self) -> None:
        self.assertEqual([], checker.split_lines(""))
        self.assertEqual([""], checker.split_lines("\n"))
        self.assertEqual([""], checker.split_lines("\r\n"))
        self.assertEqual([""], checker.split_lines("\r"))
        self.assertEqual(["a", "b", "c"], checker.split_lines("a\r\nb\rc\n"))
        self.assertEqual(["a", ""], checker.split_lines("a\n\n"))
        self.assertEqual(["a\u2028b\u2029c\x85d\x0be\x0cf"], checker.split_lines("a\u2028b\u2029c\x85d\x0be\x0cf\n"))
        self.root = self.make_repo()
        heading = checker.HARD_RULES_HEADING
        # Positive controls: LF, CRLF, CR, and mixed CR/LF/CRLF are valid Markdown line endings.
        for newline in ("\n", "\r\n", "\r"):
            self.assert_docs(
                AGENTS_FIXTURE.replace("\n", newline),
                RULES_FIXTURE.replace("\n", newline),
                None,
            )
        mixed_agents = AGENTS_FIXTURE.replace("\n", "\r\n", 4).replace("\n", "\r", 4)
        mixed_rules = RULES_FIXTURE.replace("\n", "\r", 2).replace("\n", "\r\n", 2)
        self.assert_docs(mixed_agents, mixed_rules, None)
        # Negative controls: Unicode line separators (U+2028, U+2029, NEL, VT, FF) are not Markdown newlines.
        for sep in ("\u2028", "\u2029", "\x85", "\x0b", "\x0c"):
            self.assert_docs(AGENTS_FIXTURE + f"\nText{sep}{heading}\n", RULES_FIXTURE, None)
            self.assert_docs(AGENTS_FIXTURE + f"\nInfinite RFQ Hard Rules{sep}---\n", RULES_FIXTURE, None)
            self.assert_docs(AGENTS_FIXTURE + f"\n<custom-tag>\n{sep}\n{heading}\n", RULES_FIXTURE, None)
            self.assert_docs(
                AGENTS_FIXTURE.replace(f"\n{heading}", f"{sep}{heading}"),
                RULES_FIXTURE,
                SECTION_ERROR,
            )
            self.assert_docs(
                AGENTS_FIXTURE.replace(heading, f"## Infinite RFQ{sep}Hard Rules"),
                RULES_FIXTURE,
                SECTION_ERROR,
            )
            self.assert_docs(
                AGENTS_FIXTURE.replace(heading, f"{heading}{sep}##"),
                RULES_FIXTURE,
                SECTION_ERROR,
            )
            self.assert_docs(
                AGENTS_FIXTURE.replace(
                    "- Hard rule one.\n- Hard rule two,\n  wrapped.\n",
                    f"- Hard rule one.{sep}- Hard rule two, wrapped.\n",
                ),
                RULES_FIXTURE,
                SECTION_ERROR,
            )
            self.assert_docs(
                AGENTS_FIXTURE.replace(heading, f"```\nexample\n```{sep}still-open\n{heading}"),
                RULES_FIXTURE,
                SECTION_ERROR,
            )
            self.assert_docs(
                AGENTS_FIXTURE.replace("- Hard rule five.\n", f"- Hard rule five.\n{sep}\n"),
                RULES_FIXTURE,
                "must directly continue a bullet",
            )

    def test_reads_are_bounded_regular_utf8_files(self) -> None:
        self.root = self.make_repo()
        oversized = AGENTS_FIXTURE + "x" * checker.AGENT_INSTRUCTIONS_MAX_BYTES
        self.assert_docs(oversized, RULES_FIXTURE, "AGENTS.md exceeds 32768 bytes")
        oversized = RULES_FIXTURE + "x" * checker.STICKY_RULES_MAX_BYTES
        self.assert_docs(AGENTS_FIXTURE, oversized, ".omp/RULES.md exceeds 4096 bytes")
        # Size is checked before decoding.
        write_docs(self.root)
        (self.root / "AGENTS.md").write_bytes(b"\xff" * (checker.AGENT_INSTRUCTIONS_MAX_BYTES + 1))
        self.assertEqual(["AGENTS.md exceeds 32768 bytes"], checker.check_repo(self.root))
        for name in ("AGENTS.md", ".omp/RULES.md"):
            write_docs(self.root)
            (self.root / name).write_bytes(RULES_FIXTURE.encode() + b"\xff\n")
            errors = checker.check_repo(self.root)
            self.assertIn(f"{name} is not valid UTF-8 (byte {len(RULES_FIXTURE)})", errors)
        write_docs(self.root)
        (self.root / ".omp/RULES.md").unlink()
        self.assertEqual([".omp/RULES.md must exist as a regular file"], checker.check_repo(self.root))
        (self.root / ".omp/RULES.md").symlink_to(self.root / "AGENTS.md")
        self.assertEqual([".omp/RULES.md must exist as a regular file"], checker.check_repo(self.root))

    def test_read_errors_are_labelled_and_other_inputs_continue(self) -> None:
        self.root = self.make_repo()
        track(self.root, ".env")

        def denied() -> None:
            raise PermissionError(errno.EACCES, "Permission denied")

        def unreadable() -> mock.MagicMock:
            source = mock.MagicMock()
            source.__enter__.return_value.read.side_effect = OSError(errno.EIO, "Input/output error")
            return source

        # File checks, open and read each fail for one input only.
        for name in ("AGENTS.md", ".omp/RULES.md"):
            for method, failure, reason in (
                ("is_file", denied, "Permission denied"),
                ("open", denied, "Permission denied"),
                ("open", unreadable, "Input/output error"),
            ):
                def patched(path, *args, real=getattr(Path, method), failure=failure,
                            target=self.root / name, **kwargs):
                    return failure() if path == target else real(path, *args, **kwargs)

                with self.subTest(name=name, method=method, reason=reason), mock.patch.object(Path, method, patched):
                    self.assertEqual(
                        [f"{name} cannot be read ({reason})", "tracked .env file(s): '.env'"],
                        checker.check_repo(self.root),
                    )

    def test_sparse_directory_must_be_readable_before_claiming_clean(self) -> None:
        root = self.make_repo()
        track(root, "hidden/.env.local", "visible/doc")
        git("-C", str(root), "-c", "user.name=Fixture", "-c", "user.email=test@example.invalid", "commit", "-qm", "fixture")
        tree = subprocess.check_output(["git", "rev-parse", "HEAD:hidden"], cwd=root, env=checker.git_env(), text=True).strip()
        git("-C", str(root), "sparse-checkout", "set", "--cone", "--sparse-index", "visible")
        self.assertEqual(checker.tracked_env_files(root), ["hidden/.env.local"])
        (root / ".git/objects" / tree[:2] / tree[2:]).unlink()
        self.assertIn("cannot verify tracked .env files via git", checker.check_repo(root)[0])
        (root / ".git/info/sparse-checkout").unlink()
        self.assertIn("cannot verify tracked .env files via git", checker.check_repo(root)[0])
        stderr = io.StringIO()
        with mock.patch.dict(os.environ, {checker.ALLOW_SKIP_ENV: "1"}), contextlib.redirect_stderr(stderr):
            self.assertEqual(checker.check_repo(root), [])
        self.assertIn("SKIPPED", stderr.getvalue())

    def test_tracked_path_git_blocks_transports_and_promisor_fetch(self) -> None:
        real_git = shutil.which("git")
        self.assertIsNotNone(real_git)
        assert real_git is not None

        def write_wrapper(name: str, body: str) -> Path:
            bin_dir = self.base / name
            bin_dir.mkdir()
            wrapper = bin_dir / "git"
            wrapper.write_text("#!/bin/sh\n" + body, encoding="utf-8")
            wrapper.chmod(wrapper.stat().st_mode | stat.S_IXUSR)
            return bin_dir

        remote = self.make_repo(name="remote")
        track(remote, "tracked.txt")
        git("-C", str(remote), "-c", "user.name=Fixture", "-c", "user.email=test@example.invalid", "commit", "-qm", "init")
        remote_uri = remote.as_uri()

        # Positive control: local file:// ls-remote succeeds under hostile ambient env.
        ambient = {
            **checker.git_env(),
            "GIT_ALLOW_PROTOCOL": "file",
            "GIT_NO_LAZY_FETCH": "0",
            "GIT_NO_REPLACE_OBJECTS": "0",
            "LC_ALL": "C",
        }
        probe_ok = subprocess.run([real_git, "ls-remote", remote_uri], env=ambient, capture_output=True, text=True)
        self.assertEqual(0, probe_ok.returncode, probe_ok.stderr)
        self.assertIn("HEAD", probe_ok.stdout)

        # Wrapper probes file:// ls-remote under the checker's exact Git subprocess policy.
        clean = self.make_repo(name="clean")
        track(clean, "tracked.txt")
        probe_log = self.base / "probe.log"
        probe_err = self.base / "probe.err"
        probe_bin = write_wrapper(
            "probe-bin",
            '"$PROBE_GIT" ls-remote "$PROBE_REMOTE" >/dev/null 2>>"$PROBE_ERR"\n'
            "rc=$?\n"
            'printf \'%s|%s|%s|%s\\n\' "$rc" "${GIT_ALLOW_PROTOCOL-UNSET}" '
            '"${GIT_NO_LAZY_FETCH-UNSET}" "${GIT_NO_REPLACE_OBJECTS-UNSET}" >>"$PROBE_LOG"\n'
            'exec "$PROBE_GIT" "$@"\n',
        )
        probe_env = {
            "PATH": f"{probe_bin}{os.pathsep}{os.environ['PATH']}",
            "GIT_ALLOW_PROTOCOL": "file",
            "GIT_NO_LAZY_FETCH": "0",
            "GIT_NO_REPLACE_OBJECTS": "0",
            "LC_ALL": "C",
            "PROBE_GIT": real_git,
            "PROBE_REMOTE": remote_uri,
            "PROBE_LOG": str(probe_log),
            "PROBE_ERR": str(probe_err),
        }
        with mock.patch.dict(os.environ, probe_env):
            self.assertEqual([], checker.check_repo(clean))
        records = probe_log.read_text(encoding="utf-8").splitlines()
        self.assertTrue(records)
        for record in records:
            rc, allow, no_lazy, no_replace = record.split("|")
            self.assertNotEqual("0", rc, record)
            self.assertEqual(("", "1", "1"), (allow, no_lazy, no_replace), record)
        self.assertIn("transport 'file' not allowed", probe_err.read_text(encoding="utf-8"))

        # Missing promisor tree still fails closed offline when Git ignores GIT_NO_LAZY_FETCH (< 2.45).
        partial = self.make_repo(name="partial")
        track(partial, "hidden/.env.local", "visible/doc")
        git("-C", str(partial), "-c", "user.name=Fixture", "-c", "user.email=test@example.invalid", "commit", "-qm", "init")
        origin = self.base / "origin.git"
        subprocess.run([real_git, "clone", "-q", "--bare", str(partial), str(origin)], env=ambient, capture_output=True, check=True)
        git("-C", str(origin), "config", "uploadpack.allowFilter", "true")
        tree = subprocess.check_output(
            [real_git, "-C", str(partial), "rev-parse", "HEAD:hidden"], env=ambient, text=True
        ).strip()
        git("-C", str(partial), "sparse-checkout", "set", "--cone", "--sparse-index", "visible")
        git("-C", str(partial), "remote", "add", "origin", origin.as_uri())
        git("-C", str(partial), "config", "core.repositoryFormatVersion", "1")
        git("-C", str(partial), "config", "extensions.partialClone", "origin")
        git("-C", str(partial), "config", "remote.origin.promisor", "true")
        (partial / ".git/objects" / tree[:2] / tree[2:]).unlink()

        legacy_bin = write_wrapper("legacy-bin", 'unset GIT_NO_LAZY_FETCH\nexec "$PROBE_GIT" "$@"\n')
        legacy_env = {
            "PATH": f"{legacy_bin}{os.pathsep}{os.environ['PATH']}",
            "GIT_ALLOW_PROTOCOL": "file",
            "LC_ALL": "C",
            "PROBE_GIT": real_git,
        }
        with mock.patch.dict(os.environ, legacy_env):
            errors = checker.check_repo(partial)
        self.assertEqual(1, len(errors), errors)
        self.assertIn("cannot verify tracked .env files via git", errors[0])
        self.assertIn("transport 'file' not allowed", errors[0])
        present = subprocess.run(
            [real_git, "-C", str(partial), "cat-file", "-e", tree],
            env={**checker.git_env(), "GIT_ALLOW_PROTOCOL": "", "GIT_NO_LAZY_FETCH": "1"},
            capture_output=True,
        )
        self.assertNotEqual(0, present.returncode)

        # Positive control: without the checker's transport guard, the missing tree lazy-fetches.
        unguarded = {k: v for k, v in ambient.items() if k != "GIT_NO_LAZY_FETCH"}
        fetched = subprocess.run(
            [real_git, "-C", str(partial), "ls-tree", "-r", "--name-only", tree],
            env=unguarded,
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, fetched.returncode, fetched.stderr)
        self.assertEqual(".env.local", fetched.stdout.strip())

    def test_git_guard_fails_closed_unless_skip_is_opted_in(self) -> None:
        plain = self.base / "plain"
        broken = self.base / "broken"
        for root in (plain, broken):
            root.mkdir()
            write_docs(root)
        (broken / ".git").write_text("gitdir: /nonexistent/worktree\n", encoding="utf-8")
        for root in (plain, broken):
            errors = checker.check_repo(root)
            self.assertEqual(1, len(errors), errors)
            self.assertIn("cannot verify tracked .env files via git", errors[0])
            stderr = io.StringIO()
            with mock.patch.dict(os.environ, {checker.ALLOW_SKIP_ENV: "1"}), contextlib.redirect_stderr(stderr):
                self.assertEqual([], checker.check_repo(root))
            self.assertTrue(stderr.getvalue().startswith("SKIPPED: tracked-.env git check"))

    def test_detects_tracked_env_basenames_despite_global_excludes(self) -> None:
        excludes = self.base / "global-excludes"
        excludes.write_text(".env\n.env.*\n", encoding="utf-8")
        global_config = self.base / "global-gitconfig"
        # Git quotes the value, so `#`, `;` or spaces in TMPDIR survive.
        git("config", "--file", str(global_config), "core.excludesFile", str(excludes))
        stored = subprocess.check_output(
            ["git", "config", "--file", str(global_config), "--get", "core.excludesFile"],
            env=checker.git_env(), text=True,
        )
        self.assertEqual(str(excludes) + "\n", stored)
        os.environ["GIT_CONFIG_GLOBAL"] = str(global_config)
        root = self.make_repo()

        # The ambient global exclude is active: a plain add refuses the template
        (root / ".env.example").write_text("KEY=example\n", encoding="utf-8")
        with self.assertRaises(subprocess.CalledProcessError):
            git("-C", str(root), "add", "--", ".env.example")

        allowed = [
            ".env.example",
            ".env.sample",
            ".env.template",
            "sub/.env.example",
            "café/.env.example",
            ".environment",
            ".envrc",
            "config/.env.d/settings",
            "x.env",
        ]
        track(root, *allowed)
        self.assertEqual([], checker.check_repo(root))

        secrets = [
            ".env",
            ".env.local",
            "sub/.env",
            "sub/deep/.env.production",
            "café/.env",
            "space dir/.env.example.bak",
            "line\nbreak/.env",
        ]
        track(root, *secrets)
        self.assertEqual(
            ["tracked .env file(s): " + ", ".join(map(repr, sorted(secrets)))],
            checker.check_repo(root),
        )

    def test_location_overrides_never_reach_an_outer_index(self) -> None:
        outer = self.make_repo(name="outer")
        track(outer, "tracked.txt")
        outer_index = outer / ".git/index"
        before = outer_index.read_bytes()
        overrides = {
            "GIT_DIR": str(outer / ".git"),
            "GIT_WORK_TREE": str(outer),
            "GIT_INDEX_FILE": str(outer_index),
            "GIT_LITERAL_PATHSPECS": "1",
        }
        with mock.patch.dict(os.environ, overrides):
            inner = self.make_repo(name="outer/inner")
            track(inner, ".env", "sub/.env.local")
            self.assertEqual(
                ["tracked .env file(s): '.env', 'sub/.env.local'"], checker.check_repo(inner)
            )
            # An unusable .git must not fall back to the enclosing repository.
            empty = outer / "empty"
            (empty / ".git").mkdir(parents=True)
            write_docs(empty)
            errors = checker.check_repo(empty)
            self.assertEqual(1, len(errors), errors)
            self.assertIn("cannot verify tracked .env files via git", errors[0])
        self.assertEqual(before, outer_index.read_bytes())


if __name__ == "__main__":
    unittest.main()
