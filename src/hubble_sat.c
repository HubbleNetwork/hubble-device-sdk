/*
 * Copyright (c) 2024 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <hubble/hubble.h>
#include <hubble/sat.h>
#include <hubble/port/sys.h>
#include <hubble/port/sat_radio.h>

#ifdef CONFIG_HUBBLE_SAT_NETWORK_DTM_MODE
#include <hubble/sat/dtm.h>
#endif

#include "hubble_priv.h"
#include "utils/macros.h"

/*
 * hubble_sat_packet_send() transmits for this time, in milliseconds, plus the
 * estimated clock drift.
 */
#define _SAT_TX_WINDOW_MSEC      (160U * 1000U)

/*
 * hubble_sat_packet_send() makes at most this many transmissions, whatever the
 * mode and the clock drift. hubble_sat_packet_pass_send() is bound by the mode
 * only.
 */
#define _SAT_SEND_TX_COUNT_MAX   255U

/* The expected drift should not exceed 90 min */
#define _SAT_MAX_TIME_DRIFT_MSEC (90U * 60U * 1000U)

const struct hubble_sat_transmission_mode hubble_sat_reliability_normal = {
	.interval_ms = 20000U,
	.tx_count_max = UINT16_MAX,
};

const struct hubble_sat_transmission_mode hubble_sat_reliability_high = {
	.interval_ms = 10000U,
	.tx_count_max = UINT16_MAX,
};

static bool _mode_is_valid(const struct hubble_sat_transmission_mode *mode)
{
	return (mode->tx_count_max != 0U) &&
	       (mode->interval_ms >= HUBBLE_SAT_TX_INTERVAL_MIN_MS);
}

uint32_t hubble_internal_time_drift_get(void)
{
	uint64_t elapsed_ms;
	uint64_t drift_ms;

	elapsed_ms = hubble_time_get() - hubble_internal_time_last_synced_get();

	drift_ms =
		(elapsed_ms * CONFIG_HUBBLE_SAT_NETWORK_DEVICE_TDR) / 1000000ULL;

	return (uint32_t)HUBBLE_MIN(_SAT_MAX_TIME_DRIFT_MSEC, drift_ms);
}

/*
 * Time hubble_sat_packet_send() keeps transmitting with a mode: the
 * transmission window widened by the clock drift since the last time
 * synchronization.
 */
static uint32_t _send_duration_ms_get(void)
{
	uint32_t drift_ms = hubble_internal_time_drift_get();

	HUBBLE_LOG_DEBUG("Time drift since last sync: %u ms", drift_ms);

	return _SAT_TX_WINDOW_MSEC + drift_ms;
}

/* Maximum number of transmissions of hubble_sat_packet_send() with a mode */
static uint16_t _send_tx_count_max_get(
	const struct hubble_sat_transmission_mode *mode)
{
	return (uint16_t)HUBBLE_MIN(mode->tx_count_max, _SAT_SEND_TX_COUNT_MAX);
}

uint32_t hubble_internal_sat_transmission_period_get(void)
{
	const struct hubble_sat_transmission_mode *mode =
		HUBBLE_SAT_RELIABILITY_NORMAL;

	/* The transmission cap can end the transmissions before the duration */
	return (uint32_t)HUBBLE_MIN(
		(uint64_t)_send_duration_ms_get(),
		(uint64_t)_send_tx_count_max_get(mode) * mode->interval_ms);
}

int hubble_internal_sat_init(void)
{
	int ret;

	ret = hubble_sat_port_init();
	if (ret != 0) {
		HUBBLE_LOG_ERROR(
			"Hubble Satellite Network initialization failed");
		return ret;
	}

	hubble_internal_channel_hopping_sequence_set();

	return 0;
}

int hubble_internal_sat_deinit(void)
{
	int ret;

	ret = hubble_sat_port_deinit();
	if (ret != 0) {
		return ret;
	}

	return hubble_sat_satellites_set(NULL, 0);
}

int hubble_sat_packet_send(const struct hubble_sat_packet *packet,
			   const struct hubble_sat_transmission_mode *mode)
{
	int ret;
	uint32_t duration_ms;
	uint16_t tx_count_max;
	uint32_t interval_ms;

	if (packet == NULL) {
		return -EINVAL;
	}

	if (mode == NULL) {
		duration_ms = 0U;
		interval_ms = 0U;
		tx_count_max = 1U;
	} else {
		if (!_mode_is_valid(mode)) {
			return -EINVAL;
		}

		duration_ms = _send_duration_ms_get();
		interval_ms = mode->interval_ms;
		tx_count_max = _send_tx_count_max_get(mode);
	}

	HUBBLE_LOG_DEBUG("Transmitting for %u ms - interval: %u ms - "
			 "at most %u times",
			 duration_ms, interval_ms, tx_count_max);

	ret = hubble_sat_port_packet_send(packet, duration_ms, interval_ms,
					  tx_count_max);
	if (ret < 0) {
		HUBBLE_LOG_WARNING(
			"Hubble Satellite packet transmission failed");
		return ret;
	}

	HUBBLE_LOG_INFO("Hubble Satellite packet sent");

	return 0;
}

int hubble_sat_packet_pass_send(const struct hubble_sat_packet *packet,
				const struct hubble_sat_transmission_mode *mode,
				const struct hubble_sat_pass_info *pass)
{
	int ret;

	/* A single transmission (no mode) does not cover a pass */
	if (packet == NULL || pass == NULL || mode == NULL) {
		return -EINVAL;
	}

	if (!_mode_is_valid(mode)) {
		return -EINVAL;
	}

	HUBBLE_LOG_DEBUG("Transmitting for %u ms - interval: %u ms - "
			 "at most %u times",
			 pass->duration, mode->interval_ms, mode->tx_count_max);

	ret = hubble_sat_port_packet_send(
		packet, pass->duration, mode->interval_ms, mode->tx_count_max);
	if (ret < 0) {
		HUBBLE_LOG_WARNING(
			"Hubble Satellite packet transmission failed");
		return ret;
	}

	HUBBLE_LOG_INFO("Hubble Satellite packet sent");

	return 0;
}

#ifdef CONFIG_HUBBLE_SAT_NETWORK_DTM_MODE

int hubble_sat_dtm_packet_send(enum hubble_sat_dtm_packet_type type,
			       int8_t channel)
{
	struct hubble_sat_packet packet;
	/* Hold max possible user data */
	char buffer[13];
	uint8_t len;
	int ret;

	if (type == HUBBLE_SAT_DTM_PACKET_SINGLE_FRAME) {
		packet.length = HUBBLE_SAT_DTM_PACKET_ONE_FRAME_ONLY_LEN;
		goto end;
	}
	switch (type) {
	case HUBBLE_SAT_DTM_PACKET_0:
		len = 0;
		break;
	case HUBBLE_SAT_DTM_PACKET_4:
		len = 4;
		break;
	case HUBBLE_SAT_DTM_PACKET_9:
		len = 9;
		break;
	case HUBBLE_SAT_DTM_PACKET_13:
		len = 13;
		break;
	default:
		return -EINVAL;
	}

	hubble_rand_get((uint8_t *)buffer, len);

	ret = hubble_sat_packet_get(&packet, buffer, len);
	if (ret < 0) {
		HUBBLE_LOG_WARNING("Hubble Satellite dtm packet get failed");
		return ret;
	}

end:
	ret = hubble_sat_dtm_port_packet_send(&packet, channel);
	if (ret < 0) {
		HUBBLE_LOG_WARNING(
			"Hubble Satellite dtm packet transmission failed");
		return ret;
	}

	return 0;
}

int hubble_sat_dtm_power_set(int8_t power)
{
	return hubble_sat_dtm_port_power_set(power);
}

int hubble_sat_dtm_cw_start(uint8_t channel)
{
	return hubble_sat_dtm_port_cw_start(channel);
}

int hubble_sat_dtm_cw_stop(void)
{
	return hubble_sat_dtm_port_cw_stop();
}

#endif
