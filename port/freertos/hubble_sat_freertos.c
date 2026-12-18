/*
 * Copyright (c) 2026 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifdef CONFIG_ESP_IDF_BUILD
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#else
#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>
#endif

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <hubble/sat.h>
#include <hubble/port/sat_radio.h>
#include <hubble/port/sys.h>

#include "sat_board.h"
#include "utils/macros.h"

#define MSEC_PER_SEC 1000U

static SemaphoreHandle_t _sat_freertos_sem;

static inline int16_t _time_offset_get_ms(void)
{
	/* Rand is anything in [0-255] (uint8_t). Let's split it into
	 * few offsets in a 2s range.
	 */
	int16_t offset_values[] = {-1000, -500, 0, 500, 1000};
	uint8_t rand_value;

	hubble_rand_get(&rand_value, sizeof(rand_value));

	return offset_values[rand_value / 52];
}

/*
 * pdMS_TO_TICKS() multiplies in TickType_t and wraps for long delays, so the
 * ticks are computed in 64 bits and slept in parts that fit in TickType_t.
 */
static void _sleep_ms(uint32_t sleep_ms)
{
	uint64_t ticks = ((uint64_t)sleep_ms * configTICK_RATE_HZ) / MSEC_PER_SEC;

	while (ticks > 0U) {
		TickType_t part = (TickType_t)HUBBLE_MIN(
			ticks, (uint64_t)(portMAX_DELAY / 2U));

		vTaskDelay(part);
		ticks -= part;
	}
}

int hubble_sat_port_packet_send(const struct hubble_sat_packet *packet,
				uint32_t duration_ms, uint32_t interval_ms,
				uint16_t tx_count_max)
{
	int ret;
	TickType_t start_ticks;
	uint16_t tx_index = 0U;

	/* TODO: Should we add a parameter in the API instead of wait forever? */
	xSemaphoreTake(_sat_freertos_sem, portMAX_DELAY);

	ret = hubble_sat_board_enable();
	if (ret != 0) {
		goto enable_error;
	}

	start_ticks = xTaskGetTickCount();

	while (true) {
		struct hubble_sat_packet_frames frames = {0};
		uint64_t elapsed_ms;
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

		/* HUBBLE_MAX() evaluates twice: draw the offset once */
		sleep_ms = (int64_t)interval_ms + _time_offset_get_ms();
		sleep_ms = HUBBLE_MAX(0, sleep_ms);

		/* Unsigned subtraction handles a tick count wrap */
		elapsed_ms = ((uint64_t)(TickType_t)(xTaskGetTickCount() -
						     start_ticks) *
			      MSEC_PER_SEC) /
			     configTICK_RATE_HZ;

		/* The next transmission must start within the duration */
		if ((elapsed_ms + (uint64_t)sleep_ms) >= duration_ms) {
			break;
		}

		/* Shorter than duration_ms here, so it fits in 32 bits */
		_sleep_ms((uint32_t)sleep_ms);
	}

end:
	/* Let's preserve a possible earlier error */
	if (ret == 0) {
		ret = hubble_sat_board_disable();
	} else {
		(void)hubble_sat_board_disable();
	}

enable_error:
	(void)xSemaphoreGive(_sat_freertos_sem);
	return ret;
}

int hubble_sat_port_init(void)
{
	_sat_freertos_sem = xSemaphoreCreateBinary();
	if (_sat_freertos_sem == NULL) {
		return -ENOMEM;
	}

	if (xSemaphoreGive(_sat_freertos_sem) != pdTRUE) {
		vSemaphoreDelete(_sat_freertos_sem);
		_sat_freertos_sem = NULL;
		return -EAGAIN;
	}

	return hubble_sat_board_init();
}

int hubble_sat_port_deinit(void)
{
	if (_sat_freertos_sem == NULL) {
		return 0;
	}

	/* The semaphore is held for the whole transmission */
	if (xSemaphoreTake(_sat_freertos_sem, 0) != pdTRUE) {
		return -EBUSY;
	}

	vSemaphoreDelete(_sat_freertos_sem);
	_sat_freertos_sem = NULL;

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
