"""Reading levels for the docs site.

The site is written in three levels, one per kind of reader:

1. *The clock*: anyone with a school education.
2. *The science*: readers with a science or engineering degree.
3. *In depth*: two tracks for advanced readers. The *firmware* track
   is for developers who want to read or change the code; the
   *hardware* track (``hardware/``) is for electronics hobbyists and
   makers: chips, buses, power, the case and the proposed own board.

This extension makes the level visible and keeps the levels apart:

- Every hand-written page (except the landing page and the generated
  code pages) gets a small strip above its title. It names the page's
  level, says what the reader should already know (the ``They already
  know:`` line of the page's ``.. brief:`` comment), and links the
  entry page of each level. The level comes from where the page lives,
  so a moved page is relabelled automatically.
- ``.. for-developers:: <summary>`` wraps level-3 material (C excerpts,
  line references, buffer names) that sits on a level-2 page. In HTML
  it renders as a closed ``<details>`` box, so a science reader can
  read straight past it and a developer can open it in place.
"""
from __future__ import annotations

import html
import re
from pathlib import Path

from docutils import nodes
from docutils.parsers.rst import Directive, directives

LEVELS = {
    1: ("The clock", "how-it-works", "for everyone"),
    2: ("The science", "science/index", "for science readers"),
    3: ("In depth", "implementation/index", "for developers and makers"),
}

# Level 3 has two tracks. The track picks the level-3 pill's target and
# the reader named in the strip. First matching prefix wins.
TRACKS = {
    "firmware": ("implementation/index", "for developers"),
    "hardware": ("hardware/index", "for electronics hobbyists and makers"),
}
_TRACK_OF = [
    ("hardware/", "hardware"),
    ("", "firmware"),
]

# First matching prefix wins. ``None`` means no strip.
_LEVEL_OF = [
    ("index", None),
    ("code/", None),
    ("genindex", None),
    ("search", None),
    ("project/", None),
    ("science/", 2),
    ("devices/index", 1),
    ("devices/", 3),
    ("hardware/", 3),
    ("implementation/", 3),
    ("ui/", 3),
    ("verification/", 3),
    ("reference/", 3),
    ("keyboard", 3),
    ("", 1),
]

_BRIEF = re.compile(r"^\.\. brief:\s*\n((?:[ \t]+.*\n?)+)", re.M)
_KNOW = re.compile(r"They already know:\s*(.+)")


def level_of(docname: str) -> int | None:
    for prefix, level in _LEVEL_OF:
        if prefix == "index" and docname != "index":
            continue
        if docname.startswith(prefix):
            return level
    return None


def track_of(docname: str) -> str:
    for prefix, track in _TRACK_OF:
        if docname.startswith(prefix):
            return track
    return "firmware"


def _prerequisites(app, docname: str) -> str | None:
    try:
        text = Path(app.env.doc2path(docname)).read_text(encoding="utf-8")
    except OSError:
        return None
    m = _BRIEF.search(text)
    if not m:
        return None
    k = _KNOW.search(m.group(1))
    if not k:
        return None
    know = k.group(1).strip().rstrip(".")
    return know[:1].upper() + know[1:] + "."


def _strip_html(app, pagename: str, level: int, pathto) -> str:
    track = track_of(pagename) if level == 3 else None
    pills = []
    for n, (name, target, who) in LEVELS.items():
        if n == 3 and track:
            target = TRACKS[track][0]
        cls = "moonlevel-pill" + (" moonlevel-here" if n == level else "")
        href = pathto(target)
        label = f"{n} · {name}"
        current = ' aria-current="true"' if n == level else ""
        pills.append(
            f'<a class="{cls}" href="{href}" title="Level {n}: {name}, {who}"'
            f"{current}>{html.escape(label)}</a>"
        )
    name, _, who = LEVELS[level]
    if track:
        name = f"{name}, {track} track"
        who = TRACKS[track][1]
    know = _prerequisites(app, pagename)
    need = (
        f'<span class="moonlevel-need"><strong>You need:</strong> '
        f"{html.escape(know)}</span>"
        if know
        else ""
    )
    return (
        f'<nav class="moonlevel moonlevel-{level}" aria-label="Reading level">'
        f'<span class="moonlevel-what">Level {level} of 3: '
        f"{html.escape(name.lower())}, {html.escape(who)}.</span>"
        f'<span class="moonlevel-pills">{"".join(pills)}</span>'
        f"{need}</nav>"
    )


def _page_context(app, pagename, templatename, context, doctree):
    if doctree is None or "body" not in context:
        return
    level = level_of(pagename)
    if level is None:
        return
    context["body"] = (
        _strip_html(app, pagename, level, context["pathto"]) + context["body"]
    )


class for_developers(nodes.General, nodes.Element):
    pass


class for_developers_summary(nodes.TextElement):
    pass


class ForDevelopers(Directive):
    """Collapsible level-3 material on a lower-level page.

    The argument is the box's one-line summary (inline RST allowed).
    """

    required_arguments = 0
    optional_arguments = 1
    final_argument_whitespace = True
    has_content = True
    option_spec = {"class": directives.class_option}

    def run(self):
        text = self.arguments[0] if self.arguments else "How the code does it"
        inline, messages = self.state.inline_text(text, self.lineno)
        summary = for_developers_summary(text, "", *inline)
        node = for_developers()
        node["classes"] += self.options.get("class", [])
        node += summary
        self.state.nested_parse(self.content, self.content_offset, node)
        return [node] + messages


def _visit_html(self, node):
    self.body.append('<details class="for-developers">')


def _depart_html(self, node):
    self.body.append("</div></details>")


def _visit_summary_html(self, node):
    self.body.append(
        '<summary><span class="for-developers-tag">'
        "Level 3 · for developers</span> "
    )


def _depart_summary_html(self, node):
    self.body.append('</summary><div class="for-developers-body">')


def _visit_plain(self, node):
    pass


def _depart_plain(self, node):
    pass


def setup(app):
    app.add_node(
        for_developers,
        html=(_visit_html, _depart_html),
        latex=(_visit_plain, _depart_plain),
        text=(_visit_plain, _depart_plain),
        man=(_visit_plain, _depart_plain),
        texinfo=(_visit_plain, _depart_plain),
    )
    app.add_node(
        for_developers_summary,
        html=(_visit_summary_html, _depart_summary_html),
        latex=(_visit_plain, _depart_plain),
        text=(_visit_plain, _depart_plain),
        man=(_visit_plain, _depart_plain),
        texinfo=(_visit_plain, _depart_plain),
    )
    app.add_directive("for-developers", ForDevelopers)
    app.connect("html-page-context", _page_context)
    app.add_css_file("moonlevel.css")
    return {
        "version": "1.0",
        "parallel_read_safe": True,
        "parallel_write_safe": True,
    }
