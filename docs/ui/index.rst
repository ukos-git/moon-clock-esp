The user interface
==================

.. brief:
   Reader: a developer working on any screen or the navigation graph.
   They already know: C, LVGL, the simulator screenshot pipeline.
   After this page they can: find every screen's page and know which board reaches it.
   Page type: reference (section index + reachability matrix).

The UI has nineteen screens, and each one has its own page. Five are
moon screens: the clock and the moon in the product's sleep and wake
states. Fourteen are settings screens: the hub and its thirteen
sub-screens. ``enum ScreensEnum`` in :csrc:`components/ui/screens.h`
lists them all.

Each screen page carries three things:

- simulator screenshots for the three family panels: S3 466×466 first,
  P4 720×720 second, and the knob at 360×360. The knob's sleep views
  are the ladder's last-lit frames, so the set covers the whole enum;
- annotated callouts that name every pointing element on the two clock
  panels;
- a per-element table that links each element to its code and its
  Kconfig or SPIFFS option.

The knob column shows the raw app panel. It is the same shared
``screens.c`` compiled under ``CONFIG_BOARD_KNOB``, including the P2
dial surface. Callout enclosures exist only for the two clock
housings. The knob's own overlays, such as the battery gauge, live in
the ``knob_ui`` component and are not part of the simulator set.

All moon screens share one clock widget (the layout contract in
``screens.h``). The digits on every moon screen are the same three
objects, reparented on each screen switch.

Which screens each variant reaches
----------------------------------

Every board ships the full ``ScreensEnum``, and every board reaches
all 19/19. The reachability is computed from the code that loads
screens; no screen is compiled out on any board.

The hub's manual-time clock entry is on every board. A board whose
WiFi sync is unavailable can therefore still be corrected by hand. The
S3 writes its PCF85063A, and the P4 and the knob set the host clock.

The knob's two sleep views are machine-loaded too. The ladder loads
the family screens as its last-lit frames: light sleep at the clock's
dimmed alpha, deep sleep with the clock hidden. After them it dims the
real backlight or runs the real ``esp_deep_sleep_start`` (:doc:`the
knob display <../implementation/knob-display>`).

The knob does reach the transient WiFi screen. It registers
``action_update_clock_display``, so the hourly sync gate runs
there, and a commit on the wheel keyboard starts a sync. Only the sync
on the wake path is clock-only.

The performance page prices the same graph in taps, as :ref:`the tap
ladder <taps-ladder-perf>` in :doc:`the performance page
<../verification/performance>`. It gives the BFS depth from the awake
home per board, the four machine-only rows with their drivers, and the
price per character on the wheel. Its figure script asserts 19/19/19
against this matrix when it draws the bars.

.. list-table::
   :header-rows: 1
   :widths: 30 7 7 7 49

   * - Screen
     - S3
     - P4
     - Knob
     - Reached via / why absent
   * - :doc:`modem-sleep <modem-sleep>` (airplane home)
     - ✓
     - ✓
     - ✓
     - Boot home on every board (``ui_init``); a tap opens the hub (gated on ``!clock_is_idle()`` — fires only while awake; a wake tap lands on the sleep screen's root, which has no handler, so opening the hub is a deliberate second tap).
   * - :doc:`wifi <wifi>` (transient sync)
     - ✓
     - ✓
     - ✓
     - Shown while a sync is in flight (hourly gate, wake path on the clocks, keyboard commit). On the knob the hourly gate and the keyboard commit run; its background SNTP join shows nothing.
   * - :doc:`light-sleep <light-sleep>` (dim state)
     - ✓
     - ✓
     - ✓
     - Machine-loaded (idle ladder). On the knob it is the ladder's last-lit frame (``power.c``), after which the real LCD backlight ramps down (LEDC, GPIO 47).
   * - :doc:`deep-sleep <deep-sleep>` (app-dark state)
     - ✓
     - ✓
     - ✓
     - Machine-loaded (countdown). On the knob it is the ladder's last-lit frame (``power.c``), retained in panel RAM, then the real ``esp_deep_sleep_start`` (panel off, RTC TIMER wake).
   * - :doc:`alarm <alarm>`
     - ✓
     - ✓
     - ✓
     - ``action_alarm_triggered``; touch dismisses.
   * - :doc:`settings-hub <settings-hub>`
     - ✓
     - ✓
     - ✓
     - Home tap. Eight ring icons, 45° apart, on every board.
   * - :doc:`settings-alarm <settings-alarm>`
     - ✓
     - ✓
     - ✓
     - Hub icon.
   * - :doc:`settings-pomodoro <settings-pomodoro>`
     - ✓
     - ✓
     - ✓
     - From the alarm-rules screen.
   * - :doc:`settings-alarm-time <settings-alarm-time>`
     - ✓
     - ✓
     - ✓
     - From the alarm-rules screen.
   * - :doc:`settings-light-sleep <settings-light-sleep>`
     - ✓
     - ✓
     - ✓
     - Hub icon; on the knob the same ``idle_timeout_sec`` key commits its own dim ladder.
   * - :doc:`settings-deep-sleep <settings-deep-sleep>`
     - ✓
     - ✓
     - ✓
     - Hub icon; on the knob the same countdown key arms its RTC TIMER deep sleep.
   * - :doc:`settings-wifi <settings-wifi>`
     - ✓
     - ✓
     - ✓
     - Hub icon (a background scan runs while open).
   * - :doc:`settings-wifi-password <settings-wifi-password>`
     - ✓
     - ✓
     - ✓
     - An AP row on the scan screen; the way back is the centre long press, or the discard key on an empty entry.
   * - :doc:`settings-time <settings-time>`
     - ✓
     - ✓
     - ✓
     - The ring's clock icon, unconditional on every board — the offline fallback: when WiFi sync is unavailable, the time can still be corrected by hand (S3: PCF write; P4/knob: host clock).
   * - :doc:`settings-tz <settings-tz>`
     - ✓
     - ✓
     - ✓
     - Hub globe icon.
   * - :doc:`settings-alarm-sound <settings-alarm-sound>`
     - ✓
     - ✓
     - ✓
     - Hub speaker icon. The knob has no codec — its ``esp_codec_dev`` shim is silent, so the preview plays nothing there.
   * - :doc:`settings-display <settings-display>`
     - ✓
     - ✓
     - ✓
     - Hub rotate icon (the ring's 8th entry on every board). The wall-mount base-angle trim: drag the rim handle, the angle saves on release (settings.txt ``display_rotation_deg``).
   * - :doc:`settings-alarm-auto <settings-alarm-auto>`
     - ✓
     - ✓
     - ✓
     - From the alarm-rules screen (the hourglass). The fired alarm screen hands over to home once the stored duration elapsed without a press.
   * - :doc:`settings-church-bell <settings-church-bell>`
     - ✓
     - ✓
     - ✓
     - From the alarm-rules screen (the bell). Releasing the period roller arms the bell; the fire strikes the hour count at the top of the hour and MM/N minutes past it.

Menu navigation
---------------

Every navigation is one ``loadScreen`` call, and therefore one atomic
whole-panel flush (:doc:`the display pipeline
<../implementation/display>`). The two figures below draw every screen
as a box and every navigation as an arrow, labelled where a gesture or
an event drives it. The graph lives in the shared ``screens.c`` and is
identical on all three boards. The knob only adds its dial cursor on
top (:ref:`dial-semantics-knob <dial-semantics-knob>`).

The first figure is the top level: the home screen, the hub, and the
two screens that only the firmware loads.

.. figure:: ../_graphs/ui-index-nav.svg
   :align: center
   :alt: The top-level menu graph: a tap on the airplane home opens the settings hub, the hub opens its sub-screens, and the transient WiFi sync and the alarm screen are loaded by the firmware, not by a menu.

   Read from the airplane home. Blue arrows are the menu path; solid
   arrows open a screen and dashed arrows return. Amber boxes are the
   machine-loaded screens with no menu entry. The home tap opens the
   hub only while awake (``!clock_is_idle()``). The grey box seals the
   eleven sub-screens, which the next figure opens.

The second figure opens the hub. Every sub-screen's exit returns to
the level that called it.

.. figure:: ../_graphs/ui-index-nav-hub.svg
   :align: center
   :alt: The settings hub opened: eight sub-screens open from the ring and exit back to it, the alarm rules open pomodoro and alarm time and toggle the church bell in place, and the WiFi scan list opens the password keyboard, whose commit starts the transient WiFi sync.

   Read from the hub on the left. A two-headed arrow is an open and its
   exit back. The keyboard has no exit button: a centre long press, or
   the discard key on an empty entry, returns to the scan list. Its
   commit writes the credentials and starts the sync from the first
   figure.

The rules the graph encodes:

- **Sub-screen exits return to the calling level**, not to a fixed
  root (``settings_sub_screen_prepare``). The alarm sub-screens
  return to the alarm-rules screen and every other sub-screen to the
  hub. The hub returns to the level that opened it, which is the home
  screen on the normal path.
- **Leaving the hub starts no sync.** It loads the home screen only.
  The sync triggers are the hourly gate, the wake path (clocks only)
  and the keyboard commit.
- **The deep-sleep icon sits at the bottom (180°)**, and the code finds
  it by target, not by index. The anchor therefore cannot drift when
  the ring's count or order changes (:doc:`settings-hub
  <settings-hub>`).
- **The transient WiFi screen has no menu entry.** It appears while a
  sync is in flight. Three triggers start a sync: the hourly gate at
  rest on the home screen, the wake path on the clocks, and the
  keyboard commit. The screen drops back to the airplane home on
  ``s_wifi_sync_done``.
- **The alarm screen has no menu entry either.** The alarm scheduler
  shows it, and a touch dismisses it.

.. _screen-population-ui:

The population in one picture (built once, visited free)
--------------------------------------------------------

All nineteen screens are built once at boot and stay alive, so a
visit creates nothing. The navigation graph above says which screens
exist and which may open which. The figures below show what is alive
while those edges are walked. ``ui_init`` (``ui.c``) runs
``create_screens()``, which calls all nineteen ``create_screen_*``
functions in enum order. Each one roots its screen at exactly one
detached ``lv_obj_create(0)``.

Only after that does ``ui_init`` call
``loadScreen(SCREEN_ID_MODEM_SLEEP)``, so every object exists before
the first frame is shown. The population is 265 object instances under
17 roots, identical on every board: the hub's 8-icon ring makes the
counts agree. The code states the contract in ``screens.c``:
*"The widgets are created once (loadScreen never destroys them), so
the pointers live here."* The awake user sees 17 of the 265 objects. A
visit creates nothing, destroys nothing, and at most pays for an entry
refresh.

The first figure is the overview: the boot spine that builds the
population, the population itself (the "hidden city"), and a visit.
The EEZ_FOR_LVGL twin (``ui.c``) is drawn only as a note: it never
shipped and is priced nowhere.

.. figure:: ../_graphs/screen-population.svg
   :align: center
   :alt: The population as three solid boxes: ui_init builds the hidden city of 17 roots and 265 objects, which feeds the zero-cost visit. Dashed notes mark the EEZ twin and the knob's no-widgets rule.

   Read left to right. Each solid box is sealed and opens into its own
   figure below; the amber box is the population. Dashed boxes are
   notes (grey: the unshipped EEZ twin; violet: the knob), not code
   paths.

The overview leaves the navigation edges out on purpose: they are the
navigation figures above, and the tap costs are in :ref:`the tap ladder
<taps-ladder-perf>`. ``docs/tools/gen_perf_assembly.py`` parses the
arithmetic live (per-screen bars, per-board totals); its parsers fail
with SystemExit and are this sketch's twin. The object cost in bytes
is the static footprint on :doc:`the performance page
<../verification/performance>`.

The second figure opens the city. ``create_screens()`` (``screens.c``)
calls exactly the 17 ``create_screen_*`` functions in enum order. Each
creator roots at exactly one detached ``lv_obj_create(0)`` (layout
contract 1), and the twin parser fails on a second root or a missing
creator.

.. figure:: ../_graphs/screen-population-city.svg
   :align: center
   :alt: The hidden city opened: create_screens feeds the four moon roots (with the shared moon image and the one reparented clock widget), the hub, the amber wheel at 150 objects, and the eleven small screens.

   Read top to bottom from ``create_screens``. Each box below it is a
   group of roots with its object count, or a shared object the moon
   roots hang on. Amber marks the biggest cost (the wheel) and the one
   shared moon image.

The counts in the city:

- **The four moon roots** carry 17 (modem-sleep, including the clock
  widget), 4 (wifi), 3 (light-sleep) and 4 (deep-sleep) objects. The
  wifi screen has no seconds arc, and its clock container is hidden,
  so it shows no time while the sync runs. They are the only ``moon_screen_prepare`` call
  sites (``screens.c``). One moon image serves all four
  (``moon_ui_create_image``, ``moon_ui.c``; ``screens.c``:
  "s_images[] stays at the four moon screens"). The 12 settings
  screens and the alarm screen have no moon by design.
- **The hub** has 11 objects: eight ``ring[]`` labels (``screens.c``),
  the exit and the root. The clock icon that opens settings-time is
  the ring's first entry on every board.
- **The wheel** has 150 objects, 57 % of the total: 42 arcs, 49
  containers and 59 labels from the 12-sector loop
  (``WHEEL_N_SECTORS``, ``screens.c``) and the 26 letters × 2. The
  wheel is not a roller.
- **The other 11 screens** have 3 to 12 objects each: the alarm view
  is the lightest at 3, and settings-time has 12. All 14 ``lv_roller``
  instances live on those screens, none in the wheel.
- **The clock widget** is created exactly once (layout contract 2) and
  is 13 of the home's 17 objects. ``ui_clock_attach_to``
  (``screens.c``) reparents it onto every moon root; for settings
  screens the clock is "computed, not rendered".

The per-board totals agree: 265 objects on the S3, the P4 and the
knob.

The third figure opens a visit: the build-once bill. ``loadScreen``
(``ui.c``) swaps roots with ``lv_scr_load``. Then
``ui_clock_attach_to`` and ``moon_ui_screen_switched`` land the atomic
frame. No creator call sits inside ``loadScreen``, and the twin parser
fails on any ``*_create(`` there.

.. figure:: ../_graphs/screen-population-visit.svg
   :align: center
   :alt: A visit opened: loadScreen with zero creator calls feeds the entry refresh with exactly eleven cases and the tick dispatch to the current screen only, with a dashed pointer to the 0x51 fade.

   Read top to bottom from ``loadScreen``. Solid arrows are what every
   visit runs; the amber box is the only per-visit cost. The dashed
   box points at the fade mechanics, which another figure draws.

``settings_screen_refresh_for`` (``screens.c``) has exactly 11 cases:
the 11 sub-screens pay an entry refresh (rollers re-seed from model
state), never a rebuild. ``ui_tick`` (``ui.c``) dispatches through
``tick_screen_funcs[]`` (``screens.c``, the 17 tickers in enum order),
so the sixteen off-screen roots tick zero times per frame. The switch
rides the 0x51 fade-to-black (``UI_SCREEN_SWITCH_FADE``; the internals
are in ``docs/_graphs/screen-switch.d2``). The both-moon test
(``ui.c``) skips the fade between two moon roots: "a fade with nothing
to fade".

The rules the graph encodes:

- **Built once, before the first frame.** ``create_screens()``
  (``screens.c``) runs inside ``ui_init`` before the first
  ``loadScreen``. Each of the 17 creators owns exactly one detached
  root (layout contract 1).
- **Never destroyed.** ``loadScreen`` (``ui.c``) contains no
  creator call and no destroy call, and the twin parser refuses to
  draw if a ``*_create(`` ever appears inside it. A switch swaps
  roots, reparents the single clock widget (``ui_clock_attach_to``,
  ``screens.c``; "computed, not rendered" for settings screens)
  and lands the atomic frame.
- **Most objects sit on one screen.** The round keyboard assembles 150
  of the 265 objects (57 %), and it is not a roller. The family's 14
  ``lv_roller`` instances all live on the list screens. The four
  sleep-state roots share one moon image (``s_images[]`` stays at the
  four, ``screens.c``).
- **Only the current screen ticks.** ``ui_tick`` (``ui.c``)
  dispatches through ``tick_screen_funcs[]`` (``screens.c``) to
  the loaded screen alone, so the sixteen off-screen roots do no work
  per frame. On each visit the 11 sub-screens also pay one entry
  refresh (``settings_screen_refresh_for``, ``screens.c``, exactly
  11 cases): rollers re-seed and nothing is rebuilt.
- **The knob adds no widgets.** Its P2 dial block
  (``screens.c``) contains zero ``lv_*_create`` calls; the
  dial cursor only restyles existing objects. The dial's input path is
  covered :ref:`below <input-chain-ui>`.

The picture leaves three things out, each covered elsewhere:

- the navigation edges: the navigation figures above, with the tap costs in
  :ref:`the tap ladder <taps-ladder-perf>`;
- the fade mechanics of a switch: ``docs/_graphs/screen-switch.d2``;
- the RAM the 265 objects cost: the static footprint on :doc:`the
  performance page <../verification/performance>`.

:ref:`The assembly ladder <assembly-ladder-perf>` re-derives the
object counts and the build-once invariants from the sources whenever
the figure is built.

.. _type-family-ui:

The type in one picture (seven faces, three tiers, two choosers)
----------------------------------------------------------------

Every glyph on every screen comes from seven font faces, baked three
times, once per panel density. The faces are two Montserrat weights
for the digits, two full-ASCII SSID faces, a hand-tuned 12-glyph
weekday face and two Font Awesome icon faces. The three tiers are
``fonts/`` (96/48/32 px on the 466 S3), ``fonts_p4/`` (148/74/50 on
the 720 P4) and ``fonts_knob/`` (74/37/25 on the 360 knob).

The 21 files carry identical ``lv_font_t`` symbol names, so choosing a
tier means choosing a directory. The ``FONT_DIR`` ladder in
``components/ui/CMakeLists.txt`` picks one tier per board
(``KNOB_BOARD`` / ``CONFIG_BOARD_P4`` / default), and
``app/build.sh --panel`` mirrors that choice for the
screenshots. ``fonts.h`` and every consumer stay unchanged.

A repo-wide grep for ``&ui_font_`` hits exactly two files:
``screens.c`` (46 references) and ``styles.c`` (4). The knob's and the
clocks' other sources never ask for a font directly; they go through
``screens.c``.

The figures follow the population sketches: one overview, then a
detail sketch per sealed box. The overview below answers four
questions:

- where the type comes from: the foundry;
- what it is: the seven faces;
- how it is baked: the three tiers and their two choosers;
- who asks for it: the two askers.

.. figure:: ../_graphs/type-family.svg
   :align: center
   :alt: The type family as five boxes: the dashed foundry and the askers feed the seven faces, which bake into the three tier directories armed by the dashed choosers.

   Read top to bottom. Solid boxes are sealed and open in the figures
   below; dashed boxes are inputs (the foundry, the choosers). The
   foundry and the askers feed the faces; the faces and the choosers
   feed the tiers.

The family rests on three claims:

1. 21 files = 7 faces × 3 tiers, with identical ``lv_font_t`` symbols
   and identical Opts charsets. The tier swap is a pure ``--size``
   choice, so ``fonts.h`` and every consumer are unchanged.
2. The regular icon face is uniform across tiers: alarm U+F34E, moon
   U+F186 and the clock U+F017 (the ring's first entry on every
   board).
3. Each face carries exactly what the firmware can ask for.

:ref:`The glyph ladder <glyph-ladder-perf>` re-derives every glyph
count, raster byte total and ask count from the 21 files and the two
asker files, with parsers that fail with SystemExit.

The faces figure opens the seven faces, one box per face, with its
glyph count and what it inks.

.. figure:: ../_graphs/type-family-faces.svg
   :align: center
   :alt: The seven faces side by side: two digit faces, two SSID faces and the amber weekday face, then the two violet icon faces, each with its glyph count and what it inks.

   Read left to right. Blue boxes are the Montserrat text faces, the
   amber box is the hand-picked weekday face, and violet boxes are the
   two Font Awesome icon faces.

What each face carries:

- ``montserrat_bold_96_numbers`` carries 12 glyphs (Opts
  ``--symbols - --range 48-58``: the digits, ':' from the range, and
  '-') and inks the home clock's HH:MM.
- ``montserrat_regular_48_numbers`` carries 13 (it adds the dot). It
  is the face of the settings-time date editor: three day/month/year
  rollers (``screens.c``) and the two "." separators.
- The two SSID faces cover the full printable range, Opts
  ``-r 32-126``, 95 glyphs.
- ``montserrat_regular_32_range`` is the hand-tuned 12-glyph weekday
  alphabet. Its Opts ``-r 45,70,77,83,84,87,97,101,104,111,114,117``
  give '-' F M S T W a e h o r u. Those are exactly the letters the two
  weekday tables can spell (``s_day_abbr[7]`` ``actions.c`` and
  ``ALARM_DAY_ABBR[7]`` ``screens.c``).
- The solid icon face carries 8 glyphs (Opts range
  61457,61480,61527,61612,61830,61931,62193,62194). They are power-off
  U+F011 (the sleep-timer kill switch), speaker U+F028, xmark U+F057,
  globe U+F0AC, moon U+F186, wifi U+F1EB, rotate U+F2F1 and stopwatch
  U+F2F2.
- The regular icon face carries 3 on every tier (62286,61830,61463 =
  alarm U+F34E, moon U+F186, clock U+F017). The clock is the ring's
  first entry on every board, so the S3's tier bakes it too.

The tiers figure opens the bake: one directory per panel density, and
the two choosers that pick one directory per build.

.. figure:: ../_graphs/type-family-tiers.svg
   :align: center
   :alt: The three tiers: two amber choosers point at the three tier directories with their per-panel pixel sizes; dashed edges mark the Opts inheritance between tiers.

   Read left to right. The amber boxes are the choosers: solid arrows
   from the device chooser (CMake), dashed arrows from the host
   chooser (app), each labelled with its branch. Dashed arrows
   between the tiers mark Opts inheritance.

The three tiers (``components/ui/CMakeLists.txt``):

- ``fonts/`` is the S3's 466 px set (96/48/32, icons 96);
- ``fonts_p4/`` is the P4's 720 px set (148/74/50, icons 148);
- ``fonts_knob/`` is the knob's 360 px set (74/37/25, icons 74).

All three carry identical symbol names, so ``fonts.h`` and every
consumer are unchanged (the CMakeLists comment's own words). All seven
faces share their Opts charset across tiers byte for byte; only
``--size`` differs. The regular icon face's range is
62286,61830,61463,61463 on every tier: the clock entry (the ring's
first entry) is unconditional, so the S3's tier carries the glyph.

The device chooser is the ``FONT_DIR`` ladder (``if(KNOB_BOARD)`` /
``elseif(CONFIG_BOARD_P4)`` / ``else fonts``), and it keys on project
variables on purpose. The early requirements pass reads neither
project variables nor ``CONFIG_`` symbols. That is harmless here,
because only the target pass consumes SRCS. The host chooser is
``app/build.sh``: ``--panel 466`` selects ``fonts/``,
``720`` selects ``fonts_p4/`` (with ``-DCONFIG_BOARD_P4=1``) and
``360`` selects ``fonts_knob/`` (with ``-DCONFIG_BOARD_KNOB=1``). In
the script's words, "the symbol names are identical, screens.c is
shared".

The foundry of the overview: all 21 files carry an ``lv_font_conv``
provenance header ("Size/Bpp/Opts"), and every file is
``--no-compress`` at Bpp 4. The four source faces live in
``assets/fonts/``: Montserrat Regular and Bold .ttf, Font Awesome 7
Free-Regular-400 and Free-Solid-900 .otf. The shelf also holds
siblings that no tier bakes.

The asks figure opens the other end: which code asks for which face.

.. figure:: ../_graphs/type-family-asks.svg
   :align: center
   :alt: The askers: screens.c and styles.c, plus the wheel, the hub ring and the weekday tables, point at the five face groups with their ask counts; a dashed knob node rides on screens.c.

   Read left to right. Each arrow runs from an asker to a face group
   and carries its ask count. Blue boxes are the two asker files,
   violet and amber boxes are the tables inside ``screens.c`` that
   drive the asks, and the dashed node is the code that asks nothing.

A repo-wide grep for ``&ui_font_`` finds exactly two files:
``screens.c`` (46 references) and ``styles.c`` (4). The knob's and
main's sources ask for nothing directly; they go through
``screens.c``. Asks per face:

- bold96: 12 (11+1);
- 48-numbers: 7 (6+1);
- 48-SSID: 3 (the Wi-Fi roller MAIN and SELECTED parts,
  ``screens.c``, and the placeholder);
- 32-SSID: 15 (the wheel's password label, the 26+26 sector letters
  "both 32 px (the SSID font)" ``screens.c``, the Wi-Fi text rows and
  the display caption);
- 32-range: 2 (the ``screens.c`` range summary and the alarm-row
  weekday prefix);
- solid: 6 (5 ring entries and the style installer);
- regular: 5 (3 ring entries, the weight-routing comparison
  ``screens.c`` and 1 style installer).

The two installers in ``styles.c`` (``add_style_label_icon_regular``
and ``_solid``) set the font on the icon style. The hub ring
(``screens.c``) has eight unconditional entries:

- regular: the clock (it opens settings-time on every board), alarm,
  and the light-sleep moon;
- solid: the deep-sleep moon ("Moon weight distinguishes the two sleep
  screens"), wifi, globe, speaker and rotate.

The xmark
U+F057 exit button, the stopwatch U+F2F2 and the sleep screens'
power-off U+F011 kill switch also come from the solid face (two more
style-installer asks, no new ``&ui_font_`` reference).

The rules the graph encodes:

- **One name per face, three bakes.** All 21 files share the seven
  symbol names, and ``fonts.h`` declares each one exactly once. The
  CMake comment promises identical symbols so that "``fonts.h`` and
  every consumer are unchanged". That promise is the contract of the
  seam, and the ladder's parsers assert it. A face that appears in
  only one tier, or a name that differs between tiers, fails the
  figure.
- **Each face carries exactly what the firmware can ask for.** The two
  SSID faces cover the whole printable range 32-126 (95 glyphs each),
  because an SSID is arbitrary. The weekday face
  (``montserrat_regular_32_range``) is a hand-picked set of 12
  codepoints, ``- F M S T W a e h o r u``. That is exactly the
  alphabet of the two weekday tables (``s_day_abbr``
  ``actions.c``, ``ALARM_DAY_ABBR`` ``screens.c``), which
  spell "Mo", "Mo-Fr" and "Fr-Mo". The wheel's four registers
  (``s_wheel_sets``, ``screens.c``) stay inside the SSID
  face's 95 glyphs by construction.
- **The icons are per tier, and one face shows the whole ring.** The
  hub ring (``screens.c``) has eight entries on every board. The first
  is the clock U+F017, which opens settings-time. To match, the regular
  icon face carries the same 3 codepoints (alarm, moon, clock) in all
  three tiers.
- **Moon weight tells the two sleep screens apart.** In the ring's
  words, "Moon weight distinguishes the two sleep screens": regular
  for light sleep, solid for deep sleep. The solid face's stopwatch
  define keeps a note about a missing codepoint: *"was U+F9F2,
  absent -> a box"* (``screens.c``).
- **The wheel is a font consumer like any other.** The round
  keyboard's 26+26 sector letters and its password preview draw on
  the 32 px SSID face. The code says so: "both 32 px (the SSID font)"
  (``screens.c``). The face is named for Wi-Fi and also paints
  the wheel's alphabet.
- **Provenance lives in the file.** All 21 files carry an
  ``lv_font_conv`` header with Size, Bpp and Opts, and every bake is
  ``--bpp 4 --no-compress``. The four source faces live under
  ``assets/fonts/``; the Fontawesome shelf there holds six more
  siblings that no tier bakes.

The picture leaves three things out:

- the raster cost per panel (glyph counts, bitmap bytes): :ref:`the
  glyph ladder <glyph-ladder-perf>`;
- the binary budget the tiers fit into: :doc:`the binary page
  <../verification/binary>`;
- the per-panel font statements, which the board pages keep in sync
  with the files: :doc:`S3 <../devices/s3>`, :doc:`P4
  <../devices/p4>`, :doc:`knob <../devices/knob>`.

.. _input-chain-ui:

How the finger and the dial reach the widget
--------------------------------------------

Touch and dial input reach LVGL by two routes with opposite ownership.
The navigation graph says where a tap lands; this section says how it
gets there.

On the clocks, the BSP creates the one real ``LV_INDEV_TYPE_POINTER``
device (CST9217 on the S3, GT911 on the P4). Three guarded listeners
share that single indev:

- the idle/touch door, :c:func:`indev_read_cb` in ``clock_idle.c``
  (its wake side is in :doc:`the wake-doors sketch
  <../implementation/clock-sleep>`);
- the 2 s orientation press,
  :c:func:`action_register_orientation_touch` in ``actions.c``
  (pipeline in ``tilt-pipeline.d2``);
- the alarm touch dismiss, :c:func:`action_register_alarm_touch`.

On the knob, the app owns both read paths itself: a polled CST816S and
the EC1 dial, as two FreeRTOS tasks.

One read clock drives every pointer device: LVGL's indev read timer at
``LV_DEF_REFR_PERIOD`` = 33 ms on all three boards
(``managed_components/lvgl__lvgl/src/indev/lv_indev.c``). The
S3's CST9217 has a real INT line (GPIO 11), so the adapter runs in IRQ
mode. The ISR only signals a semaphore, though, and reads still wait
for the 33 ms timer. The P4's GT911 has INT = NC and is polled. The
pins are in the wiring sketches.

All the listeners and CLICKED handlers run in the LVGL task, because
indev events land in ``lv_timer_handler``, so none of them needs
atomics. The demo is the one input that does not come from a finger.
Its second POINTER indev (``demo.c``, ``vt_read_cb``) injects a press
of 90 ms and a release of 60 ms, ``TAP_TOTAL_MS`` 150. That is under
the 400 ms long-press gate, so LVGL reports SHORT_CLICKED: a real
hit-tested tap while the BSP indev stays live for the human. The demo
creates this indev after the three registrations bound to the first
indev, so it never takes their target (:doc:`demo mode
<../verification/demo-mode>`).

The overview below shows the two families and the demo landing on one
shared hit-test. Each family box opens into its own sketch after it.

.. figure:: ../_graphs/input-chain.svg
   :align: center
   :alt: The input chain: the clocks box (one BSP indev, three guarded listeners) and the knob box (own touch and dial tasks) both land on the shared hit-test, and the dashed demo second indev joins it.

   Read left to right: each input family feeds the shared LVGL
   hit-test on the right. Blue is the clocks' BSP path, amber the
   knob's own tasks, and the dashed amber box the demo's injected
   taps.

The clocks sketch follows one chain for both the S3 and the P4.
``app_main`` calls ``bsp_display_start()`` (S3) or
``bsp_display_start_with_config()`` (P4; XC BSP 3.0.1, target-gated in
``main/idf_component.yml``), and ``bsp_display_unlock`` follows the
registrations.

.. figure:: ../_graphs/input-chain-clocks.svg
   :align: center
   :alt: The clocks opened: app_main boots the S3 CST9217 and P4 GT911 device paths into the one 33 ms read timer, which fans out to the idle, 2 s press and alarm listeners.

   Read top to bottom: boot, then one device box per board, the shared
   33 ms read timer, and the three listeners it feeds. Each listener
   box names its guard.

The device paths in the sketch:

- **S3:** ``bsp_display_indev_init`` (the BSP) → ``bsp_touch_new`` →
  ``esp_lcd_touch_new_i2c_cst9217`` →
  ``bsp_lv_adapter_register_touch``. The CST9217 sits on the shared
  I2C with INT = GPIO 11 and RST = GPIO 40 (BSP header), and the
  default config's mirror_x/mirror_y apply (the BSP). INT is not NC,
  so the adapter runs in IRQ mode, but the ISR only signals a
  semaphore and reads still wait for the timer.
- **P4:** a GT911 over I2C, polled. RST and INT are NC on the 4C, so
  the adapter's IRQ mode stays off (pins in
  ``docs/_graphs/p4-wiring.d2``).

The three listeners:

- ``clock_idle_init`` registers ``indev_read_cb`` on PRESSED and
  PRESSING (``clock_idle.c``). A PRESSED always resets the idle timer,
  and only while IDLE does it call ``clock_trigger_idle_wake`` (that
  one-way door is ``docs/_graphs/wake-doors.d2``).
- ``action_register_orientation_touch`` (``actions.c``) listens on
  PRESSED and RELEASED. A press of at least ``ORI_RESYNC_PRESS_MS``
  (2000 ms) sets ``s_ori_resync_req``, which takes effect only while
  the pose is stable and on-axis (pipeline:
  ``docs/_graphs/tilt-pipeline.d2``).
- ``action_register_alarm_touch`` (``actions.c``) listens on PRESSED.
  When ``g_alarm_active && !clock_is_idle()`` holds, it calls
  ``action_wake_screen`` to dismiss the ring; this is the awake bypass
  of the idle door (same sketch).

The knob sketch shows every pin, cadence and detail the knob box of
the overview hides. The two inputs, touch and dial, enter at the top.

.. figure:: ../_graphs/input-chain-knob.svg
   :align: center
   :alt: The knob opened: the polled CST816S and the pulse-pair dial feed the app's own POINTER indev, the tick-safe floor and the dial task, which lead to root-CLICKED commits, dim steps and hit-tests through the shared reentrant lock.

   Read top to bottom from the two inputs. Amber boxes are the knob's
   own rules (the tick-safe floor, the home-screen dim, the reentrant
   lock); dashed arrows are side paths, solid blue arrows reach the
   hit-test.

**Touch.** Touch is a ``CST816S`` at 0x15 (SDA 11, SCL 12, INT 9,
RST 10). The driver pulses a hard reset, writes normal mode once, then
polls 7 bytes from reg 0: the contact count at [2], and x/y joined
from nibbles (``knob_board_touch.c``). The INT line is wired but
polled anyway, in vendor style. Our own ``touch_read_cb``
(``main/main_knob.c``) feeds an ``lv_indev_create`` POINTER device.
This is the one difference from the clocks: the app supplies the read
callback. Every press also calls ``power_notify_activity`` (K7e:
touch is activity), and the ok/err heartbeat probe tells a dead chip
from a silent panel and from a live one.

**Dial.** The dial is EC1, A = GPIO 8 and B = GPIO 7, with 10K
pull-ups. It is not quadrature but an up/down pulse pair: one channel
pulses per detent, and which channel pulses gives the direction (bench
and vendor, 2026-11-08). ``enc_task`` (``knob_board_encoder.c``) polls
every 3 ms in the shape of the vendor ``process_knob_channel``. LOW
samples only re-arm, the detent fires on the debounced rise (2 ticks),
and the count moves under ``portMUX``.

**The tick-safe floor** (the amber footnote). At the knob's 100 Hz
systick, ``pdMS_TO_TICKS(3)`` is 0, and ``vTaskDelay(0)`` does not
yield. Without the floor the priority-5 poller busy-spins and starves
IDLE0, and the task watchdog aborts the boot. The bench saw this on
2026-11-11: "CPU 0: knob_enc" died at t ≈ 6.4 s. The floor is one
tick, 10 ms; detents are at least 30 ms apart anyway.

**The dial task.** ``dial_task`` runs every 20 ms (``knob_dial.c``)
and consumes the count one detent at a time. Off home, it reports
activity before it takes the lock, so a contended dial never delays
the un-dim. It then calls ``knob_ui_lvgl_lock`` →
``screens_dial_step`` → unlock. On home the dial sets brightness and
is not input: ±5 % steps through ``moon_ui_panel_brightness_set``,
floored at the ladder's own dim rung, ``DIAL_DIM_MIN_PCT`` from
``CONFIG_POWER_DIM_DUTY`` 64 = 25 % (:commit:`47c5e8b0`).

**Tap-to-commit.** A background CLICKED lands on the screen root
(LVGL's no-target fallback) and calls ``screens_dial_commit``
(``knob_dial.c``), already inside the LVGL task's lock.
``knob_dial_start`` re-adds CLICKABLE to every settings root, on the
knob only, because LVGL 9 needs CLICKABLE before a press can target an
object at all. The moon roots are excluded; their tap opens the hub.

**The reentrant lock** (``knob_ui.c``) tracks holder and depth, and a
take by the same task bumps the depth. A FreeRTOS mutex cannot be
taken again by its owner, so a plain take deadlocks on the first tap,
when a CLICKED handler takes the lock again (loadScreen → seam). The
dial task and the indev path meet at exactly this wrapper.

The rules the graph encodes:

- **On the clocks, one indev carries three guarded listeners.** Every
  ``lv_indev_add_event_cb`` binds through ``lv_indev_get_next(NULL)``
  to the BSP's indev. The listeners differ in their guard, not in
  their event. The idle listener wakes only from IDLE (a tap while
  awake only resets the timer). The press listener acts only after
  ``ORI_RESYNC_PRESS_MS`` 2000 and on a stable on-axis pose. The
  dismiss listener acts only while ``g_alarm_active &&
  !clock_is_idle()``.
- **The dial is a pulse pair, not a quadrature wheel.** A = GPIO 8,
  B = GPIO 7. Every detent pulses exactly one channel, and the channel
  that pulsed is the direction. The vendor ``process_knob_channel``
  shape (LOW re-arms, the debounced rise counts) lives in
  ``knob_board_encoder.c``. Reading the A edges as quadrature causes
  the documented "the dial only moves one way" family of bugs.
- **On home the dial sets brightness and is never input.** On the
  modem-sleep screen a detent turns the backlight by ±5 %. The floor
  is the ladder's own dim rung (``CONFIG_POWER_DIM_DUTY`` 64 → 25 %). It
  does not count as ladder activity; only brightening a dark panel
  counts as wake intent (:commit:`47c5e8b0`). Off home, the same
  detent steps the edit cursor under the LVGL lock. Activity is
  reported before the lock is taken, so a contended dial never delays
  the un-dim.
- **The dial task and the indev path meet at the reentrant lock.**
  ``knob_ui_lvgl_lock`` (``knob_ui.c``) is a wrapper that tracks
  holder and depth. A take by the same task bumps the depth. A
  FreeRTOS mutex is not recursively takable. With a plain take, the
  first tap deadlocks when its CLICKED handler takes the lock again
  through ``loadScreen`` → seam (bench 2026-11-10). The dial
  semantics continue in :ref:`dial-semantics-knob
  <dial-semantics-knob>`.
- **Tap-to-commit is the no-target fallback.** A background press with
  no clickable widget under it resolves to the screen root, where
  ``screens_dial_commit`` listens. The settings creators clear
  CLICKABLE on the root, so ``knob_dial_start`` restores it on the
  knob only: LVGL 9 needs CLICKABLE before a press can target an
  object at all. The moon roots stay out, because their tap opens the
  hub (:c:func:`event_handler_cb_home_tap` in ``screens.c``). That
  handler is awake-only, so the wake tap never opens the hub.

The response ladder on :doc:`the performance page
<../verification/performance>` plots the timing of this chain. It
shows how soon each path lands a visible change, and how the knob's
dedicated encoder path alone beats the shared 33 ms read timer.

The round keyboard builds a different machine on top of these reads:
an exact-box hit-test, a sticky-sector reveal and commit only on
release. :doc:`The round keyboard <../keyboard>` draws it.

.. _menu-geometry:

Menu geometry, computed per variant
-----------------------------------

The menu screens that have real geometry beyond the ring are computed
per panel, with the same arithmetic the device uses. They are the
wheel keyboard, the alarm-rules triangle, the alarm-time day band and
the six roller screens (settings-time, pomodoro, the single-roller
family and the Wi-Fi scan list). Like the hub ring (:doc:`settings-hub
<settings-hub>`), their layout is not hand-placed. It is pure
``UI_PX()`` arithmetic in :csrc:`components/ui/screens.c`.

The figures below compute every element position for each family
panel the way the device does. They use the same integer division and
the code's own radii, box sizes and ``lv_obj_align`` offsets:

- the wheel's WHEEL_* defines and design comment;
- the alarm-rules screen's ``UI_PX(30)``/``UI_PX(130)`` align offsets
  and its 96/148/74 FA icon tiers;
- the band's ALARM_TIME_* defines and ``ALARM_DAY_ANG(d) = 181 + 30d``;
- the rollers' create-call arguments.

All angles are LVGL angles: 0 = right, 90 = down. The generators are
``docs/tools/gen_menu_geom.py`` and ``gen_roller_screens.py``. The
companion generators are ``gen_hub_ring.py`` for the hub ring,
``gen_disk_geom.py`` for the dial disk and ``gen_home_screens.py`` for
the home family.

The first figure computes the three screens with radial geometry: the
wheel keyboard, the alarm-rules triangle and the alarm-time day band.
Compare one row across the columns to see the same ``UI_PX``
arithmetic land on each panel.

.. figure:: ../_static/figs/menu_geom.png
   :alt: The wheel keyboard, the alarm-rules triangle and the alarm-time band, each drawn on the S3, P4 and knob panels from the code's own arithmetic.
   :figclass: align-center

   Rows: the wheel keyboard (top), the alarm-rules screen (middle) and
   the alarm-time day band (bottom). Columns: the S3 466, P4 720 and
   knob 360 panels, with radii in ``UI_PX`` of the code constant. The
   dashed box is the shared sub-screen exit button.

**Top row, the** :doc:`wheel keyboard <settings-wifi-password>`:

- press band r 140..panel/2;
- at-rest letters r 168, reveal row r 209;
- sector hairlines r 150..226;
- register track LVGL 150..390 at r 84..144;
- commit/discard wedges at r 114;
- centre box r ~55.

**Middle row, the** :doc:`alarm-rules screen <settings-alarm>`. The
master deactivate-all alarm glyph sits at (0, −30), the pomodoro and
real-alarm entries at (±130, +130) and the church bell above the
stopwatch at (−130, −130). The left solid stopwatch opens pomodoro,
the right regular alarm clock opens alarm-time, and the solid bell
toggles the hourly church-bell rule in place (no sub-screen). The
disks are the tier's FA icon face (96/148/74 px, the same ink
gen_hub_ring.py draws).

**Bottom row, the** :doc:`alarm-time day band <settings-alarm-time>`.
It is a pad-0 band whose outer ink edge is the panel half itself. The
width-10 stroke is inked inward, 224..233 at 466, so it touches the
round rim, unlike the pad-inset home seconds arc at outer 223. The
seven 34 px day handles are centred at r 218, and the dark track and
indicator run 181..1 through the 360/0 wrap (sample shown: Mon–Fri).
The screen's own content has three parts: the two 140×110 time
rollers at the home clock's glyph centres (−80/+70, −23), the "Mo–Fr"
range summary at y −100, and the shared sub-screen exit button.
``settings_create_exit_button`` floors the ``UI_PX(90)`` call at
``UI_PX(96)``, BOTTOM_MID −34. That puts the top edge at y 336 and
leaves the x 185..281 / y 336..432 free band of the code comment. The
S3 column carries the 1:1 numbers; P4 and knob scale every radius
through ``UI_PX``.

The second figure covers the roller family. The settings rollers show
one visible row, because the roller is the value display; the Wi-Fi
roller is the exception.

.. figure:: ../_static/figs/roller_screens.png
   :alt: Settings-time, pomodoro, the single-roller family and the Wi-Fi scan list, each drawn on the S3, P4 and knob panels from the code's own arithmetic.
   :figclass: align-center

   Rows, top to bottom: settings-time, pomodoro, the single-roller
   family and the Wi-Fi scan list. Columns: the S3, P4 and knob
   panels. Boxes are the roller boxes at their computed size, the
   amber frame is the Wi-Fi cursor row, and dashed grey outlines are
   the Wi-Fi placeholder and the shared exit button.

The rows in detail:

- :doc:`settings-time <settings-time>`: the time row (two 140×110
  boxes, 96 px font) sits at ±75/−30 with the `:` at centre. The date
  row (three 60×70 boxes, 48 px font) sits at ±75/0 with the dots at
  ±37, and the caption at y −110.
- :doc:`pomodoro <settings-pomodoro>`: the twin rollers sit at the
  home clock's glyph centres (−80/+70, −23, the same pattern as the
  alarm-time screen above), and the caption at y −100.
- The single-roller family: :doc:`light-sleep <settings-light-sleep>`
  and :doc:`deep-sleep <settings-deep-sleep>` at 210, :doc:`timezone
  <settings-tz>` at 380, and :doc:`alarm sound
  <settings-alarm-sound>` at 260 plus the 100×100 preview button at
  +150. All three are drawn true-centred at once to compare widths;
  each device screen shows only its own roller.
- The :doc:`Wi-Fi scan list <settings-wifi>`, the family's only
  NORMAL-mode roller (asked for by the knob in :commit:`47c5e8b0`,
  family-wide in :commit:`368d49aa`). It is 430 wide (knob 300) at
  (0, +18) and shows three rows. The knob shows four, which is why it
  needed this roller at 360 px. The height is lv_roller.c's ``rows ×
  line-height`` of the tier's SSID face (51/77/39 → 153/231/156).
  Entries are centred and truncated to 14 chars plus a '+', with the
  " −54DBM" tail. The cursor is the SELECTED white entry (amber frame,
  no box). The dashed SCANNING / NO APS FOUND label shares the exact
  band and is the roller's only co-occupant; the two toggle. A NORMAL
  roller with one option pins its single row to the window top, which
  read as "not centred", and the centred placeholder fixes that. The
  wifi glyph sits at y −150 and the NETWORKS title (32 px face) at y
  −84.

The exit button is ``UI_PX(90)``, floored by
``settings_create_exit_button`` to the 96 px box, BOTTOM_MID −34. It
is the shared sub-screen furniture on every one of these screens.

The third figure draws the home family: the five moon screens × the
three variants, from the builders' own object sets
(``create_screen_*`` in ``components/ui/screens.c``; generator
``docs/tools/gen_home_screens.py``).

.. figure:: ../_static/figs/home_screens.png
   :alt: The five moon screens drawn on the three panels: object sets, clock cells, seconds-arc band and glyph anchors.
   :figclass: align-center

   Rows: the five moon screens. Columns: the S3, P4 and knob panels.
   The blue disk is the moon, the grey band the seconds arc, the
   solid cells the clock widget with its dotted alarm row, and the
   amber dashed boxes the indicator labels.

The rows, top to bottom:

- :doc:`modem-sleep <modem-sleep>`: the moon disk, the shared clock
  widget and the seconds arc. The arc is a gray band inked inward
  from get_center's outer edge, 212..223 / 334..345 / 162..173 (the
  :doc:`disk-geometry <modem-sleep>` family).
- :doc:`wifi <wifi>`: the moon disk, the shared clock widget and the
  wifi connection glyph (solid FA face). The screen has no seconds
  arc.
- :doc:`light-sleep <light-sleep>`: moon and clock at the
  container's ``UI_CLOCK_ALPHA_PCT`` 20 % over the 0x51-dimmed
  panel, with no arc and no glyph. On the knob the frame is the
  ladder's last-lit one; the real backlight dim follows it.
- :doc:`deep-sleep <deep-sleep>`: moon and sleep glyph. The clock
  container carries ``LV_OBJ_FLAG_HIDDEN`` (``actions.c``) and the
  backlight is off. On the knob the frame is retained in panel RAM
  as the ladder's last-lit one; the real deep sleep follows it.
- :doc:`alarm <alarm>`: the clock and the alarm glyph in the
  regular weight, with no moon.

The clock widget (layout contract 2) has byte-identical absolute
geometry on all five screens; the boxes come from one
``--clockprobe`` run. The S3 cells are 136/30/136 at x 72/218/258 in
the 322×71 row, with the dotted 322×34 alarm row under it. The P4
cells are 210/46/210 in 488×108, and the knob cells 105/23/105 in
253×55. These are the ``UI_PX``-scaled ``lv_obj`` cells with the
theme card's pad-row gap of 10/11/10. The amber dashed boxes are the
indicator labels, anchored top-left at (``UI_PX(185)``,
``UI_PX(320)``) and sized ``LV_SIZE_CONTENT``, which is the tier's
FA icon face 96/148/74.

.. toctree::
   :maxdepth: 2

   modem-sleep
   wifi
   light-sleep
   deep-sleep
   alarm
   settings-hub
   settings-alarm
   settings-pomodoro
   settings-alarm-time
   settings-light-sleep
   settings-deep-sleep
   settings-wifi
   settings-wifi-password
   settings-time
   settings-tz
   settings-alarm-sound
   settings-display
   settings-alarm-auto
   settings-church-bell
