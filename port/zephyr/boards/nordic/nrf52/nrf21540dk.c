/*
 * Copyright (c) 2025 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <stddef.h>

#include <zephyr/kernel.h>

#include <hubble/sat.h>
#include <hubble/sat/packet.h>
#include <sat_soc.h>

#include "fem.h"

/* TX power applied when the sat radio is enabled */
static int8_t _sat_power;

int hubble_sat_board_init(void)
{
	hubble_board_fem_setup();
	return 0;
}

int hubble_sat_board_enable(void)
{
	int ret;

	ret = hubble_sat_soc_enable();
	if (ret == 0) {
		ret = hubble_sat_soc_power_set(_sat_power);
	}

	return ret;
}

int hubble_sat_board_disable(void)
{
	return hubble_sat_soc_disable();
}

int hubble_sat_board_packet_send(const struct hubble_sat_packet_frames *packet)
{
	int ret;

	hubble_board_fem_enable();
	ret = hubble_sat_soc_packet_send(packet);
	hubble_board_fem_sleep();

	return ret;
}

#ifdef CONFIG_HUBBLE_SAT_NETWORK_DTM_MODE

int hubble_sat_board_power_set(int8_t power)
{
	int ret = hubble_sat_soc_power_set(power);

	if (ret != 0) {
		return ret;
	}

	_sat_power = power;
	return 0;
}

int hubble_sat_board_cw_start(uint8_t channel)
{
	hubble_board_fem_enable();
	return hubble_sat_soc_cw_start(channel);
}

int hubble_sat_board_cw_stop(void)
{
	hubble_board_fem_sleep();
	return hubble_sat_soc_cw_stop();
}

#endif /* CONFIG_HUBBLE_SAT_NETWORK_DTM_MODE */
