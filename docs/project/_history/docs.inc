C4 model and figures moved to D2
   The C4 model first lived in a Structurizr workspace, ``docs/model/workspace.dsl``, rendered by the Structurizr CLI (which needs a JRE) with a CLI/MCP toolchain (:commit:`6101a5d4`).
   All figures, including the four C4 views, then moved from Graphviz ``.dot`` to D2 (:commit:`e52070bd`); the workspace was retired in a one-to-one hand port that carried every element and description into the D2 node labels.
   The Graphviz SVGs had been transparent on the dark-mode site; the D2 render step strips the baked white background to keep that.
   See :doc:`/reference/architecture-model`.

D2 edges were invisible, and the mermaid graphs moved to D2
   From the D2 migration (:commit:`e52070bd`) to :commit:`51dd0464`, the background strip also deleted the white reveal layer of each figure's edge-label mask.
   Every edge is drawn through that mask, so 135 of the 139 figures showed their boxes and edge labels but no lines or arrowheads.
   The strip now leaves the mask alone, and in dark mode ``_static/figures.css`` puts each figure on a light plate so the edge labels stay readable.
   The seven client-side mermaid graphs (the animation, sleep, display, knob and navigation pages) became D2 figures in the same pass, which retired the mermaid CDN script and ``mermaid_init.js``.
   See :doc:`/reference/architecture-model`.

The housing left the repository
   The universal 3D-printed housing (a Blender build of one chassis and four board seats, two STL audits, and the renders the case pages embedded) was tracked here until 2026-12-03.
   It is no longer kept in this repository, so its two pages, its history and the Blender step of the docs workflow went with it; the files remain in the git history.
