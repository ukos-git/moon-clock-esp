/* Host stand-in for sdkconfig.h (the Linux app only -- the firmware build
 * uses the generated ESP-IDF header). Shared sources that include it read
 * their CONFIG_ symbols through #ifndef fallbacks or -D defines on the
 * build.sh command line, so this header only has to EXIST: it resolves the
 * include and defines nothing. */
#ifndef MOON_CLOCK_APP_SDKCONFIG_H
#define MOON_CLOCK_APP_SDKCONFIG_H

#endif /* MOON_CLOCK_APP_SDKCONFIG_H */
