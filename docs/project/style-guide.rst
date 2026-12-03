How these docs are written
==========================

.. brief:
   Reader: anyone editing these docs, human or agent.
   They already know: RST and the project.
   After this page they can: write a page that fits the rest of the site.
   Page type: reference.

These rules keep the site readable for its audiences: anyone with a
school education, readers with a science background, and, at level 3,
developers changing the firmware and electronics hobbyists or makers
working on the boards and the case.
The research behind them, with sources, is in
``docs/research/documentation-practices.md`` and, for the split into
three levels, ``docs/research/documentation-levels.md``.

Three levels
------------

Every page belongs to one level. The level follows from the folder the
page lives in, and the ``moonlevel`` extension
(``docs/extensions/moonlevel.py``) prints it in a strip above the
title, together with the page brief's *They already know* line.

.. list-table::
   :header-rows: 1
   :widths: 20 30 50

   * - Level
     - Pages
     - The reader and the rules
   * - 1 · The clock
     - :doc:`/how-it-works`, :doc:`/using-the-clock`,
       :doc:`/try-the-simulator`, :doc:`/getting-started`, the boards,
       the housing, the glossary
     - School maths and physics only: angles, a cosine, the solar
       system. No vectors, no code beyond commands to copy. Analogies
       first, then the term. Every page makes sense without a deeper
       one.
   * - 2 · The science
     - ``science/``
     - A science or engineering degree: vectors, rotations, reference
       frames, a reflectance model. The equations are the main text.
       Prototype Python that reads like the maths may stay inline. C,
       source references (by symbol, never by line number) and buffer
       and task names go into a ``for-developers`` box. Do not explain
       dot products here; link the glossary.
   * - 3 · In depth, firmware track
     - ``implementation/``, ``ui/``, ``verification/``,
       ``reference/``, the board pages ``devices/*``, the keyboard
       pages
     - C, FreeRTOS, ESP-IDF and LVGL. Name the files, functions,
       tasks, locks and Kconfig options — by symbol, never by line
       number (the *Code references* rule). The Breathe API pages and
       the GitHub source are the source pages.
   * - 3 · In depth, hardware track
     - ``hardware/``
     - Ohm's law, I²C/SPI, reading a schematic and a datasheet pin
       table; no C needed. Name parts by their part number and lines
       by net or pin name (``ALM``, ``GPIO 21``). Exact pin tables
       stay on the board pages and are linked, not copied. Firmware
       detail goes into a ``for-developers`` box or a link to the
       firmware track.

A fact can appear on more than one level, told at the right depth for
each, but it has one home: the deepest page owns the numbers, and the
shallower pages link to it.

Code detail on a level-2 page goes into a closed box:

.. code-block:: rst

   .. for-developers:: The displaced-normal term in ``moon_bake.c``

      .. code-block:: c
         :caption: components/moon/core/moon_bake.c (...)

         ...

The box renders closed, labelled *Level 3 · for developers*. A
science reader reads past it; a developer opens it in place. If a
number inside the box matters to the model, state it in the prose too.

Before you write: the page brief
--------------------------------

Every page starts with a comment under its title that names its
reader and its job. It does not render:

.. code-block:: rst

   .. brief:
      Reader: <who>.
      They already know: <what>.
      After this page they can: <do or understand what>.
      Page type: <tutorial | how-to | explanation | reference>.

The *They already know* line is shown to readers, in the level strip
above the title, so write it as a plain list a reader can check
themselves against. ``docs/tools/check_docs_drift.py`` (check 10)
fails a page that has a level strip but no brief, or a brief without
this line.

If you cannot fill in the third line, the page does not have a job
yet. Keep each page to one type. Tutorials teach by doing, with one
path and a visible result per step. How-to guides solve one task for
someone who already knows the basics. Explanations say why. Reference
pages state facts in a fixed order.

Sentences
---------

- Lead with the answer: the first sentence of a page or paragraph says
  what it gives the reader.
- One idea per sentence; about 20 words on average, split past 25.
- Active voice and present tense, with the actor named.
- Plain "is" and "has", not "serves as" or "boasts".
- One term per concept, the one in :doc:`the glossary </glossary>`.
  Define or link a term the first time it appears on a page.
- Name things by what the reader sees before what the code calls them.
- Use dashes rarely. A full stop, a colon or parentheses usually work
  better.
- No capital-letter emphasis (ONE, NEVER) and little bold: bold is for
  labels on the device and, rarely, the key term of a section.
- Headings in sentence case that say something ("How a frame reaches
  the panel", not "Frame Path").

Words to avoid
--------------

These make text sound inflated or machine-written. Use the plain
alternative or cut the phrase.

.. list-table::
   :header-rows: 1
   :widths: 45 55

   * - Avoid
     - Use
   * - crucial, pivotal, robust, seamless, comprehensive
     - a fact that shows it, or nothing
   * - serves as, stands as, acts as
     - is
   * - showcases, underscores, leverages
     - shows, stresses, uses
   * - simply, just, easy, obviously, of course
     - (cut)
   * - it is worth noting, note that, please note
     - (cut; use a ``note`` box if it matters)
   * - not just X but Y
     - say what it is
   * - in summary, overall, in conclusion
     - end when the content ends
   * - "…, ensuring smooth operation" (an *-ing* tail)
     - a separate sentence with the actual effect

Current state, then history
---------------------------

Pages describe the firmware as it is now. They do not narrate how it
got there ("used to", "was retired", "since 2026-11-13", "the new …").
Changes, removed features and the user decisions behind them go into
:doc:`/project/history`, one entry each, with the commit linked by the
``:commit:`` role. A page may keep one short line pointing there when
a reader of the current version needs it.

Numbers
-------

Every number comes from a named measurement or from the sources. Where
a drift-checked table exists (Kconfig, constants, partitions, binary
sizes), link to it rather than retyping the number in prose.
``docs/tools/check_docs_drift.py`` checks those tables against the
code, and its pinned-numbers check extends the guard to the prose
constants that have no table — the backlit ``K`` and term width, the
warm tint's multipliers, the tone LUT's bin-1 floor and the cheap
ephemeris's max errors: the pages that state them must keep stating
the number the source currently carries.

When you rewrite a page, run the preservation guard against the last
commit. It lists every label, link, figure and number your edit
dropped:

.. code-block:: bash

   docs/.venv/bin/python docs/tools/check_rewrite_preserved.py docs/<page>.rst

Code references
---------------

Reference C code **by symbol, never by line number**. A line number
rots with the next reflow and nothing but this rule catches it; the
name does not.

- A symbol in the Doxygen scope (the moon core and the device
  headers — see the ``Doxyfile``) may use the ``:doxyref:`` role or
  simply its backticked name; the Breathe API pages
  (``reference/api-core.rst``, ``reference/api-device.rst``) render
  the same symbols from the Doxygen XML, so the docs and the
  signatures cannot drift apart.
- A symbol outside that scope gets its backticked name with the file
  it lives in. Still no number.
- A region inside a function that must be named is a signal to split
  the function into a named one — the reference then names what it
  means.
- Times (``7:00``), CSS values (``min-height:560px``), USB ids
  (``303a:1001``) and format specs (``{h+1:04d}``) are not line
  references and stay.

``docs/tools/check_docs_drift.py`` enforces the rule across every
RST page and ``_graphs`` figure: any ``:NNN`` or ``file.c:NNN`` that
is not one of the exempt shapes above is a drift hit.

Figures
-------

Alt text says in one or two sentences what the figure shows. The
caption says how to read it. Longer discussion belongs in the body
text.

When the same screen or view is shown once per board, put the
captures in per-board tabs rather than stacking them. The local
``boardtabs`` extension (``docs/extensions/boardtabs.py``) provides
the directive; the tabs work without JavaScript, and a reader's board
choice carries across every tab set and page:

.. code-block:: rst

   .. board-tabs::

      .. board-tab:: S3

         .. figure:: ../img/screens/annot/alarm_s3.png
            ...

      .. board-tab:: P4

         ...

      .. board-tab:: Knob

         ...

Content that belongs to one board only (the knob's dial capture, for
example) goes inside that board's tab.

Every page ends with two or three links under **Where to go next**,
one layer deeper or sideways.
