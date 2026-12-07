/*
 * Copyright (c) 2024 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef INCLUDE_HUBBLE_PORT_SYS_H
#define INCLUDE_HUBBLE_PORT_SYS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum hubble_log_level {
	HUBBLE_LOG_DEBUG,
	HUBBLE_LOG_INFO,
	HUBBLE_LOG_WARNING,
	HUBBLE_LOG_ERROR,
	/* Number of log levels (internal use) */
	HUBBLE_LOG_COUNT,
};

#define HUBBLE_LOG(_level, ...)                                                \
	do {                                                                   \
		hubble_log((_level), __VA_ARGS__);                             \
	} while (0)

#ifndef CONFIG_HUBBLE_LOG_LEVEL_OFF
#define HUBBLE_LOG_DEBUG(...)   HUBBLE_LOG(HUBBLE_LOG_DEBUG, __VA_ARGS__)
#define HUBBLE_LOG_INFO(...)    HUBBLE_LOG(HUBBLE_LOG_INFO, __VA_ARGS__)
#define HUBBLE_LOG_WARNING(...) HUBBLE_LOG(HUBBLE_LOG_WARNING, __VA_ARGS__)
#define HUBBLE_LOG_ERROR(...)   HUBBLE_LOG(HUBBLE_LOG_ERROR, __VA_ARGS__)
#else
/* When the log level in Zephyr is set to OFF, don't include log statements for code size */
#define HUBBLE_LOG_DEBUG(...)
#define HUBBLE_LOG_INFO(...)
#define HUBBLE_LOG_WARNING(...)
#define HUBBLE_LOG_ERROR(...)
#endif

/**
 * @brief Hubble Network System Port APIs
 * @defgroup hubble_sys_port Hubble Network System Port APIs
 *
 * Platform services the SDK needs from the port or from the application.
 * @{
 */

/**
 * @brief Retrieve the target system uptime.
 *
 * This function returns the current uptime of the
 * target system. The uptime is measured in milliseconds since the
 * system was started.
 *
 * @return The current uptime of the target system in milliseconds.
 */
uint64_t hubble_uptime_get(void);

/**
 * @brief Retrieves the next sequence counter value.
 *
 * This function returns the sequence number used by the next BLE advertisement
 * or satellite packet. The sequence counter is a 10-bit value (0-1023) that
 * increments with each BLE advertisement and satellite packet and is used for:
 * - Key rotation and derivation
 * - Nonce generation for encryption
 * - BLE address generation
 * - Ensuring uniqueness of advertisements and packets
 *
 * The sequence counter automatically wraps around to 0 when it reaches the
 * maximum value (1023).
 *
 * @note This function can be overridden by the application with
 *       custom sequence counter logic by defining the symbol
 *       `CONFIG_HUBBLE_NETWORK_SEQUENCE_NONCE_CUSTOM`
 *
 * @note The default implementation keeps the counter in RAM and restarts at 0
 *       after a reset, so after a reboot the device can repeat sequence values
 *       it already used with the same time counter, and with them the
 *       encryption nonces. Applications should provide an implementation
 *       that persists the counter in non-volatile storage. See the
 *       "Persisting Counters Across Reboots" best-practices guide.
 *
 * @return The next sequence counter value (0-1023).
 */
uint16_t hubble_sequence_counter_get(void);

/**
 * @brief Logs a message with a specified log level.
 *
 * This function logs a formatted message to the logging system with the
 * specified log level. The message format and additional arguments
 * follow the same conventions as printf.
 *
 * @param level The log level of the message. This should be one of the
 *              values defined in the `hubble_log_level` enum.
 * @param format The format string for the log message. This follows the
 *               same syntax as the printf format string.
 * @param ... Additional arguments for the format string.
 *
 * @return Returns 0 indicating success. Non-zero value otherwise.
 */
int hubble_log(enum hubble_log_level level, const char *format, ...);

/**
 * @brief Initialize the internal lock.
 *
 * Performs any one-time setup required to use @ref hubble_lock (for example,
 * creating the underlying mutex on platforms that cannot statically initialize
 * one). Called by hubble_init() before any locking takes place.
 *
 * @return 0 on success, negative error code on failure.
 */
int hubble_lock_init(void);

/**
 * @brief Acquire the internal lock.
 *
 * Provides mutual exclusion for the SDK's shared mutable state.
 *
 * The locked region includes the call to hubble_sequence_counter_get(), which
 * may be application-provided and may block (for example, reading or persisting
 * the counter from flash). The implementation must therefore be a
 * blocking-capable mutex, NOT a non-blocking critical section such as scheduler
 * suspension or an interrupt-disabling spinlock. Calls may be nested by the
 * same execution context, so the mutex must be recursive. Initialized by
 * @ref hubble_lock_init.
 */
void hubble_lock(void);

/**
 * @brief Release the internal lock.
 *
 * Releases a lock previously acquired with @ref hubble_lock.
 */
void hubble_unlock(void);

#ifdef CONFIG_HUBBLE_SAT_NETWORK
/**
 * @brief Fill a buffer with random bytes.
 *
 * This function fills the provided buffer with random data using the
 * random number generator provided by the target platform. It does not
 * need to be a cryptographically secure random number generator (CSPRNG).
 *
 * @note This function is only required when the satellite module is enabled
 *       (`CONFIG_HUBBLE_SAT_NETWORK`). It is not used by the BLE-only
 *       path and does not need to be implemented if only BLE functionality
 *       is needed.
 *
 * @param buffer Pointer to the buffer to fill with random bytes.
 * @param len    Number of random bytes to generate.
 *
 * @return 0 on success, negative error code on failure.
 */
int hubble_rand_get(uint8_t *buffer, size_t len);
#endif /* CONFIG_HUBBLE_SAT_NETWORK */

/**
 * @}
 */

#ifdef __cplusplus
}
#endif

#endif /* INCLUDE_HUBBLE_PORT_SYS_H */
