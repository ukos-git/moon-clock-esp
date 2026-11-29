# Sphinx configuration for the Moon Phase Clock documentation.
#
# Build (from the repo root):
#   docs/.venv/bin/sphinx-build -b html docs docs/_build/html
#
# The project lives directly under docs/ (a standard Sphinx layout).
# Two local extensions in docs/extensions/ are loaded by bare name
# (the extensions directory is on sys.path below):
#
#   moonmedia — registers the ``media`` builder (regenerates the uisim
#               screenshots, the annotated shots, and the device
#               composites) and warns during html builds when a
#               referenced screenshot is older than the UI sources it
#               was rendered from.
#   moonlevel — the three reading levels (the clock / the science / the
#               firmware): a level strip above every hand-written page's
#               title, and the ``for-developers`` directive, a closed
#               box for level-3 code detail on a level-2 page.
#
# The C API reference is Breathe (the third-party ``breathe`` extension):
# it renders the Doxygen XML (doxygen Doxyfile → docs/_build/doxygen,
# run by the docs Makefile's ``doxygen`` target) into the api-core.rst /
# api-device.rst pages. Prose references C symbols through the C-domain
# roles (``:c:func:`` / ``:c:type:`` / ``:c:expr:``, which Breathe's
# emitted declarations resolve) and links whole files through the local
# ``:csrc:`` GitHub role. Code is referenced by symbol, never by line
# number (the house rule — see project/style-guide).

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
    "breathe",
    "moonmedia",
    "moonlevel",
]

# Breathe (the Doxygen XML → Sphinx C API reference): the XML is produced
# by `doxygen Doxyfile` (the docs Makefile's doxygen target, which html and
# media depend on) into docs/_build/doxygen. The project name must match
# Doxyfile's PROJECT_NAME. The domain map defaults only know py / cs
# extensions; the C sources must be declared in the C domain explicitly, or
# the members get no cross-reference target and :doxyref: breaks.
breathe_projects = {"MoonPhaseClock": os.path.join(_HERE, "_build", "doxygen")}
breathe_default_project = "MoonPhaseClock"
breathe_domain_by_extension = {"c": "c", "h": "c"}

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
# source file's path relative to the docs root (every page is a hand-written
# RST in the repo, so every View link resolves). _templates/page.html
# head-injects _static/theme_sync.js (the file:// theme carry; see the
# html_js_files note below). page.html is the right override point for
# furo: its page.html extends base.html directly (its layout.html is a
# decoy), and genindex/search/domainindex all extend page.html.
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
_GITHUB_BLOB = "https://github.com/ukos-git/moon-clock-esp/blob/main/"


def _commit_role(name, rawtext, text, lineno, inliner, options=None, content=None):
    return [nodes.reference(rawtext, text, refuri=_GITHUB_COMMIT + text.strip())], []


def _csrc_role(name, rawtext, text, lineno, inliner, options=None, content=None):
    # A source file path (repo-relative) -> its GitHub blob page. Prose
    # references code by symbol (:c:func: / :c:type: for the in-scope API,
    # a backticked name otherwise); csrc links the FILE itself, so the
    # reader can open it in the repository.
    return [nodes.reference(rawtext, text, refuri=_GITHUB_BLOB + text.strip())], []


_roles.register_local_role("commit", _commit_role)
_roles.register_local_role("csrc", _csrc_role)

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
# ``_build`` excludes the Doxygen XML (docs/_build/doxygen) and every built
# site; it is never RST.
exclude_patterns = ["_build", ".venv", "Thumbs.db", ".DS_Store"]

latex_elements = {
    "papersize": "a4paper",
    "pointsize": "10pt",
}
