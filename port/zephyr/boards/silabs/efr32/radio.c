/*
 * Copyright (c) 2025 HubbleNetwork
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>

#include <hubble/port/sat_radio.h>
#include <hubble/sat/packet.h>

#include "efr32_radio_common.h"
#include "sat_board.h"

/**
 * This semaphore is used to protect a packet transmission and avoid
 * race conditions.
 */
K_SEM_DEFINE(_transmit_sem, 1, 1);

/**
 * This semaphore is used between symbol on/off time.
 */
K_SEM_DEFINE(_symbol_sem, 0, 1);

static void _timer_cb(sl_rail_handle_t rail_handle)
{
	ARG_UNUSED(rail_handle);
	k_sem_give(&_symbol_sem);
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

	k_sem_take(&_symbol_sem, K_FOREVER);

	status = sl_rail_stop_tx_stream(rail_handle);
	if (status != SL_RAIL_STATUS_NO_ERROR) {
		return efr32_radio_status_to_errno(status);
	}

	status = sl_rail_set_timer(rail_handle, abs_start + duration_us + delay,
				   SL_RAIL_TIME_ABSOLUTE, &_timer_cb);
	if (status != SL_RAIL_STATUS_NO_ERROR) {
		return efr32_radio_status_to_errno(status);
	}

	k_sem_take(&_symbol_sem, K_FOREVER);
	return 0;
}

/* TODO: this is just a work around for silabs for now because
 * when in dual stack, we need to init the radio before enable
 * bluetooth. Else it'll silently fail.
 */
int hubble_sat_board_init(void)
{
	return 0;
}

int hubble_sat_board_packet_send(const struct hubble_sat_packet_frames *packet)
{
	int ret = 0;
	int8_t frame = -1;
	sl_rail_time_t symbol_start;

	k_sem_take(&_transmit_sem, K_FOREVER);
	k_sem_reset(&_symbol_sem);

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
	k_sem_give(&_transmit_sem);
	return ret;
}

SYS_INIT(efr32_radio_init, POST_KERNEL, 0);
