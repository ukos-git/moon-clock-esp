The alarm sound
===============

.. brief:
   Reader: a developer working on the alarm audio or its settings screen.
   They already know: C, the ES8311 codec module and the settings store.
   After this page they can: find the five loops, the preview path and the store key.
   Page type: reference.

The alarm sound screen is one roller over the five baked loops:
two-tone, beep, bell, arpeggio and church bell. They belong to the ES8311 codec
module (``ALARM_SOUND_COUNT`` = 5 in
:csrc:`components/ui/alarm_audio.h`). The screen itself has no board
gate. The fifth loop is also the sound the :doc:`alarm rules <settings-alarm>`
church-bell entry rings at every full hour, whatever the standing
selection is (``ALARM_SOUND_CHURCH_BELL``).

Releasing the roller applies and persists the selection, then plays a
preview. The speaker button replays the current choice without
touching the roller.

You reach the screen from the hub's speaker icon on all three boards.
The two clocks have the ES8311. The knob's roller still applies and
persists its choice, but its preview plays through the silent
``esp_codec_dev`` shim (see its figure below).

On the P4, the ``TEST_ALARM_RING_SEC`` hook proves this screen end to
end. It runs the codec's full cycle: open, stream, ramp, fade, close
and re-open.

The tabs below show the alarm sound screen on each family
panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-alarm-sound_s3.png
         :alt: The alarm sound screen on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The alarm sound screen on the S3, 466×466. The badges are the
         numbers in the element table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-alarm-sound_p4.png
         :alt: The alarm sound screen on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The alarm sound screen on the P4, 720×720: the same ``UI_PX``
         layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_alarm_sound.png
         :alt: The alarm sound screen on the knob panel (360 px).
         :align: center

         The alarm sound screen on the knob, 360×360. The shared
         ``screens.c`` is compiled under ``CONFIG_BOARD_KNOB``. The preview
         plays nothing here, because the knob's ``esp_codec_dev`` shim is
         silent.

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
     - Caption (ALARM SOUND)
     - The 32 px SSID font.
     - ``create_screen_settings_alarm_sound``

   * - 2
     - Sound roller (5 loops)
     - The five loop names in the 32 px SSID font, left of centre to make room for the preview button on the same line. The selected index is the sound id, with no string parsing.
     - ``event_handler_cb_settings_alarm_sound_commit`` → ``alarm_audio_select`` + ``alarm_audio_preview``. Option ``alarm_sound_id`` (the store), ``SETTINGS_ALARM_SOUND_DEFAULT`` (the seed).

   * - 3
     - Preview (speaker)
     - The solid speaker glyph (U+F028) in a transparent 100 px box (the anim-toggle pattern). Plays the currently selected loop once.
     - ``event_handler_cb_settings_alarm_sound_preview``

   * - 4
     - Exit → hub
     - The shared bottom-centre exit back to the hub.
     - ``settings_sub_screen_prepare``

Where to go next
----------------

- :doc:`The alarm screen <alarm>`: where the chosen loop plays when a rule fires.
- :doc:`The alarm rules <settings-alarm>`: the rules that ring this sound.
- :doc:`The S3 board <../devices/s3>`: the ES8311 codec and the speaker path.
