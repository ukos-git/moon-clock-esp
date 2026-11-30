workspace "moon-clock" "A physically correct moon-phase clock: one portable C core, three boards, verified on the host." {

    model {

        owner = person "The owner" "Runs the clock on the desk: reads the phase, sets the alarm by touch or dial."

        moonClock = softwareSystem "Moon phase clock" "A round desk clock that renders the real Moon from NASA albedo and DEM data. Three boards (S3 AMOLED 466, P4 4C 720, knob 360) built from one source tree." {

            firmware = container "Device firmware" "The ESP-IDF 5.5.1 + LVGL 9.6 app. One tree, three builds (S3 / P4 / knob); the moon core compiles unchanged into the host simulator too." "ESP-IDF, FreeRTOS, LVGL" {

                main = component "main / app_main" "BSP bring-up, Wi-Fi boot, clock init, the static moon bake, deep-sleep entry." "C++ / C"
                clock = component "clock" "Minute display, SNTP sync, idle/sleep state, the alarm scheduler, timezone, settings." "C"
                wifi = component "wifi" "wifi_manager + scan; syncs the time over Wi-Fi, then the radio is off." "C"
                ui = component "ui" "The screens, navigation + wake/sleep flow, and the moon pipeline (bake, orbit, the atomic panel write)." "C, LVGL"
                moon = component "moon (portable core)" "The dependency-free C core: ephemeris, bake, relief, rotation, the colour table, assets. It calls nothing." "C"
                board = component "board (shim)" "The board shim: display / panel / touch / IMU / RTC. The S3 and P4 become one API; the knob seam sits beside it." "C"
                bsp = component "Vendored BSPs" "The vendor panel drivers: S3 CO5300 QSPI, P4 JD9365 MIPI-DSI, knob SH8601. Public API only." "vendored"

                main -> clock
                main -> wifi
                main -> ui
                ui -> moon "bakes and publishes frames"
                clock -> board
                wifi -> board
                ui -> board "panel writes through the shim"
                board -> bsp
            }

            gate = container "Image gate" "check_gate.py: renders the device's own C moon code on the host and grades it against NASA (MAE limits, per board)." "Python"
            hostSim = container "Host simulator" "moon_sim + uisim: the same portable C core (and, for uisim, the real screen code) compiled for the PC. The source of every docs screenshot." "C, CMake, LVGL"
            docSite = container "Docs site" "The Sphinx/furo site: the moonmedia builder regenerates every figure and screenshot from the live sources." "Sphinx, Python, Graphviz"
            housing = container "Housing pipeline" "The pure-bpy Blender builder of the 3D-printed universal housing (one chassis + four seats), with the two STL audits as the gate." "Blender (bpy), Python"

            bake = container "Asset bake" "The Python moon.assets CLI and the build end that referees it: one LROC albedo + LOLA DEM dataset baked to a per-board texture blob, checked by the three FATAL_ERROR guards, flashed to the moon_assets partition; the image gate grades the same bytes." "Python, CMake" {
                albedo = component "LROC albedo" "16-bit equirectangular albedo TIFF, loaded via tifffile. One dataset, all three boards." "data"
                dem = component "LOLA DEM" "The lunar displacement map; int8 after quantisation. Per-board bake resolution differs." "data"
                consts = component "moon/constants.py" "The single source of the widths and the DEM quantisation range; generates the tracked moon_consts.h." "Python"
                cli = component "python -m moon.assets" "The bake CLI (--target s3 p4 knob). Emits the gitignored out/&lt;target&gt;/ tree." "Python"
                hdr = component "moon_consts.h (tracked)" "Generated from constants.py and tracked in the tree; the firmware compiles it." "C header"
                blob = component "moon_assets.bin" "The flashed blob: albedo u8 at offset 0 (864 S3/knob, 2048 P4) then the int8 DEM." "binary"
                manifest = component "manifest" "alb_w, combined_bytes, DEM geometry: the guard's input and its witness." "JSON"
                genc = component "moon_assets_gen.c" "The compiled-in fallback texture; a moonmedia staleness input." "C"
                kconf = component "Kconfig MOON_ALBEDO_W" "The per-board albedo width the build carries: 864 S3/knob, 2048 P4 (the default … if BOARD_P4 pattern)." "Kconfig"
                guards = component "Configure guards" "The root CMakeLists' three FATAL_ERRORs, run by all three boards: the width is even; the manifest's alb_w equals it; combined_bytes fits the moon_assets partition row." "CMake"
                partition = component "moon_assets partition" "idf.py flash lands the blob with esptool_py_flash_to_partition; a missing blob is a WARNING only — the app boots without the moon." "esptool"

                albedo -> cli
                dem -> cli
                consts -> cli "widths + quantisation"
                consts -> hdr "generates (tracked)"
                cli -> blob
                cli -> manifest
                cli -> genc
                kconf -> guards "the width"
                manifest -> guards "alb_w + combined_bytes"
                guards -> partition "pass: flash the row"
                partition -> gate "the gate grades the same bytes (exit 2 on a stale sim)"
            }
        }

        nasa = softwareSystem "NASA lunar dataset" "The SVS 4720 kit + 36 SVS 5415 gate/quarter frames and mooninfo_2025.json. Committed via LFS, sha256-pinned, static, public domain." {
            tags "External"
        }
        ntp = softwareSystem "NTP time service" "The time source the clock syncs against over Wi-Fi, then stops using." {
            tags "External"
        }

        owner -> moonClock "Reads the phase; sets the alarm (touch / dial)"
        moonClock -> ntp "Syncs the time over Wi-Fi, then the radio is off"
        nasa -> bake "LROC albedo + LOLA DEM (one dataset, pinned)"
        nasa -> gate "SVS 5415 reference frames (the ground truth)"
        bake -> firmware "Per-board moon_assets blob + tracked moon_consts.h"
        bake -> gate "The per-board textures the gate grades"
        hostSim -> firmware "Compiles the device's own moon core + screen code (uisim)"
        gate -> hostSim "Drives the sim per board and scores the MAE"
        hostSim -> docSite "The uisim screenshots behind every screen"
        docSite -> housing "Embeds the housing renders"
    }

    views {

        systemContext moonClock "syscontext" "System context: who uses the clock and what is external to it." {
            include *
            autoLayout
        }

        container moonClock "containers" "Containers: one source tree, six deployables and the external data and time." {
            include *
            autoLayout
        }

        component firmware "firmware-components" "Component: the device firmware layer stack — each layer calls only the layers below it. The knob is the third build of the same tree (-D KNOB_BOARD=ON): its knob_* sibling components answer the board-coupled REQUIREs while the shared clock, wifi, moon and ui compile unchanged." {
            include *
            autoLayout
        }

        component bake "build-verification" "Component: the build and verification chain. One dataset and one constants source flow through the CLI into the tracked header and the three outputs; the Kconfig width and the manifest are refuted by the three FATAL_ERROR guards before the partition is flashed; the host image gate grades the same bytes the device boots." {
            include *
            autoLayout
        }
    }
}
