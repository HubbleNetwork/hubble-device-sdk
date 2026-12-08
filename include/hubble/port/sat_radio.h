/*
 * Copyright (c) 2024 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file sat_radio.h
 * @brief Hubble Network satellite radio port APIs
 */

#ifndef INCLUDE_HUBBLE_PORT_SAT_RADIO_H
#define INCLUDE_HUBBLE_PORT_SAT_RADIO_H

#include <stddef.h>
#include <stdint.h>

#include <hubble/sat/packet.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Hubble Network Satellite Radio Port APIs
 *
 * Platform-specific functions that need to be implemented for
 * satellite communication.
 *
 * @defgroup hubble_sat_radio_port Hubble Network Satellite Radio Port APIs
 *
 * @{
 */

/**
 * @brief Duration to wait for a symbol transmission in microseconds.
 */
#define HUBBLE_WAIT_SYMBOL_US        8000U

/**
 * @brief Duration to wait for a symbol off period in microseconds.
 */
#define HUBBLE_WAIT_SYMBOL_OFF_US    800U

/**
 * @brief The max number of symbols to transmit in single frame.
 */
#define HUBBLE_SAT_SYMBOLS_FRAME_MAX 16U

/**
 * @brief Number of available channels for transmissions.
 */
#define HUBBLE_SAT_NUM_CHANNELS      19U

/**
 * @brief Preamble sequence pattern for satellite communication.
 *
 * This array defines the frequency step pattern used for the preamble.
 * Values represent frequency steps relative to the reference frequency:
 * -  0: reference frequency
 * - -1: no transmission
 * -  31: center channel frequency
 */
#define HUBBLE_SAT_PREAMBLE_SEQUENCE                                           \
	(const int8_t[]){63, 0, 63, 0, 63, 0, 63, 63}

/**
 * @brief Initialize the satellite radio port.
 *
 * This function performs platform-specific initialization of the satellite
 * radio hardware. It is called before any other satellite radio
 * operations are performed.
 *
 * @return 0 on success, negative error code on failure.
 */
int hubble_sat_port_init(void);

/**
 * @brief De-initialize the satellite radio port.
 *
 * Releases the resources taken by hubble_sat_port_init(), so that it can
 * be called again. It is called by hubble_deinit().
 *
 * @retval 0      Success.
 * @retval -EBUSY Resources are in use, nothing was released.
 */
int hubble_sat_port_deinit(void);

/**
 * @brief Transmit a packet over the satellite radio.
 *
 * This function transmits a packet using the satellite radio hardware.
 * The packet is sent on the specified channel (frequency) using the
 * platform-specific radio implementation. It handles re-transmissions
 * internally.
 *
 * The first transmission starts right away. After each transmission the
 * port waits @p interval_ms plus a random offset, and starts the next one
 * if it starts less than @p duration_ms after the first one started, until
 * @p tx_count_max transmissions were made. The last transmission can end
 * after @p duration_ms. hubble_sat_packet_sent_cb() is called after each
 * successful transmission when CONFIG_HUBBLE_SAT_NETWORK_PACKET_SENT_CB is
 * enabled.
 *
 * @note This function blocks the caller during the whole transmission.
 * @note This API is thread safe.
 *
 * @param packet       Pointer to the packet structure containing the data to
 *                     transmit.
 * @param duration_ms  Time, from the start of the first transmission, during
 *                     which a transmission can start. With 0 the packet is
 *                     transmitted once.
 * @param interval_ms  The time interval between transmissions, in
 *                     milliseconds.
 * @param tx_count_max Maximum number of transmissions. At least one
 *                     transmission is made.
 *
 * @return 0 on successful transmission, negative error code on failure.
 */
int hubble_sat_port_packet_send(const struct hubble_sat_packet *packet,
				uint32_t duration_ms, uint32_t interval_ms,
				uint16_t tx_count_max);

/**
 * @brief Transmit a DTM test packet over the satellite radio.
 *
 * Platform-specific implementation for sending a single DTM packet on the
 * specified channel. When @p channel is -1, the transmission follows the
 * standard channel-hopping scheme used by @ref hubble_sat_port_packet_send.
 *
 * @param packet  Pointer to the packet structure containing the data to transmit.
 * @param channel RF channel to transmit on. -1 to hop between channels.
 *
 * @retval 0       Success.
 * @retval -EINVAL Invalid channel.
 */
int hubble_sat_dtm_port_packet_send(const struct hubble_sat_packet *packet,
				    int8_t channel);

/**
 * @brief Set the transmit power level (port implementation).
 *
 * Platform-specific implementation for configuring the output power used
 * for subsequent DTM transmissions.
 *
 * @param power Desired TX power in dBm.
 *
 * @retval 0       Success.
 * @retval -EINVAL Power level is out of the supported range.
 */
int hubble_sat_dtm_port_power_set(int8_t power);

/**
 * @brief Start continuous wave (CW) transmission (port implementation).
 *
 * Platform-specific implementation that begins transmitting an unmodulated
 * carrier on the specified channel. Call @ref hubble_sat_dtm_port_cw_stop
 * to end the transmission.
 *
 * @param channel RF channel index to transmit on.
 *
 * @retval 0       Success.
 * @retval -EINVAL Invalid channel.
 */
int hubble_sat_dtm_port_cw_start(uint8_t channel);

/**
 * @brief Stop continuous wave (CW) transmission (port implementation).
 *
 * Platform-specific implementation that halts the unmodulated carrier
 * started by @ref hubble_sat_dtm_port_cw_start.
 *
 * @retval 0    Success.
 */
int hubble_sat_dtm_port_cw_stop(void);

/**
 * @}
 */

#ifdef __cplusplus
}
#endif

#endif /* INCLUDE_HUBBLE_PORT_SAT_RADIO_H */
