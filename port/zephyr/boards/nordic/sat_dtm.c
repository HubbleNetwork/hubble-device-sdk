/*
 * Copyright (c) 2026 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <sat_soc.h>

#include <zephyr/kernel.h>
#include <zephyr/types.h>

#include <hubble/port/sat_radio.h>

#include <hal/nrf_radio.h>

#include <errno.h>
#include <stdint.h>

/**
 * Signature for APIs provided by the binary library.
 */
int hubble_nrf_lib_frequency_set(uint8_t channel, uint8_t step);

int hubble_sat_soc_cw_start(uint8_t channel)
{
	int ret = hubble_nrf_lib_frequency_set(channel, 32);

	if (ret != 0) {
		return ret;
	}

	nrf_radio_task_trigger(NRF_RADIO, NRF_RADIO_TASK_TXEN);
#if defined(RADIO_INTENSET_TXREADY_Msk) || defined(RADIO_INTENSET00_TXREADY_Msk)
	while (!nrf_radio_event_check(NRF_RADIO, NRF_RADIO_EVENT_TXREADY)) {
		/* Do nothing */
	}
#endif

	return 0;
}

int hubble_sat_soc_cw_stop(void)
{
	nrf_radio_task_trigger(NRF_RADIO, NRF_RADIO_TASK_DISABLE);

	/* Poll STATE rather than EVENTS_DISABLED: the SoC layer's radio ISR
	 * consumes that event, and when it wins this loop never sees it.
	 */
	while (nrf_radio_state_get(NRF_RADIO) != NRF_RADIO_STATE_DISABLED) {
		/* Do nothing */
	}
	nrf_radio_event_clear(NRF_RADIO, NRF_RADIO_EVENT_DISABLED);

	return 0;
}
