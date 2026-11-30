The C4 architecture model
=========================

.. brief:
   Reader: a maintainer touching the architecture or build-system diagrams.
   They already know: the docs' figure conventions and the moonmedia builder.
   After this page they can: find and extend the C4 model, regenerate its figures, and know which diagrams deliberately stay Graphviz.
   Page type: reference.

The project's C4 model is a single Structurizr DSL workspace,
``docs/model/workspace.dsl``.
It names the people and systems outside the clock, the containers one
source tree builds, and opens two containers to component depth: the
device firmware's layer stack and the build-and-verification chain from
the NASA dataset to the flashed ``moon_assets`` partition.

Why C4, and where it stops
--------------------------

The C4 model expresses structure at system, container and component
level: *what exists* and *what calls what*.
It cannot express the implementation detail the rest of the site is
about — the two cores, the tasks and their pinning, the buffers and the
two locks, the flush strips, the partition layout.
So the scope of the model is the C4-shaped surface of the docs:

- the device firmware's layer stack (the page that owns it:
  :doc:`the system architecture <../implementation/architecture>`);
- the build and verification chain that bakes the moon textures and
  referees the flash (the page that owns it: :doc:`the build system
  <build-system>`);
- and the two outer views that frame both.

Everything finer stays in the committed Graphviz ``.dot`` sources under
``docs/_graphs/`` and the mermaid blocks the other pages use — same
rendering machinery, unchanged.

The four views
--------------

.. list-table::
   :header-rows: 1
   :widths: 24 34 42

   * - View (key)
     - What it says
     - Embedded on
   * - System context (``syscontext``)
     - Who uses the clock; the external systems it talks to (NTP time, the committed NASA dataset).
     - :doc:`the system architecture <../implementation/architecture>`
   * - Containers (``containers``)
     - One source tree, six deployables: firmware (three builds), asset bake, image gate, host simulator, docs site, housing pipeline.
     - :doc:`the system architecture <../implementation/architecture>`
   * - Components — firmware (``firmware-components``)
     - The layer stack: ``main`` → ``clock`` / ``wifi`` / ``ui`` → ``moon`` / ``board`` → vendored BSPs.
     - :doc:`the system architecture <../implementation/architecture>`
   * - Components — build & verification (``build-verification``)
     - Dataset and constants through the bake CLI to the tracked header and the three outputs; the ``FATAL_ERROR`` trio; the partition; the gate on the same bytes.
     - :doc:`the build system <build-system>`

Keeping the model honest is the same discipline as the rest of the
docs: a change to a container's responsibility or a new dependency
between two of them belongs in the same commit as the change, and the
pages that embed the views carry the captions (the RST ``:caption:``
is the figure's description; the view's own description line in the DSL
is the fallback).

The toolchain
-------------

Authoring — the MCP server (local Docker, offline).
The workspace never leaves the machine: the ``structurizr/mcp`` image
serves the DSL tools (validate, parse, inspect) and the per-view
exports over a local port.

.. code-block:: bash

   docker run -d --name structurizr-mcp -e PORT=3000 -p 3001:3000 \
     structurizr/mcp -dsl -plantuml -mermaid

The Claude Code session registers it at local scope (``claude mcp
add --transport http structurizr http://localhost:3001/mcp`` — a
machine-local registration, not committed).
Each DSL edit runs through the ``validate`` tool; a failing parse is a
grammar fix, not a docs fix.
The ``-server-*`` CRUD tools need a Structurizr server and an API key —
the project uses neither, so nothing is hosted.

Rendering — the Structurizr CLI (v2025.11.09).
The render leg is the ``structurizr/cli`` release: a launcher script
plus a ``lib/`` of jars, whose only dependency is a JRE (its bytecode
is class-file 61 = Java 17; the bench and CI run 21).
The bench keeps it under ``~/.local/share/structurizr-cli`` (outside
the tree); the one-shot export of all four views:

.. code-block:: bash

   ~/.local/share/structurizr-cli/structurizr.sh export \
     -f dot -w docs/model/workspace.dsl -o docs/_graphs/c4

The CLI writes one ``.dot`` per view, named by the view key
(``structurizr-syscontext.dot`` …), and the pages render it inline as
SVG through the site's existing ``sphinx.ext.graphviz`` pipeline — the
same mechanism as the hand-authored ``docs/_graphs`` dots.

Regeneration — the media builder.
``docs/_graphs/c4/`` is gitignored build output, like every other
figure: the ``media`` builder's C4 step (``_regen_c4`` in
``docs/extensions/moonmedia.py``) runs the export and strips the
exporter's oversized graph-level title, and the ``builder-inited``
staleness check warns when a committed ``workspace.dsl`` is newer than
the exports.
``make -C docs media`` covers it; CI (``.github/workflows/docs.yml``)
fetches the sha256-pinned CLI zip and runs the same export before the
Sphinx media build.

The house style of a DSL workspace
----------------------------------

The workspace DSL has a few local conventions the pages rely on:

- elements are declared in the ``model`` block, nested under the
  system and its containers; the ``views`` block only SELECTS them.
- a view's description line is the caption fallback the renderer
  carries into the figure.
- text that contains ``<`` or ``>`` (a target placeholder like
  ``out/<target>/``) is written entity-escaped (``&lt;`` ``&gt;``) —
  the DSL parser rejects a raw ``<`` in any description, and the
  Graphviz exporter passes the entity through to ``dot``, which
  decodes it.
- an external system is a plain ``softwareSystem`` carrying the
  ``External`` tag — the parser has no ``externalSoftwareSystem``
  keyword.
