"""Search metadata and static crawl files for the docs site.

Search engines index a site from its ``<head>``: a page without a
``<meta name="description">`` gets a snippet the search engine picks
itself, and a site without a sitemap has to be found by following
links. This extension adds, per HTML page (the HTML builder only):

- ``<meta name="description">`` from the page's first body paragraph —
  the page's own prose, as the site writes it (the ``.. brief:`` comment
  is the structural page brief the reading-level strip renders, not
  search copy, so it is not used here).
- Open Graph tags (``og:title`` / ``og:description`` / ``og:url`` /
  ``og:site_name`` / ``og:image``), the image being the committed hero
  photo, so a shared link renders with the clock's home screen.
- a self-referencing ``<link rel="canonical">``.
- on the homepage only, a JSON-LD block (``WebSite`` plus an
  ``FAQPage`` whose three questions the site already answers: does the
  clock need the internet, which boards it runs on, and how accurate
  the moon picture is).

and once per build, written into the output directory:

- ``sitemap.xml`` — every generated page except the developer tools
  under ``_static/`` (the Moon Lab and the keyboard labs are not
  content), ``search.html`` and ``genindex.html``;
- ``robots.txt`` — allows crawling, disallows ``/_static/``, points at
  the sitemap;
- ``favicon.ico`` — a 48 × 48 centre crop of the committed hero photo
  (the clock's home screen: the Moon at the middle of the panel);
- ``404.html`` — the GitHub Pages custom 404 (served with a real 404
  status, ``noindex``, links back to the front page and the search).

The per-page tags reach the template through the existing
``_templates/page.html`` override (the same ``extrahead`` hook that
injects ``theme_sync.js``): this extension puts the raw markup into
``context["seometa_html"]``.

The live site is the GitHub Pages URL the README and the doc links
already use. The Pages deploy uploads the output directory
(``docs/_build/html``, gitignored), so the static files land with the
deploy and need no workflow change.
"""
from __future__ import annotations

import html as _html
import re
from datetime import datetime, timezone
from pathlib import Path

from docutils import nodes

from moonlevel import _BRIEF

BASE_URL = "https://ukos-git.github.io/moon-clock-esp/"
SITE_NAME = "The Moon Phase Clock"
OG_IMAGE = "_static/photos/sim_home.webp"
# Long descriptions get truncated in every SERP snippet; cut at a word
# boundary before the limit.
_MAX_DESC = 159
_SITEMAP_SKIP = ("search.html", "genindex.html", "404.html")

# Structured data for the homepage. The FAQ answers restate what the
# site already says (the front page, the board table, the image gate),
# so the snippet a rich result shows cannot promise anything the page
# does not answer.
_JSON_LD = """
{
  "@context": "https://schema.org",
  "@graph": [
    {
      "@type": "WebSite",
      "name": "The Moon Phase Clock",
      "url": "https://ukos-git.github.io/moon-clock-esp/",
      "description": "A small round desk clock that shows the Moon as it looks right now: a microcontroller computes where the Sun, the Earth and the Moon are, then draws the Moon pixel by pixel from NASA maps of the lunar surface.",
      "image": "https://ukos-git.github.io/moon-clock-esp/_static/photos/sim_home.webp"
    },
    {
      "@type": "FAQPage",
      "mainEntity": [
        {
          "@type": "Question",
          "name": "Does the Moon Phase Clock need the internet to show the moon?",
          "acceptedAnswer": {
            "@type": "Answer",
            "text": "No. It syncs the time over Wi-Fi, then turns the radio off. The phase, the crater shadows and the Moon's tilt are all computed on the microcontroller from NASA maps of the lunar surface that ship with the firmware."
          }
        },
        {
          "@type": "Question",
          "name": "Which boards does the Moon Phase Clock run on?",
          "acceptedAnswer": {
            "@type": "Answer",
            "text": "Three Waveshare boards: the ESP32-S3-Touch-AMOLED-1.75 with a 466 x 466 round AMOLED, the ESP32-P4-WIFI6-Touch-LCD-XC with a 720 x 720 round LCD, and the ESP32-S3-Knob-Touch-LCD-1.8 with a 360 x 360 round LCD and a turning dial."
          }
        },
        {
          "@type": "Question",
          "name": "How accurate is the moon picture?",
          "acceptedAnswer": {
            "@type": "Answer",
            "text": "An automated test (the image gate) renders the moon on a PC with the device's own code and image-diffs it against NASA's own computer-rendered moon. On average the two differ by about 7 brightness steps out of 255."
          }
        }
      ]
    }
  ]
}
"""

_404_HTML = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="light dark">
<meta name="robots" content="noindex">
<title>Page not found - The Moon Phase Clock</title>
<style>
  :root { color-scheme: light dark; }
  body {
    margin: 0; min-height: 100vh; display: grid; place-items: center;
    font: 16px/1.55 system-ui, -apple-system, "Segoe UI", sans-serif;
    background: #f8f8f6; color: #232427;
  }
  @media (prefers-color-scheme: dark) {
    body { background: #131416; color: #e8e8e6; }
    a { color: #c9c9c9; }
  }
  a { color: #525252; }
  main { max-width: 42ch; padding: 2em; text-align: center; }
  h1 { font-size: 1.5em; font-weight: 650; }
  code { font-family: ui-monospace, monospace; }
</style>
</head>
<body>
<main>
  <h1>Page not found</h1>
  <p>That page does not exist here (or moved). The clock is on
     <a href="/">the front page</a>; everything else is under
     <a href="/how-it-works.html">How the clock works</a>,
     <a href="/devices/index.html">The boards</a> or
     <a href="/implementation/index.html">The firmware</a>.</p>
</main>
</body>
</html>
"""


def _truncate(text: str) -> str:
    if len(text) <= _MAX_DESC:
        return text
    cut = text[:_MAX_DESC - 1]
    cut = cut[: cut.rfind(" ")].rstrip(",;: ")
    return cut + "…"


_BRIEF_META = re.compile(r"^(Reader:|They already know:|Page type:)")


def _first_paragraph(doctree) -> str:
    if doctree is None:
        return ""
    for paragraph in doctree.findall(nodes.paragraph):
        candidate = paragraph.astext().strip()
        if candidate:
            return re.sub(r"\s+", " ", candidate)
    return ""


def _description(app, doctree, docname: str) -> str:
    """The page's meta description: the first body paragraph, else the brief."""
    text = _first_paragraph(doctree)
    if not text:
        # No prose in the tree (a generated page): the brief without its
        # structural lines, so the snippet at least says what the page is.
        try:
            src = Path(app.env.doc2path(docname)).read_text(encoding="utf-8")
        except (OSError, TypeError, ValueError, KeyError):
            src = ""
        match = _BRIEF.search(src)
        if match:
            lines = (
                line.strip()
                for line in match.group(1).splitlines()
                if line.strip() and not _BRIEF_META.match(line.strip())
            )
            text = re.sub(r"\s+", " ", " ".join(lines)).strip()
    return _truncate(text)


def _page_context(app, pagename, templatename, context, doctree) -> None:
    if app.builder.name != "html" or not pagename:
        return
    docname = pagename
    title = context.get("title") or SITE_NAME
    if not title.endswith(SITE_NAME):
        title = f"{title} - {SITE_NAME}"
    description = _description(app, doctree, docname)
    url = BASE_URL + pagename + ".html"
    esc = _html.escape
    tags = [
        f'<meta name="description" content="{esc(description)}">',
        '<meta property="og:type" content="website">',
        f'<meta property="og:title" content="{esc(title)}">',
        f'<meta property="og:description" content="{esc(description)}">',
        f'<meta property="og:url" content="{esc(url)}">',
        f'<meta property="og:site_name" content="{esc(SITE_NAME)}">',
        f'<meta property="og:image" content="{esc(BASE_URL + OG_IMAGE)}">',
        f'<link rel="canonical" href="{esc(url)}">',
    ]
    if pagename == "index":
        tags.append('<script type="application/ld+json">' + _JSON_LD + "</script>")
    context["seometa_html"] = "\n".join("    " + tag for tag in tags)


def _build_finished(app, exception) -> None:
    if exception or app.builder.name != "html":
        return
    outdir = Path(app.outdir)

    # sitemap.xml — the pages that were actually written this build.
    entries = []
    for path in sorted(outdir.rglob("*.html")):
        rel = path.relative_to(outdir)
        if any(part == "_static" for part in rel.parts) or rel.name in _SITEMAP_SKIP:
            continue
        mtime = datetime.fromtimestamp(path.stat().st_mtime, tz=timezone.utc)
        entries.append(
            f"  <url>\n"
            f"    <loc>{_html.escape(BASE_URL + rel.as_posix())}</loc>\n"
            f"    <lastmod>{mtime:%Y-%m-%d}</lastmod>\n"
            f"  </url>"
        )
    (outdir / "sitemap.xml").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
        + "\n".join(entries)
        + "\n</urlset>\n",
        encoding="utf-8",
    )

    (outdir / "robots.txt").write_text(
        "User-agent: *\n"
        "Allow: /\n"
        "Disallow: /_static/\n"
        "\n"
        f"Sitemap: {BASE_URL}sitemap.xml\n",
        encoding="utf-8",
    )

    # 404.html — GitHub Pages serves it with a real 404 status for any
    # missing path; it is a noindex page, so it is also skipped from the
    # sitemap (see _SITEMAP_SKIP).
    (outdir / "404.html").write_text(_404_HTML, encoding="utf-8")

    # favicon.ico — the Moon at the middle of the home screen.
    hero = Path(app.confdir) / OG_IMAGE
    if not hero.exists():
        return
    try:
        from PIL import Image

        with Image.open(hero) as image:
            image = image.convert("RGBA")
            width, height = image.size
            side = min(width, height)
            box = ((width - side) // 2, (height - side) // 2,
                   (width + side) // 2, (height + side) // 2)
            image.crop(box).resize((48, 48), Image.LANCZOS).save(
                outdir / "favicon.ico", format="ICO"
            )
    except Exception as exc:  # a favicon must never fail the build
        app.warning(f"seometa: could not build favicon.ico: {exc}")


def setup(app):
    app.connect("html-page-context", _page_context)
    app.connect("build-finished", _build_finished)
    return {"version": "1", "parallel_read_safe": True, "parallel_write_safe": True}
