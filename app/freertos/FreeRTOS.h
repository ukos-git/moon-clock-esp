/* Host stand-in for freertos/FreeRTOS.h (UI simulator only): the knob
 * board blocks in the shared sources include the RTOS headers for the
 * scan-yield; the sim needs only the tick type. */
#ifndef MOON_CLOCK_FREERTOS_H
#define MOON_CLOCK_FREERTOS_H

#include <stdint.h>

typedef uint32_t TickType_t;

#endif /* MOON_CLOCK_FREERTOS_H */
