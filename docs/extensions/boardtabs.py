"""Per-board tabs: one panel per board (S3, P4, knob) for the same content.

Usage in RST::

   .. board-tabs::

      .. board-tab:: S3

         .. figure:: ../img/screens/annot/alarm_s3.png
            ...

      .. board-tab:: P4

         ...

The HTML is the CSS-only radio pattern: each tab is a hidden radio input,
its label (the tab) and its panel, as siblings inside the tab set, so
the tabs work without JavaScript and the radios give keyboard access
(arrow keys move between the boards). ``boardtabs.js`` adds one thing:
choosing a board checks the same board in every tab set on the page and
remembers it in localStorage, so the next page opens on that board too.

Other builders get the panels one after another (the raw inputs and
labels are HTML-only), which is the old stacked layout.
"""

from __future__ import annotations

import re

from docutils import nodes
from docutils.parsers.rst import directives
from sphinx.util.docutils import SphinxDirective

# The order also fixes which tab is open on first load: the first one.
_BOARDS = {"s3": "S3", "p4": "P4", "knob": "Knob"}


class BoardTab(SphinxDirective):
    """One board's panel; only valid directly inside ``board-tabs``."""

    required_arguments = 1
    has_content = True

    def run(self) -> list[nodes.Node]:
        key = self.arguments[0].strip().lower()
        if key not in _BOARDS:
            raise self.error(
                f"board-tab: unknown board {self.arguments[0]!r} "
                f"(expected one of {', '.join(_BOARDS.values())})")
        panel = nodes.container(classes=["board-tab-panel"])
        panel["board"] = key
        self.state.nested_parse(self.content, self.content_offset, panel)
        return [panel]


class BoardTabs(SphinxDirective):
    """A tab set whose children are ``board-tab`` panels."""

    has_content = True
    option_spec = {"class": directives.class_option}

    def run(self) -> list[nodes.Node]:
        tabs = nodes.container(classes=["board-tabs"]
                               + self.options.get("class", []))
        holder = nodes.container()
        self.state.nested_parse(self.content, self.content_offset, holder)
        panels = [n for n in holder.children
                  if isinstance(n, nodes.container)
                  and "board-tab-panel" in n["classes"]]
        if not panels or len(panels) != len(holder.children):
            raise self.error("board-tabs: the content must be board-tab "
                             "directives only")
        doc = re.sub(r"[^a-z0-9]+", "-", self.env.docname.lower())
        group = f"bt-{doc}-{self.env.new_serialno('board-tabs')}"
        for i, panel in enumerate(panels):
            key = panel["board"]
            tab_id = f"{group}-{key}"
            checked = " checked" if i == 0 else ""
            tabs += nodes.raw(
                "",
                f'<input type="radio" name="{group}" id="{tab_id}" '
                f'data-board="{key}"{checked}>'
                f'<label for="{tab_id}">{_BOARDS[key]}</label>',
                format="html")
            tabs += panel
        return [tabs]


def setup(app):
    app.add_directive("board-tabs", BoardTabs)
    app.add_directive("board-tab", BoardTab)
    app.add_css_file("boardtabs.css")
    app.add_js_file("boardtabs.js")
    return {"parallel_read_safe": True, "parallel_write_safe": True}
