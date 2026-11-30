/* QMI8658 6-axis IMU (on-board, shared BSP I2C bus).
 *
 * Minimal gravity reader for the moon phase UI's tilt-driven
 * "ball-in-hand" rotation (components/ui/moon_ui.c): the screen-plane
 * roll of the device from the accelerometer's gravity vector,
 * EMA-smoothed, plus the raw calibrated 3-axis gravity vector for
 * motion detection (idle timer / wake). No gyro, no FIFO. One 6-byte
 * burst read per call at the UI tick rate (<= 20 Hz on a 50 ms tick).
 *
 * One interrupt: the QMI8658C's own Wake-on-Motion (WoM) mode (the
 * imu_wom_* functions below) drives the dark-sleep tilt wake on the
 * INT2 line (GPIO21, the direct wire). The ISR only sets a flag; the
 * event is consumed in task context (imu_wom_event_take), which reads
 * STATUS1 and clears it. No I2C in the ISR.
 *
 * Bus: the shared BSP I2C master (bsp_i2c_get_handle()). The board also
 * has the PCF85063A RTC @0x51, TCA9554 @0x20 and the CST9217 touch @0x15;
 * the QMI8658 sits at 0x6A (SAD low; 0x6B is probed as a fallback), so
 * there is no address conflict.
 */
#ifndef IMU_H
#define IMU_H

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Find + verify the QMI8658 (WHO_AM_I @0x00 == 0x05), soft-reset it,
 * enable the accelerometer and calibrate "1 g" to the at-rest sample
 * magnitude, logging the calibrated axis vector. Soft-fails (the moon
 * stays static; no tilt input) when the chip is absent. */
esp_err_t imu_init(void);

/* True once init verified the chip. */
bool imu_is_ready(void);

/* Calibrated 3-axis gravity vector in units of g (|g| ~ 1 at rest),
 * screen coordinates (x right, y down, z toward the viewer). RAW -- no
 * EMA smoothing -- so the angle between two calls reflects actual motion
 * since the last sample (use for tilt activity / wake detection). Reads
 * the 6 accelerometer bytes (0x35..0x3A); returns false on I2C error or
 * an implausible |g| (< 0.5 g / > 1.5 g). */
bool imu_read_gravity(float g[3]);

/* Screen-plane gravity angle in radians (atan2(gy, gx) in screen coords,
 * x right, y down), EMA-smoothed with shortest-path wrap across the
 * +/-pi seam. Reads the 6 accelerometer bytes (0x35..0x3A); returns
 * false on I2C error or an implausible |g| (< 0.5 g / > 1.5 g). The
 * consumer applies its own orientation offset + sign (the board's IMU
 * mounting is not known at driver level). */
bool imu_read_roll(float *angle_rad);

/**
 * Enter the QMI8658C's Wake-on-Motion mode (datasheet Figure 10, no soft
 * reset): low-power 128 Hz accel, in-chip motion detection, no data
 * output. Each motion event toggles the INT2 line (GPIO21, CHANGE
 * interrupt); the host does zero I2C until an event. On first call the
 * GPIO + ISR are set up once. Idempotent while already armed.
 *
 * @return ESP_OK when armed; ESP_FAIL on any failed I2C op or timed-out
 *         CTRL9 handshake, with the chip restored to normal 1000 Hz mode
 *         (the caller's 1 Hz poll stays the wake fallback);
 *         ESP_ERR_INVALID_STATE when the chip is not ready.
 */
esp_err_t imu_wom_arm(void);

/**
 * Leave Wake-on-Motion mode (datasheet section 9.6): clear the accel,
 * CAL1_L = 0, CTRL9 command, then reconfigure as after a reset (8 g @
 * 1000 Hz + accel enable). Idempotent: a no-op (ESP_OK) when not armed.
 *
 * @return ESP_OK, including the no-op; the chip is left in normal mode on
 *         the way out even when some restore op fails (the read fail-count
 *         recovery picks up a stuck chip).
 */
esp_err_t imu_wom_disarm(void);

/**
 * @return True while the chip is in WoM mode (accel registers hold frozen
 *         samples -- the 1 Hz monitor must not poll gravity while armed).
 */
bool imu_wom_active(void);

/**
 * Consume a pending WoM motion event: clears the ISR flag and reads
 * STATUS1 (which clears the WoM bit and resets the INT line to its
 * initial value).
 *
 * @return True on a real motion event; false when not armed, when no edge
 *         arrived, or when the STATUS1 bit was not set (spurious edge).
 */
bool imu_wom_event_take(void);

#ifdef __cplusplus
}
#endif

#endif /* IMU_H */
