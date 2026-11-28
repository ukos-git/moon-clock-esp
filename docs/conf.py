# Sphinx configuration for the Moon Phase Clock documentation.
#
# Build (from the repo root):
#   docs/.venv/bin/sphinx-build -b html docs docs/_build/html
#
# The project lives directly under docs/ (a standard Sphinx layout).
# Three local extensions in docs/extensions/ are loaded by bare name
# (the extensions directory is on sys.path below):
#
#   mooncode  — generates browsable C source pages under code/gen/ and
#               provides the :cfile: / :cfunc: / :clabel: roles
#               (doc → code) plus a "Referenced from" index on every
#               code page (code → doc). The code/ entry must stay the
#               LAST toctree entry in index.rst so the reverse index
#               can see every doc's resolved references first.
#   moonmedia — registers the ``media`` builder (regenerates the uisim
#               screenshots, the annotated shots, and the device
#               composites) and warns during html builds when a
#               referenced screenshot is older than the UI sources it
#               was rendered from.
#   moonlevel — the three reading levels (the clock / the science / the
#               firmware): a level strip above every hand-written page's
#               title, and the ``for-developers`` directive, a closed
#               box for level-3 code detail on a level-2 page.

import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(_HERE, "extensions"))

# The Python prototype package the reference docs autodoc (mooncore).
MOON_PKG = os.path.abspath(os.path.join(_HERE, "..", "assets", "images", "moon"))
sys.path.insert(0, MOON_PKG)

project = "The Moon Phase Clock"
author = "Matthias Kastner"
copyright = "2026, Matthias Kastner"
license = (
    "Software: GPL-2.0-or-later (repo root LICENSE); "
    "this documentation: CC BY-SA 4.0 (docs/LICENSE)"
)
version = "1.0"
release = "2026.11"

extensions = [
    "sphinx.ext.autodoc",
    "sphinx.ext.viewcode",
    "sphinx.ext.mathjax",
    "sphinx.ext.imgconverter",
    "sphinx.ext.graphviz",
    "sphinx_copybutton",
    "mooncode",
    "moonmedia",
    "moonlevel",
]

# The hardware-wiring schematics and other structural diagrams are
# authored as Graphviz ``.dot`` files and rendered to inline SVG at
# build time (Sphinx-native ``.. graphviz::`` directives). ``dot``
# (Graphviz) must be on PATH for a clean build — the ``.dot`` sources
# are checked in so the SVG is reproducible.
graphviz_output_format = "svg"
graphviz_dot = "dot"

html_theme = "furo"
# SWAP → "sphinx_rtd_theme" (sphinx-rtd-theme is in requirements.txt).
html_static_path = ["_static"]
# Furo's built-in per-page source buttons (the top-of-page "Edit"/"View"
# links): with the VCS keys below, furo derives the per-page URL from the
# source file's path relative to the docs root. Caveat: the code reference
# pages under code/gen/ are GENERATED at build time by the mooncode
# extension and have no path in the repo, so the View link on a code page
# 404s (every hand-written page links correctly).
# _templates/page.html head-injects _static/theme_sync.js (the file://
# theme carry; see the html_js_files note below). page.html is the
# right override point for furo: its page.html extends base.html
# directly (its layout.html is a decoy), and genindex/search/domainindex
# all extend page.html.
templates_path = ["_templates"]
html_title = "The Moon Phase Clock"

# Furo theming: the theme follows the reader's OS preference (furo's
# native default — furo 2025.12 has no default-theme option), with the
# product's moon grey (SETTINGS_GREY, screens.c) as the accent in
# place of the stock blue. The greys step per theme so links clear
# WCAG AA on both backgrounds: light mode on #f8f8f6 (4.7–7.2:1),
# dark mode on #131416 (5.4–8.9:1). ``color-brand-content`` is the
# body link colour, ``color-brand-primary`` the sidebar/TOC active
# links, ``color-brand-visited`` the visited links.
pygments_style = "monokai"
html_theme_options = {
    # The per-page source links (furo's VCS model — github.com is one of
    # the supported hosts): View → …/blob/main/docs/<page>.rst,
    # Edit → …/edit/main/docs/<page>.rst.
    "source_repository": "https://github.com/ukos-git/moon-clock-esp",
    "source_branch": "main",
    "source_directory": "docs/",
    "light_css_variables": {
        "color-brand-primary": "#525252",
        "color-brand-content": "#5f5f5f",
        "color-brand-visited": "#6e6e6e",
    },
    "dark_css_variables": {
        "color-brand-primary": "#8a8a8a",
        "color-brand-content": "#9b9b9b",
        "color-brand-visited": "#b3b3b3",
    },
}

# Math: MathJax (the geometry chapter uses it).
mathjax_path = "https://cdnjs.cloudflare.com/ajax/libs/mathjax/2.7.7/MathJax.js?config=TeX-MML-AM_CHTML"

# Mermaid: the architecture stack and the sleep state machine are
# rendered client-side from ``.. raw:: html`` ``<pre class="mermaid">``
# blocks. Pinned CDN build + the small init script that picks furo's
# current theme and re-renders on a theme toggle (harmless/unused
# under sphinx_rtd_theme).
html_js_files = [
    "https://cdn.jsdelivr.net/npm/mermaid@10.9.1/dist/mermaid.min.js",
    # Local entry: no ``_static/`` prefix — furo emits it as
    # ``<page-relative>_static/`` + entry, so prefixing it yields the
    # doubled ``_static/_static/`` path (404, the init script never loads).
    "mermaid_init.js",
]

# The reader's Light/Dark/Auto pick is carried across pages by
# ``_static/theme_sync.js`` as ``?m=`` — deliberately NOT an
# ``html_js_files`` entry: furo renders every one of those at the body's
# end, too late to seed its top-of-body theme reader, so the script is
# head-injected through ``docs/_templates/layout.html`` instead. (The
# carry exists because Firefox partitions localStorage per ``file://``
# document, which kills furo's own persistence at every navigation —
# the mechanism and the ``make -C docs serve`` way around it are on
# reference/build-system.)

# ``:commit:`<sha>``` — a bare commit SHA, linked to the GitHub commit
# page. The docs point a decision's provenance at the commit that
# introduced it instead of printing an ISO date; the commit page is the
# date, one click deep. (The SHAs are short, exactly as quoted in the
# prose — GitHub resolves them.)
from docutils import nodes
from docutils.parsers.rst import roles as _roles

_GITHUB_COMMIT = "https://github.com/ukos-git/moon-clock-esp/commit/"


def _commit_role(name, rawtext, text, lineno, inliner, options=None, content=None):
    return [nodes.reference(rawtext, text, refuri=_GITHUB_COMMIT + text.strip())], []


_roles.register_local_role("commit", _commit_role)

# autodoc: the moon package is small and fully documented; show everything.
autodoc_default_options = {
    "members": True,
    "undoc-members": True,
    "show-inheritance": True,
    "member-order": "bysource",
}
autodoc_typehints = "description"

# copybutton: strip common prompt prefixes from the C/Python examples.
copybutton_prompt_text = r">>> |\.\.\. |\$ |esp32s3-moon~ |host:"
copybutton_prompt_is_regexp = True

master_doc = "index"
# code/gen/ is written at build time by the mooncode extension at
# ``builder-inited`` — i.e. BEFORE the source scan — so the generated
# RST is picked up normally (it must NOT be excluded, or the gen/index
# toctree entry would dangle).
exclude_patterns = ["_build", ".venv", "Thumbs.db", ".DS_Store"]

latex_elements = {
    "papersize": "a4paper",
    "pointsize": "10pt",
}
