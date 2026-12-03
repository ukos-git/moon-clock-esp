The C4 architecture model
=========================

.. brief:
   Reader: a maintainer touching the architecture or build-system diagrams.
   They already know: the docs' figure conventions and the moonmedia builder.
   After this page they can: find and extend the C4 model, regenerate its
   figures, and know which diagrams belong in it and which stay outside.
   Page type: reference.

The project's C4 model is four D2 files under ``docs/model/c4/``, one per
view: ``syscontext.d2``, ``containers.d2``,
``firmware-components.d2`` and ``build-verification.d2``.
The first two name the person and the systems outside the clock, and the
containers one source tree builds.
The other two open two containers to component depth: the device
firmware's layer stack, and the build-and-verification chain from the
NASA dataset to the flashed ``moon_assets`` partition.
The D2 files are the model; there is no other model file to keep in sync
(:doc:`/project/history` records the earlier toolchain).

Why C4, and where it stops
--------------------------

The C4 model expresses structure at system, container and component
level: *what exists* and *what calls what*.
It cannot express the implementation detail the rest of the site is
about: the two cores, the tasks and their pinning, the buffers and the
two locks, the flush strips, the partition layout.
So the scope of the model is the C4-shaped surface of the docs:

- the device firmware's layer stack (the page that owns it:
  :doc:`the system architecture <../implementation/architecture>`);
- the build and verification chain that bakes the moon textures and
  referees the flash (the page that owns it: :doc:`the build system
  <build-system>`);
- and the two outer views that frame both.

Everything finer stays outside the model: in the hand-authored D2
figures under ``docs/_graphs/`` (rendered by the same ``_regen_d2`` step)
and in the mermaid sequence and flow charts some pages embed (rendered in
the browser).

The four views
--------------

.. list-table::
   :header-rows: 1
   :widths: 24 34 42

   * - View (file)
     - What it says
     - Embedded on
   * - System context (``syscontext.d2``)
     - Who uses the clock; the external systems it talks to (NTP time, the committed NASA dataset).
     - :doc:`the system architecture <../implementation/architecture>`
   * - Containers (``containers.d2``)
     - One source tree, six deployables: firmware (three builds), asset bake, image gate, host simulator, docs site, housing pipeline.
     - :doc:`the system architecture <../implementation/architecture>`
   * - Components — firmware (``firmware-components.d2``)
     - The layer stack: ``main`` → ``clock`` / ``wifi`` / ``ui`` → ``moon`` / ``board`` → vendored BSPs.
     - :doc:`the system architecture <../implementation/architecture>`
   * - Components — build & verification (``build-verification.d2``)
     - Dataset and constants through the bake CLI to the tracked header and the three outputs; the ``FATAL_ERROR`` trio; the partition; the gate on the same bytes.
     - :doc:`the build system <build-system>`

Keeping the model honest is the same discipline as the rest of the
docs: a change to a container's responsibility or a new dependency
between two of them belongs in the same commit as the change.
The pages that embed the views carry the captions (how to read the
figure); a view's own description text lives in its node labels.

The toolchain
-------------

Authoring: D2 is a plain-text diagram language (d2lang); each view is edited in
place under ``docs/model/c4/``.

Rendering: the ``d2`` binary (v0.10.1) is a single static Go binary with no
dependencies. The bench keeps it under
``~/.local/share/d2/d2-v0.10.1/bin/d2`` (outside the tree); the render
leg is the media builder's ``_regen_d2`` step (``docs/extensions/
moonmedia.py``), which renders every tracked ``.d2`` to the same-named
``.svg`` and points at the binary through the ``D2_CLI`` environment
variable (defaulting to the bench path). CI fetches the release
tarball ``d2-v0.10.1-linux-amd64.tar.gz`` (sha256-pinned in
``.github/workflows/docs.yml``) and points ``D2_CLI`` at it.

Regeneration: ``make -C docs media`` (the ``media`` builder) re-renders every ``.d2``.
The four C4 views render into ``docs/_graphs/c4/``; the hand-authored
figures render next to their sources in ``docs/_graphs/``.
The same step strips each SVG's baked white background rect, so the
figures sit on the page colour in light mode. It keeps the white rect
inside the edge-label mask: every edge is drawn through that mask, and
without the white layer the edges vanish. In dark mode
``_static/figures.css`` puts each figure on a light plate, because the
edge labels are dark text with no fill of their own.
The pages embed the ``.svg`` with ``.. figure::``.

The ``.svg`` files are gitignored build output, like every other
figure. At ``html`` build time the ``builder-inited`` staleness check
warns when a tracked ``.d2`` is newer than its ``.svg``.

House conventions of the D2 views
---------------------------------

The four view files share local conventions the pages rely on:

- an element is a D2 shape whose label is ``Name — [Type]`` plus its
  description on wrapped ``\n`` lines; external systems carry a dashed border
  (``stroke-dash: 5``) instead of a tag.
- containers (the system, the firmware container, the bake container)
  are D2 containers with ``fill: transparent`` so only their border and
  label read as the C4 grouping.
- every edge states its style explicitly. D2 (v0.10.1) does not
  cascade a top-level ``style:`` onto edges, so the house edge colour
  (``#8a8a8a``) is stated per edge.
- edges that cross container boundaries are written at the top level
  with absolute paths (``nasa -> moon_clock.bake``). Nested inside a
  container block, D2 mis-resolves the qualified targets and
  auto-creates duplicate raw-id nodes.
- ``direction: down`` keeps the views top-down.

Where to go next
----------------

- :doc:`The system architecture <../implementation/architecture>`: the
  page that embeds three of the views and owns the firmware detail.
- :doc:`The build system <build-system>`: the page that embeds the
  build-and-verification view.
- :doc:`How these docs are written </project/style-guide>`: the figure
  rules every view follows.
