C4 model and figures moved to D2
   The C4 model first lived in a Structurizr workspace, ``docs/model/workspace.dsl``, rendered by the Structurizr CLI (which needs a JRE) with a CLI/MCP toolchain (:commit:`6101a5d4`).
   All figures, including the four C4 views, then moved from Graphviz ``.dot`` to D2 (:commit:`e52070bd`); the workspace was retired in a one-to-one hand port that carried every element and description into the D2 node labels.
   The Graphviz SVGs had been transparent on the dark-mode site; the D2 render step strips the baked white background to keep that.
   See :doc:`/reference/architecture-model`.
