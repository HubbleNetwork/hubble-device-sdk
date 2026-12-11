/*
 * Copyright (c) 2026 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Standard C Libraries */
#include <errno.h>

/* FreeRTOS */
#include "FreeRTOS.h"
#include "semphr.h"

/* Hubble */
#include <hubble/port/sat_radio.h>
#include <hubble/sat/packet.h>

#include "efr32_radio_common.h"
#include "sat_board.h"

/**
 * This semaphore is used to protect a packet transmission and avoid
 * race conditions.
 */
static SemaphoreHandle_t _transmit_sem;

/**
 * This semaphore is used between symbol on/off time.
 */
static SemaphoreHandle_t _symbol_sem;

static void _timer_cb(sl_rail_handle_t rail_handle)
{
	(void)rail_handle;

	BaseType_t higher_prio_task_woken = pdFALSE;

	xSemaphoreGiveFromISR(_symbol_sem, &higher_prio_task_woken);
	portYIELD_FROM_ISR(higher_prio_task_woken);
}

static int _radio_cw_start(uint8_t channel, uint16_t step, uint32_t abs_start,
			   uint32_t delay, uint32_t duration_us)
{
	sl_rail_handle_t rail_handle = efr32_radio_handle_get();
	sl_rail_status_t status;

	status = sl_rail_set_freq_offset(rail_handle, EFR32_STEP_SCALE(step));
	if (status != SL_RAIL_STATUS_NO_ERROR) {
		return efr32_radio_status_to_errno(status);
	}

	status = sl_rail_set_timer(rail_handle, abs_start + duration_us,
				   SL_RAIL_TIME_ABSOLUTE, &_timer_cb);
	if (status != SL_RAIL_STATUS_NO_ERROR) {
		return efr32_radio_status_to_errno(status);
	}

	status = sl_rail_start_tx_stream(rail_handle, channel,
					 SL_RAIL_STREAM_CARRIER_WAVE,
					 SL_RAIL_TX_OPTIONS_DEFAULT);
	if (status != SL_RAIL_STATUS_NO_ERROR) {
		return efr32_radio_status_to_errno(status);
	}

	xSemaphoreTake(_symbol_sem, portMAX_DELAY);

	status = sl_rail_stop_tx_stream(rail_handle);
	if (status != SL_RAIL_STATUS_NO_ERROR) {
		return efr32_radio_status_to_errno(status);
	}

	status = sl_rail_set_timer(rail_handle, abs_start + duration_us + delay,
				   SL_RAIL_TIME_ABSOLUTE, &_timer_cb);
	if (status != SL_RAIL_STATUS_NO_ERROR) {
		return efr32_radio_status_to_errno(status);
	}

	xSemaphoreTake(_symbol_sem, portMAX_DELAY);
	return 0;
}

int hubble_sat_board_init(void)
{
	_symbol_sem = xSemaphoreCreateBinary();
	if (_symbol_sem == NULL) {
		return -ENOMEM;
	}

	_transmit_sem = xSemaphoreCreateBinary();
	if (_transmit_sem == NULL) {
		vSemaphoreDelete(_symbol_sem);
		_symbol_sem = NULL;
		return -ENOMEM;
	}

	/* Make tx count to 1 initially */
	if (xSemaphoreGive(_transmit_sem) != pdTRUE) {
		vSemaphoreDelete(_transmit_sem);
		vSemaphoreDelete(_symbol_sem);

		_transmit_sem = NULL;
		_symbol_sem = NULL;

		return -EAGAIN;
	}

	return efr32_radio_init();
}

int hubble_sat_board_packet_send(const struct hubble_sat_packet_frames *packet)
{
	int ret = 0;
	int8_t frame = -1;
	sl_rail_time_t symbol_start;

	xSemaphoreTake(_transmit_sem, portMAX_DELAY);
	xSemaphoreTake(_symbol_sem, 0); /* Reset semaphore */

	symbol_start = sl_rail_get_time(efr32_radio_handle_get());

	for (size_t i = 0; i < packet->total_number_of_symbols; i++) {
		uint8_t data_pos = i % HUBBLE_PACKET_FRAME_PAYLOAD_MAX_SIZE;

		if (data_pos == 0) {
			frame++;
			ret = efr32_radio_channel_set(
				packet->frame[frame].channel);
			if (ret != 0) {
				goto end;
			}
		}

		ret = _radio_cw_start(packet->frame[frame].channel,
				      packet->frame[frame].data[data_pos],
				      symbol_start, HUBBLE_WAIT_SYMBOL_OFF_US,
				      HUBBLE_WAIT_SYMBOL_US);
		if (ret != 0) {
			goto end;
		}

		symbol_start += HUBBLE_WAIT_SYMBOL_US + HUBBLE_WAIT_SYMBOL_OFF_US;
	}

end:
	xSemaphoreGive(_transmit_sem);
	return ret;
}
