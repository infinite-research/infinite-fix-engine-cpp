#!/usr/bin/env python3
"""Enforce AGENTS.md size cap, .omp/RULES.md parity and hard-rule coverage, and no tracked .env files.

Rule bullets are `- ` items at column 0. A bullet continues on indented lines that
directly follow it. In `.omp/RULES.md` and the AGENTS.md hard-rule section, any other
list syntax, and any text after the first bullet that is not such a continuation, is
rejected so that no rule text can be dropped or left ambiguous. Fenced code and HTML
blocks there are rejected too; elsewhere they supply no headings or bullets.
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
LIST_MARKER = re.compile(r" {0,3}(?:[-+*]|([0-9]{1,9})[.)])(?: {1,4}(?=[^ \t])| |$)")
LINE_BREAK = re.compile(r"\r\n|\r|\n")
FENCE_START = re.compile(r" {0,3}(`{3,}(?=[^`]*$)|~{3,})")
FENCE_END = re.compile(r" {0,3}(`{3,}|~{3,})[ \t]*")
SETEXT_UNDERLINE = re.compile(r" {0,3}(?:=+|-+)[ \t]*")
# Leading link definitions are removed from a paragraph before it becomes
# a setext heading. A destination or its optional title can start on the next line.
LINK_DEFINITION = re.compile(
    r" {0,3}\[(?![ \t\n]*\])(?:\\.|[^\[\]\\]){1,999}\]:[ \t]*(?:\n[ \t]*)?"
    r"(?:<(?:\\.|[^<>\\\n])*>|(?P<bare>(?!<)[^\x00-\x20\x7f]+))"
    r'''(?:(?:[ \t]+|[ \t]*\n[ \t]*)(?:"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\((?:\\.|[^()\\])*\)))?'''
    r"[ \t]*(?:\n|\Z)",
    re.DOTALL,  # A backslash can precede a line break in a label, title or angle destination.
)
THEMATIC_BREAK = re.compile(r" {0,3}(?:(?:- *){3,}|(?:\* *){3,}|(?:_ *){3,})")
# An unescaped inline link with an empty or whitespace label renders no text.
EMPTY_LINK = re.compile(
    r"(?<!\\)\[\s*\]\(\s*(?:<[^<>\n]*>|[^\s()<]*(?:\([^\s()]*\)[^\s()]*)*)"
    r"""(?:\s+(?:"[^"]*"|'[^']*'|\([^()]*\)))?\s*\)"""
)
# CommonMark §4.6: block tags interrupt a paragraph, other complete tags do not.
HTML_BLOCK_TAG = re.compile(
    r"</?(?:address|article|aside|base|basefont|blockquote|body|caption|center|col|colgroup|"
    r"dd|details|dialog|dir|div|dl|dt|fieldset|figcaption|figure|footer|form|frame|frameset|"
    r"h[1-6]|head|header|hr|html|iframe|legend|li|link|main|menu|menuitem|nav|noframes|ol|"
    r"optgroup|option|p|param|search|section|summary|table|tbody|td|tfoot|th|thead|title|tr|"
    r"track|ul)(?=[ \t>]|/>|$)",
    re.I,
)
HTML_TAG_LINE = re.compile(
    r"</[A-Za-z][A-Za-z0-9-]*[ \t]*>|"
    r"<[A-Za-z][A-Za-z0-9-]*"
    r"(?:[ \t]+[A-Za-z_:][A-Za-z0-9_.:-]*"
    r"""(?:[ \t]*=[ \t]*(?:[^ \t"'=<>`]+|"[^"]*"|'[^']*'))?)*[ \t]*/?>"""
)


def git_env() -> dict[str, str]:
    return {k: v for k, v in os.environ.items() if k not in GIT_OVERRIDE_ENV}


def split_lines(text: str) -> list[str]:
    """Split Markdown lines on CR, LF, or CRLF only (CommonMark §2.2)."""
    if not text:
        return []
    lines = LINE_BREAK.split(text)
    if not lines[-1]:
        lines.pop()
    return lines


def heading(line: str) -> tuple[int, str] | None:
    """(level, normalized text) of a CommonMark ATX heading, else None."""
    match = ATX_HEADING.match(line)
    if match is None:
        return None
    words = re.findall(r"[^ \t]+", match.group(2))
    if words and not words[-1].strip("#"):
        words.pop()  # closing sequence
    return len(match.group(1)), " ".join(words)


def html_block_end(content: str, *, paragraph: bool) -> tuple[str, ...] | None:
    """Return block closers, () for a blank-line end, or None for inline text."""
    if not re.match(r" {0,3}<", content):
        return None
    opening = content.lstrip(" ")
    if re.match(r"<(?:pre|script|style|textarea)(?=[ \t>]|$)", opening, re.I):
        return ("</pre>", "</script>", "</style>", "</textarea>")
    if opening.startswith("<!--"):
        return ("-->",)
    if opening.startswith("<?"):
        return ("?>",)
    if opening.startswith("<![CDATA["):
        return ("]]>",)
    if re.match(r"<![A-Za-z]", opening):
        return (">",)
    if HTML_BLOCK_TAG.match(opening) or (not paragraph and HTML_TAG_LINE.fullmatch(opening)):
        return ()
    return None


def after_definitions(text: str) -> int:
    """Skip only a paragraph's leading definitions, not ordinary prose."""
    start = 0
    while match := LINK_DEFINITION.match(text, start):
        # Only unescaped parentheses must balance in a bare destination.
        depth = 0
        for token in re.findall(r"\\.|[()]", match["bare"] or ""):
            depth += (token == "(") - (token == ")")
            if depth < 0:
                return start
        if depth:
            break
        start = match.end()
    return start


def scan_blocks(lines: list[str]) -> tuple[dict[int, str], dict[int, tuple[int, str, bool]], dict[int, int]]:
    """Collect non-rule blocks, headings (level, title, nested) and list items.

    List items and quotes own their fences. Only an open paragraph can
    continue without its container prefix. Underlines belong to that same
    paragraph, not to text in a list that just ended.
    """
    blocks: dict[int, str] = {}
    headings: dict[int, tuple[int, str, bool]] = {}
    html_end: tuple[str, ...] | None = None
    items: dict[int, int] = {}
    containers: list[int] = []  # relative list indentation, or zero for a quote
    fence = ""
    paragraph: list[str] = []
    for index, raw in enumerate(lines):
        # Trim block markers, but keep paragraph whitespace: a backslash
        # before a space does not escape the following newline.
        line = raw.rstrip(" \t")
        trailing = raw[len(line):]
        content = line.expandtabs(4)
        lazy = False
        for depth, indent in enumerate(containers):
            if indent and (not content or content.startswith(" " * indent)):
                content = content[indent:]
            elif not indent and (quote := re.match(r" {0,3}> ?", content)):
                content = content[quote.end():]
            else:
                # Outside a container, a complete custom tag closes it and opens a type-7 HTML block.
                if paragraph and content and not (
                    heading(content) or LIST_MARKER.match(content) or FENCE_START.match(content)
                    or THEMATIC_BREAK.fullmatch(content) or re.match(r" {0,3}>", content)
                    or html_block_end(content, paragraph=False) is not None
                ):
                    paragraph.append(content.lstrip(" ") + trailing)
                    lazy = True
                else:
                    del containers[depth:]
                    paragraph.clear()
                    fence = ""
                    html_end = None
                break
        if lazy:
            continue
        if fence:
            blocks[index] = "fenced code"
            closer = FENCE_END.fullmatch(content)
            if closer and closer[1].startswith(fence):
                fence = ""
            continue
        opened_items = 0
        item_indent = 0
        while content and html_end is None and not THEMATIC_BREAK.fullmatch(content):
            if quote := re.match(r" {0,3}> ?", content):
                blocks[index] = "blockquote"
                containers.append(0)
                content = content[quote.end():]
            elif marker := LIST_MARKER.match(content):
                empty = marker.end() == len(content)
                if paragraph and (empty or (marker[1] and int(marker[1]) != 1)):
                    break
                opened_items += 1
                if opened_items == 1 and not containers:
                    item_indent = marker.end()
                if not empty or (index + 1 < len(lines) and lines[index + 1].strip(" \t")):
                    containers.append(marker.end() + int(empty))
                content = content[marker.end():]
            else:
                break
            paragraph.clear()
        if opened_items:
            # 0 marks nested, directly-nested, or empty-marker items rather than a plain top-level bullet.
            items[index] = item_indent if opened_items == 1 and content.strip() else 0

        if html_end is None:
            html_end = html_block_end(content, paragraph=bool(paragraph))
        if html_end is not None:
            blocks[index] = "HTML block"
            paragraph.clear()
            folded = content.lower()
            if (not html_end and not content) or any(end in folded for end in html_end):
                html_end = None
            continue

        if match := FENCE_START.match(content):
            blocks[index] = "fenced code"
            fence = match[1]
        elif title := heading(content):
            # The instruction format accepts a bare ATX boundary indented
            # up to three spaces, including immediately after the rule list.
            headings[index] = (*title, heading(raw) is None)
        elif paragraph and SETEXT_UNDERLINE.fullmatch(content):
            level = 1 if "=" in content else 2
            text = "\n".join(paragraph)
            start = after_definitions(text)
            if start < len(text):
                first = index - len(paragraph) + text.count("\n", 0, start)
                headings[first] = (level, " ".join(re.findall(r"[^ \t\n]+", text[start:])), bool(containers))
            elif level == 2 and THEMATIC_BREAK.fullmatch(content):
                blocks[index] = "unsupported list syntax (thematic break)"
            else:
                # With no title to underline, the marker starts a paragraph.
                paragraph = [content.lstrip(" ") + trailing]
                continue
        elif THEMATIC_BREAK.fullmatch(content):
            blocks[index] = "unsupported list syntax (thematic break)"
        elif content and (paragraph or not content.startswith("    ")):
            paragraph.append(content.lstrip(" ") + trailing)
            continue
        elif content:
            blocks.setdefault(index, "indented code")
        paragraph.clear()
    return blocks, headings, items


def extract_markdown_bullets(
    lines: list[str], label: str = "", errors: list[str] | None = None, first_line: int = 1
) -> list[str]:
    """Whitespace-folded `- ` bullets. With `errors`, report syntax that could hide rule text."""
    bullets: list[tuple[int, list[str]]] = []
    bullet_indent = 0
    blocks, headings, items = scan_blocks(lines)
    for index, line in enumerate(lines):
        number = first_line + index
        text = line.strip(" \t")
        if index in blocks:
            bullet_indent = 0
            if errors is not None and blocks.get(index - 1) != blocks[index]:
                errors.append(f"{label}:{number}: {blocks[index]} is not allowed in rule text: {text!r}")
        elif index in headings or not text:
            if text and errors is not None and (bullets or headings[index][2]):
                errors.append(f"{label}:{number}: heading inside rule list")
            bullet_indent = 0
        elif line.startswith("- ") and (indent := items.get(index, 0)) > 0:
            bullets.append((number, [line[2:].lstrip(" \t")]))
            bullet_indent = indent
        elif index in items or (errors is not None and LIST_ITEM.match(line)):
            bullet_indent = 0
            if errors is not None:
                errors.append(f"{label}:{number}: unsupported list syntax (use `- ` at column 0): {text!r}")
        elif bullet_indent and (errors is None or line.expandtabs(4).startswith(" " * bullet_indent)):
            bullets[-1][1].append(line.lstrip(" \t"))
        elif bullets and errors is not None:
            bullet_indent = 0
            errors.append(
                f"{label}:{number}: text after rule bullets must directly continue a bullet "
                f"on an indented line: {text!r}"
            )
    result = []
    for number, parts in bullets:
        if parts[0].startswith("[") and after_definitions("\n".join(parts)):
            if errors is not None:
                errors.append(f"{label}:{number}: link reference definition instead of rule text")
            continue
        # Fold whitespace for identity only after resolving Markdown block boundaries.
        bullet = " ".join(" ".join(parts).split())
        if not EMPTY_LINK.sub("", bullet).strip():
            if errors is not None:
                errors.append(f"{label}:{number}: rule bullet has no visible text")
            continue
        result.append(bullet)
    return result


def extract_section_bullets(
    lines: list[str], heading_text: str, label: str, errors: list[str]
) -> list[str] | None:
    """Require a unique heading so a repeated section cannot hide later rules.

    Fenced examples supply no headings; a setext heading with the same text is a repeat.
    """
    wanted = heading(heading_text)
    assert wanted is not None
    _, headings, _ = scan_blocks(lines)
    starts = [i for i, (_, title, _) in headings.items() if " ".join(title.split()) == wanted[1]]
    if len(starts) != 1:
        return None
    start = starts[0]
    if headings[start][2] or heading(lines[start]) != wanted:
        return None
    end = next((i for i, (level, _, nested) in headings.items()
                if i > start and not nested and level <= wanted[0]), len(lines))
    return extract_markdown_bullets(lines[start + 1 : end], label, errors, start + 2)


def read_doc(path: Path, label: str, limit: int, errors: list[str]) -> list[str] | None:
    """Lines of a regular UTF-8 file of at most `limit` bytes, read no further than the limit."""
    try:
        if not path.is_file() or path.is_symlink():
            errors.append(f"{label} must exist as a regular file")
            return None
        with path.open("rb") as source:
            raw = source.read(limit + 1)
    except OSError as exc:
        errors.append(f"{label} cannot be read ({exc.strerror or exc})")
        return None
    if len(raw) > limit:
        errors.append(f"{label} exceeds {limit} bytes")
        return None
    try:
        return split_lines(raw.decode("utf-8"))
    except UnicodeDecodeError as exc:
        errors.append(f"{label} is not valid UTF-8 (byte {exc.start})")
        return None


def tracked_env_files(root: Path) -> list[str]:
    """Tracked `.env` / `.env.<suffix>` basenames, excluding the allowed templates."""
    command = ["git", "--git-dir", str(root / ".git"), "--work-tree", str(root), "-C", str(root)]
    # Deny all Git transports too: Git < 2.45 ignores GIT_NO_LAZY_FETCH.
    env = dict(git_env(), GIT_ALLOW_PROTOCOL="", GIT_NO_LAZY_FETCH="1", GIT_NO_REPLACE_OBJECTS="1")

    def listed(*args: str) -> list[bytes]:
        proc = subprocess.run([*command, *args, "-z"], capture_output=True, env=env)
        if proc.returncode:
            raise OSError(os.fsdecode(proc.stderr).strip() or f"git exited {proc.returncode}")
        # Git may expand a sparse index itself and report unreadable trees only on stderr.
        if proc.stderr or (proc.stdout and not proc.stdout.endswith(b"\0")):
            raise OSError(f"git {args[0]} returned diagnostics or incomplete paths")
        return proc.stdout.split(b"\0")

    def paths():
        # Default ls-files can omit an unreadable sparse tree and still exit zero.
        for entry in listed("ls-files", "--stage", "--sparse"):
            if not entry:
                continue
            metadata, prefix = entry.split(b"\t", 1)
            if metadata.startswith(b"040000 "):
                children = listed("ls-tree", "-r", "--name-only", metadata.split()[1].decode("ascii"))
                for child in children:
                    if child:
                        yield os.fsdecode(prefix + child)
            else:
                yield os.fsdecode(prefix)

    return [
        p
        for p in paths()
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
