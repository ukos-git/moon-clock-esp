# Power posture (the idle ladder): idle dim -> deep sleep, woken by the
# board's INJECTED wake pads (the knob: EXT0 dial-A + EXT1 CST816S INT
# tap wake -- main_knob.c wires the pads, the touch-INT clear and the
# legacy backlight setter through the power_set_* calls). Device-neutral
# on purpose: no knob_board require here (another board injects its own
# pads and sinks). Talks to the clock for the pre-sleep epoch snapshot
# (a board without an RTC wakes and arms the static moon from NVS). On
# the shared-UI path it ALSO drives the family sleep screens (ui: the
# dim rung loads the light-sleep screen, the deep rung the deep-sleep
# screen as the last lit frame) -- hence the ui require (loadScreen /
# ui_tick / screens.h / moon_ui.h); the LVGL mutex is passed in from
# main (knob_ui already REQUIRES power, so requiring knob_ui back would
# cycle). Gated on KNOB_BOARD (promoted into the early pass by the root
# CMakeLists): the real deep-sleep + EXT0/EXT1/RTC-TIMER wake posture is
# knob hardware today; off the knob the component registers with no SRCS.
if(KNOB_BOARD)
idf_component_register(SRCS "power.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_hw_support clock ui)
else()
idf_component_register()
endif()
