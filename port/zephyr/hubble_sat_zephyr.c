/*
 * Copyright (c) 2025 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <stddef.h>

#include <zephyr/kernel.h>
#include <zephyr/random/random.h>

#include <hubble/sat.h>
#include <hubble/port/sat_radio.h>
#include <hubble/port/sys.h>

#include "sat_board.h"

K_SEM_DEFINE(_trans_sem, 1, 1);

static inline int16_t _time_offset_get_ms(void)
{
	/* Rand is anything in [0-255] (uint8_t). Let's split it into
	 * few offsets in a 2s range.
	 */
	int16_t offset_values[] = {-1000, -500, 0, 500, 1000};
	uint8_t rand_value;

	sys_rand_get(&rand_value, sizeof(rand_value));

	return offset_values[rand_value / 52];
}

int hubble_sat_port_packet_send(const struct hubble_sat_packet *packet,
				uint32_t duration_ms, uint32_t interval_ms,
				uint16_t tx_count_max)
{
	int ret;
	int64_t start_ms;
	uint16_t tx_index = 0U;

	/* Should we add a parameter in the API instead of K_FOREVER ? */
	k_sem_take(&_trans_sem, K_FOREVER);

	ret = hubble_sat_board_enable();
	if (ret != 0) {
		goto enable_error;
	}

	start_ms = k_uptime_get();

	while (true) {
		struct hubble_sat_packet_frames frames = {0};
		int64_t sleep_ms;

		ret = hubble_sat_packet_frames_get(packet, &frames);
		if (ret != 0) {
			goto end;
		}

		ret = hubble_sat_board_packet_send(&frames);
		if (ret != 0) {
			goto end;
		}

#ifdef CONFIG_HUBBLE_SAT_NETWORK_PACKET_SENT_CB
		hubble_sat_packet_sent_cb(packet, &frames, tx_index);
#endif

		tx_index++;
		if (tx_index >= tx_count_max) {
			break;
		}

		/* MAX() evaluates twice: draw the offset once */
		sleep_ms = (int64_t)interval_ms + _time_offset_get_ms();
		sleep_ms = MAX(0, sleep_ms);

		/* The next transmission must start within the duration */
		if ((k_uptime_get() - start_ms + sleep_ms) >= duration_ms) {
			break;
		}

		k_sleep(K_MSEC(sleep_ms));
	}

end:
	/* Let's preserve a possible earlier error */
	if (ret == 0) {
		ret = hubble_sat_board_disable();
	} else {
		(void)hubble_sat_board_disable();
	}

enable_error:
	k_sem_give(&_trans_sem);

	return ret;
}

int hubble_sat_port_init(void)
{
	return hubble_sat_board_init();
}

int hubble_sat_port_deinit(void)
{
	/* The semaphore is statically defined, only check that it is free */
	if (k_sem_take(&_trans_sem, K_NO_WAIT) != 0) {
		return -EBUSY;
	}

	k_sem_give(&_trans_sem);

	return 0;
}

#ifdef CONFIG_HUBBLE_SAT_NETWORK_DTM_MODE

int hubble_sat_dtm_port_packet_send(const struct hubble_sat_packet *packet,
				    int8_t channel)
{
	int ret;
	struct hubble_sat_packet_frames frames = {0};

	if ((channel < -1) || (channel >= (int8_t)HUBBLE_SAT_NUM_CHANNELS)) {
		return -EINVAL;
	}

	ret = hubble_sat_packet_frames_get(packet, &frames);
	if (ret != 0) {
		return ret;
	}

	if (channel != -1) {
		for (uint8_t i = 0; i < HUBBLE_PACKET_FRAME_MAX_SIZE; i++) {
			frames.frame[i].channel = channel;
		}
	}

	ret = hubble_sat_board_enable();
	if (ret != 0) {
		return ret;
	}

	ret = hubble_sat_board_packet_send(&frames);
	if (ret != 0) {
		(void)hubble_sat_board_disable();
		return ret;
	}

	return hubble_sat_board_disable();
}

int hubble_sat_dtm_port_power_set(int8_t power)
{
	return hubble_sat_board_power_set(power);
}

int hubble_sat_dtm_port_cw_start(uint8_t channel)
{
	int ret;

	if (channel >= HUBBLE_SAT_NUM_CHANNELS) {
		return -EINVAL;
	}

	ret = hubble_sat_board_enable();
	if (ret != 0) {
		return ret;
	}

	ret = hubble_sat_board_cw_start(channel);
	if (ret != 0) {
		(void)hubble_sat_board_disable();
		return ret;
	}

	return 0;
}

int hubble_sat_dtm_port_cw_stop(void)
{
	int ret = hubble_sat_board_cw_stop();
	if (ret != 0) {
		(void)hubble_sat_board_disable();
		return ret;
	}

	return hubble_sat_board_disable();
}

#endif /* CONFIG_HUBBLE_SAT_NETWORK_DTM_MODE */
