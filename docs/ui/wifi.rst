The transient WiFi screen
=========================

.. brief:
   Reader: a firmware developer working on the network sync.
   They already know: C, LVGL basics, the airplane home screen.
   After this page they can: say what starts and ends this screen and where each step runs.
   Page type: reference.

The transient WiFi screen shows while the clock syncs its time over WiFi and NTP.
It carries the same moon image as the airplane screen, plus a connection indicator.
It has no seconds arc: the screen exists only while a sync runs, so a moon bake that lands meanwhile shows no progress bar (:doc:`the design history </project/history>`).
And it shows no time at all (user 2026-12-03): the sync window is exactly when the wall clock may be out of sync on the RTC-less boards (the knob and the P4 — the adopted last-known snapshot, or 1970), so the shared clock widget is reparented into the screen's hidden ``wifi_clock`` container and carries no digits on glass for the screen's life (the flag is per-screen by construction — the widget reparents out on every leave).
It drops back to the airplane screen when the sync completes.
On the 2026-12-01 bench a sync with a reachable network showed the screen for ~2.4 s on the S3, ~4.5 s on the P4 and ~1.1 s on the knob; a failed join gives up after ``WIFI_CONNECTION_TIMEOUT_MS`` (8 s).

How it behaves
--------------

Three things start a sync and show this screen:

- the hourly gate, at rest on the home screen (``CLOCK_NTP_SYNC_INTERVAL_HOURS``, checked at the top of a minute by ``action_update_clock_display``);
- the wake path, on the two clocks, when the RTC is due (a boot whose NTP succeeded skips it);
- the wheel keyboard's commit.

Leaving the settings hub starts no sync: it loads the home screen only.
A tap anywhere opens the settings hub, the same as on the airplane screen.

The knob reaches this screen through the hourly gate and the keyboard commit.
Its background SNTP join at boot (``boot_arm_task``) shows no screen.

Screenshots
-----------

The tabs below show the transient WiFi screen on each family
panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/wifi_s3.png
         :alt: The transient WiFi screen on the S3 panel, with numbered callouts on each element.
         :align: center

         S3, 466×466. The numbered badges match the Elements table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/wifi_p4.png
         :alt: The transient WiFi screen on the P4 panel, with numbered callouts on each element.
         :align: center

         P4, 720×720. The same ``UI_PX`` layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/wifi.png
         :alt: The transient WiFi screen on the knob's 360 px panel, without callouts.
         :align: center

         Knob, 360×360: the shared ``screens.c`` compiled under ``CONFIG_BOARD_KNOB``.
         The knob reaches it through the hourly gate or the keyboard commit, never through the background boot join.

Elements
--------

.. list-table::
   :header-rows: 1
   :widths: 4 24 44 28

   * - #
     - Element
     - Purpose
     - Code / option

   * - 1
     - Moon (shared image)
     - The same moon image object as the airplane screen. The switch between the two is one atomic flush, never a moon re-bake.
     - ``create_screen_wifi``

   * - 2
     - WiFi indicator
     - At (185, 320). Grey means still connecting, white means connected. The tick recolours it when ``wifi_manager_is_connected()`` flips (a state compare, not a style set on every tick). It is not clickable, so a tap on it still opens the settings hub.
     - ``tick_screen_wifi``, ``event_handler_cb_home_tap``; option ``CLOCK_NTP_TIMEOUT_MS`` (the sync's bound)

   * - 3
     - Tap anywhere
     - Opens the settings hub (same root handler as the airplane screen).
     - ``event_handler_cb_home_tap``

The screen also carries the ``wifi_clock`` container (the shared clock
widget's parent on this screen, layout contract 2) — it is hidden for
the screen's life, so the widget reparented into it at the switch
(``ui_clock_attach_to``) carries no digits on glass: no time is shown
while the sync runs.

Implementation notes
--------------------

This screen and the airplane screen share the one moon image.
The switch between them is therefore the atomic whole-panel flush with no fade, the both-moon case in :doc:`the display pipeline <../implementation/display>`.

The three figures below draw the whole lifecycle from the code: the three starters, what runs off the UI task, and the one poll that drops the screen.
The first is the outline: there is no menu entry, the three starters are the only way in, and one poll on the UI tick is the only exit.

.. figure:: ../_graphs/wifi-sync.svg
   :alt: The sync lifecycle as sealed boxes: three starters, the sync kickoff, the shown screen, the sync task, the tick poll and the return to the airplane screen.
   :align: center

   Read top to bottom: the starters, the guarded kickoff, the shown screen and the sync task, then the tick poll that returns to the airplane screen. Each box is sealed; the next two figures open it.

The hourly gate fires only at rest: at minute 0, not idle, not in demo mode, not connected, SNTP due per ``CLOCK_NTP_SYNC_INTERVAL_HOURS``, and on the airplane screen.
That keeps a sleeping clock from waking for a 30 s radio fetch and keeps a settings session from being pulled away.
The wake path runs on the wake task itself, and the keyboard commits credentials first.
All three enter the one guarded ``action_start_wifi_sync``.
It checks a re-entry guard, disables the idle ladder (so no sleep transition races the task's init), sets the panel dim to 100, holds display traffic before the radio starts, and starts the task (6144 B stack, priority 10).
The second figure opens the starters and shows them meeting at that one kickoff.

.. figure:: ../_graphs/wifi-sync-start.svg
   :alt: The three starters (hourly gate at rest, wake path when the RTC is due, keyboard commit), all entering the guarded sync kickoff.
   :align: center

   Read top to bottom: the three starters (hourly gate, wake path, keyboard commit) each run their own checks, then enter ``action_start_wifi_sync``.

The sync task first probes the heap (the leak watch), then initialises the WiFi manager, and runs SNTP only if it is due.
An NTP failure keeps the RTC (real-time clock) time and still returns to airplane mode.
Airplane mode runs inside the task because an associated station wakes the modem for DTIM beacons, and that receive traffic steals QSPI DMA completions on the S3 AMOLED.
The one exception is a deferred init that hits an in-flight scan: ``ESP_ERR_INVALID_STATE`` means the scan owns the radio.

The tick poll claims the done flag, with three exceptions:

- If the clock went to sleep after the handshake, the poll does not claim the flag; the next wake triggers it again.
- In demo mode the flag stays unclaimed for the demo's own SYNC phase.
- The return to airplane mode re-arms the idle ladder, unless the boot replay holds it (the P4's sync runs for about 30 s through the boot).

The third figure opens the sync task and the tick poll with these deferrals.

.. figure:: ../_graphs/wifi-sync-task.svg
   :alt: The sync task opened: SNTP with the RTC time kept on failure, airplane mode inside the task, the tick poll claiming the done flag, and the idle and demo deferrals.
   :align: center

   Read top to bottom: init, the optional SNTP step, airplane mode, then the tick poll that decides whether to leave the screen; the side branches are the idle and demo deferrals.

Where to go next
----------------

- :doc:`The getting-started page <../getting-started>`: where a new user first meets this screen. A fresh board whose blocking boot sync failed drops to the airplane screen, and the hub, roller and keyboard chain then re-runs this sync through the keyboard commit.
- :doc:`The wheel keyboard <settings-wifi-password>`: the commit that starts one of the three syncs.
- :doc:`The display pipeline <../implementation/display>`: how the switch to and from this screen reaches the panel.
