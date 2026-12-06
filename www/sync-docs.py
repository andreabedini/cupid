#!/usr/bin/env python3
"""Copy docs/ into the Zola content tree.

docs/ is the source of truth for the documentation.  This script mirrors it
into www/content/docs/, adding the TOML front matter Zola needs and rewriting
the relative markdown links into Zola's `@/...` internal-link form, so that
`zola build` fails loudly when a link goes stale.

Nothing here edits docs/.  Run it before `zola build` or `zola serve`, or while
`zola serve` is running; the generated tree is not checked in.
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
ASSETS = ROOT / "assets"
WWW = Path(__file__).resolve().parent
CONTENT = WWW / "content" / "docs"
STATIC = WWW / "static"
SITE = re.search(r'^base_url = "(.*?)/?"$', (WWW / "config.toml").read_text(encoding="utf-8"),
                 re.M).group(1) + "/"

# The documentation sections.  The order here is the order they appear in the
# site navigation, and it has to match extra.doc_sections in config.toml.
SECTIONS = [
    ("start", "Start here", "Get Cupid onto your machine and spend fifteen minutes with it."),
    ("how-to", "Using Cupid", "Guides to a particular task you already know you need."),
    ("inside", "Inside Cupid", "A guided tour of the interpreter's source code."),
    ("reference", "Reference", "The dry description of commands, options, the language and the libraries."),
    ("contributing", "Contributing", "For people who change Cupid: how it is checked and released."),
]

# Sections meant to be read in order: their pages are numbered in the navigation
# and link to the next and previous page, and their own README is the contents.
BOOKS = {"inside"}

# Page order within a section, where alphabetical is the wrong order.  Pages not
# listed sort alphabetically after the listed ones.
PAGE_ORDER = {
    "start": [
        "install-a-release.md",
        "getting-started.md",
        "build-on-linux-and-macos.md",
        "build-on-windows.md",
    ],
    "how-to": [
        "evaluate-at-the-prompt.md",
        "write-a-script.md",
        "call-c-functions.md",
        "configure-the-editor.md",
        "preprocess-sources.md",
        "add-a-library.md",
        "measure-time-and-memory.md",
    ],
    "contributing": [
        "check-every-configuration.md",
        "run-clang-tidy.md",
        "make-a-release.md",
    ],
    "reference": [
        "cupid.md",
        "commands.md",
        "options.md",
        "environment-variables.md",
        "build-options.md",
        "language.md",
        "extensions.md",
        "haskell-2010.md",
        "libraries.md",
        "differences-from-hugs.md",
        "compatibility.md",
        "further-reading.md",
    ],
    "inside": [
        "reading-cupid-in-a-day.md",
        "design.md",
        "how-cupid-runs-a-program.md",
        "cells-text-and-tables.md",
        "how-source-is-read.md",
        "how-types-are-inferred.md",
        "how-constraints-are-solved.md",
        "how-code-is-compiled-and-run.md",
        "the-running-interpreter.md",
        "modules-and-the-search-path.md",
        "foreign-functions.md",
        "character-encoding.md",
        "platforms-and-the-build.md",
        "how-the-c-is-written.md",
        "language-design.md",
        "history.md",
    ],
}

# Pages that used to live somewhere else, so that links to them keep working.  A
# whole section moved keeps its page names unless RENAMED says otherwise.  The
# site itself never links to these.
MOVED_SECTIONS = {"install": "start", "tutorials": "start", "explanation": "inside"}
RENAMED = {"explanation/foreign-import-wrappers": "inside/foreign-functions"}
MOVED_PAGES = [
    "install/install-a-release",
    "install/build-on-linux-and-macos",
    "install/build-on-windows",
    "tutorials/getting-started",
    "explanation/design",
    "explanation/how-cupid-runs-a-program",
    "explanation/cells-text-and-tables",
    "explanation/how-source-is-read",
    "explanation/how-types-are-inferred",
    "explanation/how-constraints-are-solved",
    "explanation/how-code-is-compiled-and-run",
    "explanation/modules-and-the-search-path",
    "explanation/character-encoding",
    "explanation/foreign-import-wrappers",
    "explanation/history",
]

# Anchors that did not move with their page: old page -> old anchor -> new place.
# An anchor not listed here is carried over to the page the old one moved to.
MOVED_ANCHORS = {
    "explanation/design": {
        "the-language": "inside/language-design",
        "the-libraries": "inside/language-design#the-libraries-follow-base-and-owe-nothing-to-the-c",
        "platforms-and-the-build": "inside/platforms-and-the-build",
        "the-c-code": "inside/how-the-c-is-written",
        "data-and-memory": "inside/cells-text-and-tables",
        "the-running-interpreter": "inside/the-running-interpreter",
        "the-ffi": "inside/foreign-functions",
        "see-also": "inside/design",
    },
    "explanation/how-cupid-runs-a-program": {
        "from-text-to-code": "inside/how-cupid-runs-a-program#characters-become-tokens",
        "running-the-code": "inside/how-cupid-runs-a-program#running-the-program-is-one-more-expression",
        "the-program-and-its-modes": "inside/the-running-interpreter#one-program-three-modes",
        "where-the-platform-comes-in": "inside/platforms-and-the-build",
        "what-this-design-gives-up": "inside/how-cupid-runs-a-program#what-this-design-costs-and-what-it-buys",
        "see-also": "inside/how-cupid-runs-a-program",
    },
    "explanation/how-code-is-compiled-and-run": {
        "from-typed-bindings-to-a-core-language": "inside/how-code-is-compiled-and-run#reducing-the-language",
        "the-pattern-matching-compiler": "inside/how-code-is-compiled-and-run#matching-from-equations-to-a-case-tree",
        "the-pre-compiler": "inside/how-code-is-compiled-and-run#lambda-lifting",
        "see-also": "inside/how-code-is-compiled-and-run",
    },
    "explanation/cells-text-and-tables": {
        "text-strings-interned-once": "inside/cells-text-and-tables#xs-a-name-is-a-number-and-a-pair-holds-it",
        "a-cell-is-an-integer-in-a-range": "inside/cells-text-and-tables#the-ranges",
        "the-heap-is-two-arrays": "inside/cells-text-and-tables#xs-a-name-is-a-number-and-a-pair-holds-it",
        "garbage-collection": "inside/cells-text-and-tables#what-survives-a-collection",
        "tables-high-water-marks-and-checkpoints": "inside/cells-text-and-tables#tables-and-checkpoints",
        "the-stack": "inside/cells-text-and-tables#what-survives-a-collection",
        "see-also": "inside/cells-text-and-tables",
    },
    "install/build-on-linux-and-macos": {
        # a troubleshooting entry for a line-editing option since removed
        "readline-was-requested-but-neither-readline-nor-libedit-was-found":
            "start/build-on-linux-and-macos#troubleshooting",
    },
    "explanation/foreign-import-wrappers": {
        "the-problem": "inside/foreign-functions#the-problem",
    },
}

LINK = re.compile(r"\[([^\]]*)\]\(([^)\s]+)\)")
H1 = re.compile(r"^#\s+(.*?)\s*$", re.MULTILINE)
HEADING = re.compile(r"^#{1,6}\s+(.+?)\s*#*$")
INLINE_MARKS = re.compile(r"[`*_~]")
INLINE_LINK = re.compile(r"\[([^\]]*)\]\([^)]*\)")


def toml_escape(s: str) -> str:
    return s.replace("\\", "\\\\").replace('"', '\\"')


def split_title(text: str):
    """Take the first level-1 heading as the title and drop it from the body.

    The template renders the title itself, so leaving the heading in the body
    would print it twice.
    """
    m = H1.search(text)
    if not m or text[: m.start()].strip():
        return None, text
    return m.group(1), text[m.end() :].lstrip("\n")


# --- anchors ---------------------------------------------------------------
#
# GitHub and Zola slugify headings differently.  `### `-P`*str*` becomes
# `#-pstr` on GitHub and `#pstr` in Zola, because Zola drops the leading
# non-alphanumerics.  The docs are written to be readable on GitHub, so rather
# than change them, translate the anchors on the way in.  Both slugs are
# computed from the same heading text, so a link that works on GitHub works
# here; anything this fails to recognise is left alone and Zola's own link
# check will complain about it.

def heading_texts(md: str):
    """Every heading in the document, in order, ignoring fenced code."""
    out, fence = [], None
    for line in md.splitlines():
        stripped = line.strip()
        if fence is not None:
            if stripped.startswith(fence):
                fence = None
            continue
        if stripped.startswith("```") or stripped.startswith("~~~"):
            fence = stripped[:3]
            continue
        m = HEADING.match(line)
        if m:
            out.append(m.group(1))
    return out


def plain(text: str) -> str:
    return INLINE_MARKS.sub("", INLINE_LINK.sub(r"\1", text)).strip()


def github_slug(text: str) -> str:
    t = plain(text).lower()
    return re.sub(r"[^\w\- ]", "", t).replace(" ", "-")


def zola_slug(text: str) -> str:
    t = plain(text).lower()
    return re.sub(r"[^a-z0-9]+", "-", t).strip("-")


def anchor_map(md: str) -> dict:
    """GitHub anchor -> Zola anchor for one document."""
    seen_gh, seen_zola, out = {}, {}, {}
    for text in heading_texts(md):
        gh, zo = github_slug(text), zola_slug(text)
        n = seen_gh.get(gh, 0)
        seen_gh[gh] = n + 1
        gh_id = gh if n == 0 else "%s-%d" % (gh, n)
        n = seen_zola.get(zo, 0)
        seen_zola[zo] = n + 1
        zo_id = zo if n == 0 else "%s-%d" % (zo, n)
        out.setdefault(gh_id, zo_id)
    return out


_anchor_cache = {}


def anchors_for(rel: str) -> dict:
    if rel not in _anchor_cache:
        path = DOCS / rel
        _anchor_cache[rel] = anchor_map(path.read_text(encoding="utf-8")) if path.exists() else {}
    return _anchor_cache[rel]


# --- links -----------------------------------------------------------------

def rewrite_link(target: str, source_rel: Path) -> str:
    """Turn a docs-relative link into a Zola internal link.

    `source_rel` is the source file's path relative to docs/.  A link to a
    directory means that section's index.  A link to the published site, to a
    file that isn't in docs/ such as install.sh, becomes relative to the page, so
    that it stays on whichever copy of the site is being read.
    """
    if target.startswith(SITE):
        depth = len(source_rel.parent.parts) + (1 if source_rel.name == "README.md" else 2)
        return "../" * depth + target[len(SITE):]
    if "://" in target or target.startswith(("#", "mailto:", "/")):
        return target

    path, _, anchor = target.partition("#")
    if not path:
        return target

    if path.endswith("/"):
        path += "README.md"
    if not path.endswith(".md"):
        return target

    parts = []
    for part in (source_rel.parent / path).as_posix().split("/"):
        if part in (".", ""):
            continue
        if part == ".." and parts and parts[-1] != "..":
            parts.pop()
        else:
            parts.append(part)
    resolved = "/".join(parts)

    if anchor:
        anchor = anchors_for(resolved).get(anchor, anchor)

    # docs/README.md and docs/*/README.md become Zola section indexes.
    if resolved.endswith("README.md"):
        resolved = resolved[: -len("README.md")] + "_index.md"

    return "@/docs/" + resolved + (("#" + anchor) if anchor else "")


def rewrite_links(text: str, source_rel: Path) -> str:
    return LINK.sub(
        lambda m: "[%s](%s)" % (m.group(1), rewrite_link(m.group(2), source_rel)),
        text,
    )


# --- redirects -------------------------------------------------------------
#
# A static page at each old address.  Zola's own aliases can't carry an anchor
# along, and an anchor that moved to another page needs a table anyway.

REDIRECT = """<!doctype html>
<html lang="en">
<meta charset="utf-8">
<title>Moved</title>
<link rel="canonical" href="{target}">
<script>
var moved = {anchors};
var anchor = location.hash.slice(1);
location.replace(moved[anchor] ? moved[anchor] : "{target}" + location.hash);
</script>
<noscript><meta http-equiv="refresh" content="0; url={target}"></noscript>
<p>This page has moved to <a href="{target}">{target}</a>.</p>
</html>
"""


def page_url(place: str, depth: int) -> str:
    """A link from `depth` directories below docs/ to docs/`place`."""
    path, _, anchor = place.partition("#")
    return "../" * depth + path + "/" + ("#" + anchor if anchor else "")


def check_page(place: str) -> None:
    """A redirect's target must exist, or the build fails here and not for a reader."""
    path = place.partition("#")[0]
    if not ((DOCS / (path + ".md")).exists() or (DOCS / path).is_dir()):
        raise SystemExit("redirect to a page that does not exist: " + place)


def write_redirects() -> int:
    root = STATIC / "docs"
    count = 0

    def write(old: str, new: str, anchors: dict) -> None:
        nonlocal count
        for place in [new] + list(anchors.values()):
            check_page(place)
        depth = old.count("/") + 1
        table = {a: page_url(p, depth) for a, p in anchors.items()}
        write_if_changed(
            root / old / "index.html",
            REDIRECT.format(target=page_url(new, depth),
                            anchors=json.dumps(table, sort_keys=True)).encode("utf-8"))
        count += 1

    for old, new in MOVED_SECTIONS.items():
        write(old, new, {})
    for old in MOVED_PAGES:
        section, _, name = old.partition("/")
        write(old, RENAMED.get(old, MOVED_SECTIONS[section] + "/" + name),
              MOVED_ANCHORS.get(old, {}))
    remove_stale(root)
    return count


# --- writing ---------------------------------------------------------------
#
# `zola serve` rebuilds the site for each file it sees change, so rewriting the
# whole tree takes it down for as long as it needs to catch up.  Touch only what
# differs, and a one-line edit costs one rebuild.

_written = set()


def write_if_changed(dest: Path, data: bytes) -> None:
    _written.add(dest)
    if dest.is_file() and dest.read_bytes() == data:
        return
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)


def remove_stale(root: Path) -> None:
    """Delete what an earlier run left under `root` and this one did not write."""
    # Reversed, so that a directory comes after the files inside it.
    for path in sorted(root.rglob("*"), reverse=True):
        if path.is_dir():
            if not any(path.iterdir()):
                path.rmdir()
        elif path not in _written:
            path.unlink()


def weight_of(section: str, name: str, names: list) -> int:
    order = PAGE_ORDER.get(section)
    if order and name in order:
        return order.index(name)
    return 100 + names.index(name)


def raw_wrap(body: str) -> str:
    """Hide the body from Zola's shortcode pass.

    The docs are plain markdown, not templates, and sample output in them
    contains things like `{{Gc:986865}}` that Tera would otherwise try to
    render.  `{% raw %}` suppresses only shortcodes; markdown still renders.
    """
    if not body.strip():
        return body
    return "{% raw %}\n" + body + "\n{% endraw %}\n"


def write_page(dest: Path, front: dict, body: str) -> None:
    lines = ["+++"]
    for key, value in front.items():
        if isinstance(value, bool):
            lines.append("%s = %s" % (key, "true" if value else "false"))
        elif isinstance(value, int):
            lines.append("%s = %d" % (key, value))
        elif isinstance(value, dict):
            lines.append("[%s]" % key)
            for k, v in value.items():
                lines.append('%s = "%s"' % (k, toml_escape(str(v))))
        else:
            lines.append('%s = "%s"' % (key, toml_escape(str(value))))
    lines.append("+++")
    lines.append("")
    write_if_changed(dest, ("\n".join(lines) + raw_wrap(body)).encode("utf-8"))


def main() -> int:
    if not DOCS.is_dir():
        print("no docs/ next to www/ -- run this from a Cupid checkout", file=sys.stderr)
        return 1

    # The docs index becomes the /docs/ landing page.
    title, body = split_title((DOCS / "README.md").read_text(encoding="utf-8"))
    write_page(
        CONTENT / "_index.md",
        {
            "title": title or "Documentation",
            "sort_by": "weight",
            "template": "docs-home.html",
            "page_template": "docs-page.html",
        },
        rewrite_links(body, Path("README.md")),
    )

    count = 1
    for weight, (name, label, blurb) in enumerate(SECTIONS, start=1):
        src_dir = DOCS / name
        if not src_dir.is_dir():
            print("skipping missing section docs/%s" % name, file=sys.stderr)
            continue

        pages = sorted(p for p in src_dir.glob("*.md") if p.name != "README.md")
        names = [p.name for p in pages]

        # A section README, where there is one, is the section's own page.
        readme = src_dir / "README.md"
        if readme.exists():
            sec_title, sec_body = split_title(readme.read_text(encoding="utf-8"))
            sec_body = rewrite_links(sec_body, Path(name) / "README.md")
        else:
            sec_title, sec_body = label, ""

        extra = {"blurb": blurb, "nav": label}
        if name in BOOKS:
            extra["book"] = "true"
        write_page(
            CONTENT / name / "_index.md",
            {
                "title": sec_title or label,
                "weight": weight,
                "sort_by": "weight",
                "template": "docs-section.html",
                "page_template": "docs-page.html",
                "extra": extra,
            },
            sec_body,
        )

        for page in pages:
            page_title, page_body = split_title(page.read_text(encoding="utf-8"))
            write_page(
                CONTENT / name / page.name,
                {
                    "title": page_title or page.stem,
                    "weight": weight_of(name, page.name, names),
                },
                rewrite_links(page_body, Path(name) / page.name),
            )
            count += 1
    remove_stale(CONTENT)

    # The images live in assets/ so the README can use them too.
    for svg in sorted(ASSETS.glob("*.svg")):
        write_if_changed(STATIC / svg.name, svg.read_bytes())

    print("synced %d pages from docs/ into content/docs/, and wrote %d redirects"
          % (count, write_redirects()))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
