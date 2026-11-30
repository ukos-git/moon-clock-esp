#!/usr/bin/env python3
"""dot2d2.py — one-shot migration of the hand-authored Graphviz ``.dot``
sources under docs/_graphs/ into D2 (d2lang) sources.

Why this exists
---------------
The docs figures used to be authored as Graphviz ``.dot`` and rendered
inline by ``sphinx.ext.graphviz`` (``dot`` on PATH). They are now authored
as D2 (``.d2``) and rendered to SVG by the ``d2`` binary (the docs media
step ``_regen_d2``); the RST embeds the SVG with ``.. image::``. This tool
carries the 131 hand-authored ``.dot`` sources across in one pass so the
migration preserves every figure's provenance comment, node colours,
border styles and edge labels verbatim instead of redrawing them by hand.

The ``.d2`` files are now the source of truth (the ``.dot`` files are
deleted). Re-run this only if a new ``.dot`` is ever added; it is NOT part
of the media pipeline.

Fidelity notes (what D2 can and cannot express here)
----------------------------------------------------
- The house ``.dot`` style is uniform: ``rounded,filled`` boxes, a small
  palette, 12 pt text, ``rankdir`` direction. D2's dagre layout +
  shape styles cover all of it.
- The graph-level ``label=`` title is DROPPED: the RST ``:caption:``
  already carries each figure's description (the site's documented
  convention), so repeating a title inside the figure would be redundant.
- Graphviz node/edge DEFAULTS (``node [...]`` / ``edge [...]``) are folded
  into every node/edge (D2 has no graph-level shape defaults).
- ``style=dashed``/``dotted`` → D2 ``stroke-dash``; ``style=invis`` →
  ``opacity: 0`` (still drives the layout, hides line + arrowhead);
  ``arrowhead=none`` → the arrowless ``a -- b`` connector;
  ``constraint=false`` is dropped (those dashed back-edges stay visually
  secondary through their dashed style).
- Nine figures group nodes in ``{ rank=same; … }`` blocks. The braces are
  DROPPED (a ``;``-statement tokenizer would otherwise glue the closing
  brace onto the following node): dagre has no same-rank grouping, so the
  grouped nodes land wherever the auto-layout puts them — the group's
  RELATIONSHIPS (its edges) are all preserved, only the forced horizontal
  alignment is an accepted approximation of the engine swap.
- Labels are passed through verbatim: Graphviz's ``\\n`` / ``\\"`` are the
  same escapes D2 double-quoted strings use, so no re-escaping is needed.
"""

import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
GRAPHS = HERE.parent / "_graphs"

# The one provenance line that is a pipeline fact (not figure intent): it
# names the OLD renderer. Swap it for the D2 equivalent; keep every other
# comment line (the provenance the pages rely on) byte-for-byte.
OLD_RENDER_LINE = "// Rendered inline as SVG by sphinx.ext.graphviz (dot on PATH)."
NEW_RENDER_LINE = "# Rendered inline as SVG by d2 (the docs/_graphs D2 source; d2 on PATH)."

_BARE_ID = re.compile(r"[A-Za-z_][A-Za-z0-9_-]*")
# D2 keywords that a bare shape id would collide with (verified by probing
# every node name in the 131 figures against d2 v0.10.1: these two are the
# only ones that fail unquoted). Quoting a shape id defeats the collision.
_RESERVED = {"shadow", "steps"}


def _d2_id(name: str) -> str:
    """A D2 shape id. Bare when it is a plain identifier that is not a
    reserved word; quoted otherwise — the wiring/partition figures name
    nodes after GPIOs, offsets and pins (``0`` / ``0x710000`` / ``9``), and
    a couple collide with D2 keywords (``shadow``, ``steps``)."""
    if _BARE_ID.fullmatch(name) and name not in _RESERVED:
        return name
    return '"%s"' % name


def _parse_attrs(body: str) -> dict:
    """Parse a Graphviz ``[ key=value, ... ]`` attribute body (quote-aware
    — ``style="rounded,filled"`` keeps its comma)."""
    out = {}
    s = body.strip()
    if s.endswith("]"):
        s = s[:-1].rstrip()
    i, n = 0, len(s)
    while i < n:
        j = i
        while j < n and s[j] != "=":
            j += 1
        if j >= n:
            break
        key = s[i:j].strip()
        j += 1
        if j < n and s[j] == '"':
            # Scan the quoted value, honouring backslash escapes: the dots
            # use \n (newline) and \" (literal quote) INSIDE labels, and D2
            # double-quoted strings use the same two escapes — so the value
            # is carried through verbatim, and a \" does not close the string.
            k = j + 1
            while k < n:
                if s[k] == "\\" and k + 1 < n:
                    k += 2
                elif s[k] == '"':
                    break
                else:
                    k += 1
            value = s[j + 1:k]
            # A D2 double-quoted string cannot span real newlines: three
            # labels (all in buffers-relay-painter.dot) are wrapped across
            # source lines — fold each real newline (+ its indentation) into
            # the \n escape.
            value = re.sub(r"\n[ \t]*", "\\n", value)
            value = value.replace("\n", "\\n")
            out[key] = value
            j = k + 1
        else:
            k = j
            while k < n and s[k] != ",":
                k += 1
            out[key] = s[j:k].strip()
            j = k
        if j < n and s[j] == ",":
            j += 1
        while j < n and s[j].isspace():
            j += 1
        i = j
    return out


def _strip_braces(body: str) -> str:
    """Remove unquoted ``{``/``}`` — the ``{ rank=same; … }`` blocks
    (nine figures group nodes with them). The statements the blocks hold
    flow through untouched, and the ``rank=same`` statement itself falls
    out of the kv-keep branch below; only the grouping is lost (see the
    module docstring). Quoted strings are copied verbatim — a label may
    itself carry braces — with the same backslash-escape handling as
    :func:`_statements`."""
    out = []
    i, n = 0, len(body)
    while i < n:
        c = body[i]
        if c == '"':
            out.append(c)
            i += 1
            while i < n:  # copy the whole quoted string, escapes included
                out.append(body[i])
                if body[i] == "\\" and i + 1 < n:
                    out.append(body[i + 1])
                    i += 2
                    continue
                if body[i] == '"':
                    break
                i += 1
            i += 1
            continue
        if c in "{}":
            i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out)


def _strip_comment(line: str) -> str:
    """Drop a ``//`` trailing comment, respecting double-quoted strings."""
    i, n, inq = 0, len(line), False
    while i < n - 1:
        c = line[i]
        if c == '"':
            inq = not inq
        elif not inq and c == "/" and line[i + 1] == "/":
            return line[:i]
        i += 1
    return line


def _statements(body: str) -> list:
    """Split the digraph body into statements on the ``;`` separators —
    but only the ones OUTSIDE double-quoted strings: 129 of the 131 figures
    carry a ``;`` inside a label ("settings; roller commit ..."), and 8
    labels carry ``[``/``]`` (index names like ``TONE_LUT[0]``). A naive
    ``split(";")`` mangles every one of those."""
    stmts = []
    cur = []
    i, n = 0, len(body)
    while i < n:
        c = body[i]
        if c == '"':
            cur.append(c)
            i += 1
            while i < n:  # copy the whole quoted string, escapes included
                cur.append(body[i])
                if body[i] == "\\" and i + 1 < n:
                    cur.append(body[i + 1])
                    i += 2
                    continue
                if body[i] == '"':
                    break
                i += 1
            i += 1
            continue
        if c == ";":
            s = "".join(cur).strip()
            if s:
                stmts.append(s)
            cur = []
            i += 1
            continue
        cur.append(c)
        i += 1
    s = "".join(cur).strip()
    if s:
        stmts.append(s)
    return stmts


def _style_for(attrs: dict, defaults: dict) -> list:
    """Build a D2 ``style: { ... }`` body for a shape from the merged
    Graphviz attrs (defaults first, per-shape overrides win)."""
    m = {**defaults, **attrs}
    style = []
    fill = m.get("fillcolor")
    if fill:
        style.append('fill: "%s"' % fill)
    stroke = m.get("color")
    if stroke:
        style.append('stroke: "%s"' % stroke)
    fontcolor = m.get("fontcolor")
    if fontcolor:
        style.append('font-color: "%s"' % fontcolor)
    pen = m.get("penwidth")
    if pen:
        try:
            style.append("stroke-width: %d" % int(float(pen) + 0.5))
        except ValueError:
            pass
    st = m.get("style", "")
    if "dashed" in st:
        style.append("stroke-dash: 5")
    elif "dotted" in st:
        style.append("stroke-dash: 1")
    return style


def _node_shape(attrs: dict) -> str:
    """A D2 ``shape:`` line for non-default shapes ('' = the default
    rounded rect)."""
    if attrs.get("shape") == "note":
        return "shape: document"
    return ""


def convert(src_text: str) -> str:
    lines = src_text.splitlines()

    # --- provenance comments (the // lines before the digraph keyword) ---
    # Emitted as `#` comments, not `//`: D2 v0.10.1 has a lexer bug where a
    # `//` comment LINE that ends in `:` (a whole sentence, ~115 of them) is
    # mis-parsed ("missing value after colon"), while the same text as a `#`
    # comment compiles. `#` is an equally valid D2 line-comment, so every
    # provenance line is carried over byte-for-byte under it.
    di = next((i for i, l in enumerate(lines) if re.match(r"\s*digraph\b", l)),
              len(lines))
    prov = []
    for l in lines[:di]:
        s = l.strip()
        if s.startswith("//"):
            text = s[2:]
            if s == OLD_RENDER_LINE:
                prov.append(NEW_RENDER_LINE)
            else:
                prov.append("#" + text)

    # --- body: strip comments, drop the digraph wrapper, split on ';' ---
    body = "\n".join(_strip_comment(l) for l in lines[di:])
    body = re.sub(r"^\s*digraph\s+\w+\s*\{", "", body, count=1, flags=re.M)
    body = re.sub(r"\}\s*$", "", body)
    body = _strip_braces(body)  # the rank=same blocks' braces

    node_def, edge_def, graph = {}, {}, {}
    nodes = {}       # name -> attrs (declaration order)
    edges = []       # (a, b, attrs)
    order = []       # first-seen node names (for stable output)

    def touch(name):
        if name not in nodes:
            nodes[name] = {}
            order.append(name)

    for stmt in _statements(body):
        if re.match(r"^(graph|node|edge)\b", stmt):
            which = re.match(r"^(graph|node|edge)\b", stmt).group(1)
            d = _parse_attrs(stmt.partition("[")[2])
            (graph if which == "graph" else node_def if which == "node" else edge_def).update(d)
            continue
        # Greedy `(.*)\]`: a label may itself contain ] (TONE_LUT[0]); the
        # statement ends at the attribute block's closing bracket, so the
        # LAST ] is the real one.
        m = re.match(r"^(\w+)\s*->\s*(\w+)(?:\s*\[(.*)\])?$", stmt, re.S)
        if m:
            a, b, attrs = m.group(1), m.group(2), m.group(3) or ""
            touch(a); touch(b)
            edges.append((a, b, _parse_attrs(attrs)))
            continue
        m = re.match(r"^(\w+)\s*\[(.*)\]$", stmt, re.S)
        if m:
            name, attrs = m.group(1), _parse_attrs(m.group(2))
            touch(name)
            nodes[name].update(attrs)
            continue
        if re.match(r"^\w+$", stmt):
            touch(stmt)
            continue
        # Graphviz attrs written bare (rankdir=TB, label="..", ...) — the
        # graph-level ones we keep; everything else is a layout hint D2
        # owns and is dropped.
        kv = re.match(r"^(\w+)\s*=\s*(.+)$", stmt)
        if kv and kv.group(1) in ("rankdir", "label", "labelloc", "labeljust",
                                  "fontname", "fontsize"):
            graph[kv.group(1)] = kv.group(2).strip().strip('"')

    # --- emit ---
    out = []
    for l in prov:
        out.append(l)
    out.append("")
    dr = graph.get("rankdir", "TB")
    out.append("direction: %s" % ("right" if dr == "LR" else "down"))
    out.append("")

    for name in order:
        attrs = nodes[name]
        style = _style_for(attrs, node_def)
        shape = _node_shape({**node_def, **attrs})
        label = attrs.get("label")
        id_ = _d2_id(name)
        if label is not None:
            head = '%s: "%s"' % (id_, label)
        else:
            head = id_
        # Semicolons, NOT commas, between style entries: the D2 v0.10.1
        # lexer mis-parses a comma-separated quoted value inside a map
        # ("unexpected text after double quoted string"); semicolons are
        # the documented entry separator.
        parts = [p for p in (shape, "style: {%s}" % "; ".join(style)) if p]
        if parts:
            out.append("%s {\n  %s\n}" % (head, "\n  ".join(parts)))
        else:
            out.append(head)

    out.append("")
    for a, b, attrs in edges:
        merged = {**edge_def, **attrs}
        style = _style_for(merged, {})
        arrowless = merged.get("arrowhead") == "none"
        # `--` is the visible arrowless connector (the dots' arrowhead=none,
        # a layout-only choice — D2 has no arrow keyword); opacity:0 keeps
        # the invis layout glue invisible AND drops its arrowhead.
        con = " -- " if arrowless else " -> "
        if "invis" in merged.get("style", ""):
            style.append("opacity: 0")
        label = merged.get("label")
        left = _d2_id(a) + " " + con + " " + _d2_id(b)
        if label is not None:
            left = '%s: "%s"' % (left, label)
        if style:
            # semicolons, not commas — see the node block above.
            out.append("%s { style: {%s} }" % (left, "; ".join(style)))
        else:
            out.append(left)

    return "\n".join(out) + "\n"


def main(argv):
    # Convert every docs/_graphs/*.dot (NOT the c4/ subdir — those are the
    # Structurizr exports, retired by hand). ``--out DIR`` redirects the
    # .d2 output; default is in-place next to each .dot.
    outdir = None
    positional = []
    i = 1
    while i < len(argv):
        if argv[i] == "--out":
            outdir = Path(argv[i + 1]); i += 2
        else:
            positional.append(argv[i]); i += 1
    if positional:
        targets = [Path(p) for p in positional]
    else:
        targets = sorted(GRAPHS.glob("*.dot"))
    rc = 0
    for t in targets:
        d2 = convert(t.read_text(encoding="utf-8"))
        dest = t.with_suffix(".d2")
        if outdir:
            dest = outdir / dest.name
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(d2, encoding="utf-8")
        print("wrote %s" % dest)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv))
