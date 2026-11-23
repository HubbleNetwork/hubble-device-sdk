/*
 * Copyright (c) 2026 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file efr32_radio_common.h
 * @internal
 * @brief EFR32 radio code shared by the RTOS ports.
 *
 * Shared by the EFR32 radio code in port/rtos/boards/. Internal to the SDK;
 * may change without notice.
 */

#ifndef PORT_BOARDS_SILABS_EFR32_RADIO_COMMON_H
#define PORT_BOARDS_SILABS_EFR32_RADIO_COMMON_H

#include <stdint.h>

#include <sl_rail.h>

/* xG24, xG26 step size = 74.3865966796875 Hz */
#define EFR32_STEP_SCALE(step) (step * 4)

/**
 * @brief Initialize the RAIL library and the EFR32 radio.
 *
 * @return 0 on successful initialization, or a negative error code on failure.
 */
int efr32_radio_init(void);

/**
 * @brief Get the RAIL handle of the satellite radio.
 *
 * @return The RAIL handle set up by efr32_radio_init().
 */
sl_rail_handle_t efr32_radio_handle_get(void);

/**
 * @brief Validate and prepare a RAIL channel for transmission.
 *
 * @param channel RAIL channel index.
 *
 * @return 0 on success, or a negative error code on failure.
 */
int efr32_radio_channel_set(uint8_t channel);

/**
 * @brief Convert a RAIL status to a negative errno value.
 *
 * @param status RAIL status.
 *
 * @return 0 for SL_RAIL_STATUS_NO_ERROR, otherwise a negative errno value.
 */
int efr32_radio_status_to_errno(sl_rail_status_t status);

#endif /* PORT_BOARDS_SILABS_EFR32_RADIO_COMMON_H */
