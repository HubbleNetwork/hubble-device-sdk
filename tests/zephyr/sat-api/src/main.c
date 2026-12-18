/*
 * Copyright (c) 2026 Hubble Network, Inc.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <hubble/hubble.h>
#include <hubble/port/sat_radio.h>
#include <hubble/sat.h>
#include <hubble/sat/packet.h>

#include <zephyr/random/random.h>
#include <zephyr/sys/util.h>
#include <zephyr/types.h>
#include <zephyr/ztest.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define HUBBLE_SAT_DEV_ID 0x1337

static uint64_t _unix_time = 1760210751803ULL;
/* zRWlq8BgtnKIph5E6ZW6d9FAvUZWS4jeQcFaknOwzoU= */
static uint8_t sat_key[CONFIG_HUBBLE_KEY_SIZE] = {
	0xcd, 0x15, 0xa5, 0xab, 0xc0, 0x60, 0xb6, 0x72, 0x88, 0xa6, 0x1e,
	0x44, 0xe9, 0x95, 0xba, 0x77, 0xd1, 0x40, 0xbd, 0x46, 0x56, 0x4b,
	0x88, 0xde, 0x41, 0xc1, 0x5a, 0x92, 0x73, 0xb0, 0xce, 0x85};

static uint8_t _channel_hops[][HUBBLE_SAT_NUM_CHANNELS] = {
	{3, 14, 5, 6, 9, 2, 12, 8, 15, 4, 11, 13, 17, 10, 1, 7, 0, 18, 16},
	{10, 3, 15, 5, 0, 17, 13, 6, 11, 4, 8, 18, 9, 14, 1, 12, 7, 16, 2},
	{14, 5, 11, 3, 8, 2, 18, 4, 10, 13, 9, 1, 16, 17, 0, 6, 15, 12, 7},
	{7, 0, 11, 18, 4, 2, 13, 5, 10, 17, 3, 9, 16, 14, 8, 12, 1, 6, 15},
};

/* Implement sat board support. */
int hubble_sat_board_init(void)
{
	return 0;
}

int hubble_sat_board_enable(void)
{
	return 0;
}

int hubble_sat_board_disable(void)
{
	return 0;
}

/* Successful board transmissions since the last reset */
static uint16_t _transmission_count;
static bool _test_hopping = false;
static int8_t _hopping_info = -1;
static uint8_t _last_channel = 0;

/* When _fail_send is set, fail after _fail_after successful sends. */
static bool _fail_send = false;
static uint8_t _fail_after = 0U;

#define _TX_RECORD_MAX 4U

/* First channel of each successful board transmission */
static uint8_t _board_channels[_TX_RECORD_MAX];
static uint16_t _board_tx_count = 0U;

#ifdef CONFIG_HUBBLE_SAT_NETWORK_PACKET_SENT_CB
/* First channel of the frames passed to each callback */
static uint8_t _sent_cb_channels[_TX_RECORD_MAX];
static uint16_t _sent_cb_count = 0U;
static bool _sent_cb_args_ok = true;
static const struct hubble_sat_packet *_sent_cb_packet = NULL;

void hubble_sat_packet_sent_cb(const struct hubble_sat_packet *packet,
			       const struct hubble_sat_packet_frames *frames,
			       uint16_t tx_index)
{
	if ((packet == NULL) || (frames == NULL)) {
		_sent_cb_args_ok = false;
		_sent_cb_count++;
		return;
	}

	if (tx_index != _sent_cb_count) {
		_sent_cb_args_ok = false;
	}

	if (_sent_cb_count < _TX_RECORD_MAX) {
		_sent_cb_channels[_sent_cb_count] = frames->frame[0].channel;
	}

	_sent_cb_packet = packet;
	_sent_cb_count++;
}

static void _sent_cb_reset(void)
{
	memset(_board_channels, 0, sizeof(_board_channels));
	memset(_sent_cb_channels, 0, sizeof(_sent_cb_channels));
	_board_tx_count = 0U;
	_sent_cb_count = 0U;
	_sent_cb_args_ok = true;
	_sent_cb_packet = NULL;
}
#endif /* CONFIG_HUBBLE_SAT_NETWORK_PACKET_SENT_CB */

static int _hopping_sequence_find(uint8_t channel1, uint8_t channel2,
				  uint8_t channel3)
{
	for (uint8_t i = 0; i < ARRAY_SIZE(_channel_hops); i++) {
		for (uint8_t j = 0; j < HUBBLE_SAT_NUM_CHANNELS; j++) {
			if (channel1 == _channel_hops[i][j]) {
				if ((channel2 ==
				     _channel_hops[i][(j + 1) %
						      HUBBLE_SAT_NUM_CHANNELS]) &&
				    (channel3 ==
				     _channel_hops[i][(j + 2) %
						      HUBBLE_SAT_NUM_CHANNELS])) {
					return i;
				}
			}
		}
	}

	return -1;
}

static int _channel_hopping_check(uint8_t channel1, uint8_t channel2,
				  uint8_t channel3)
{
	uint8_t expected_channel1 = 0;
	uint8_t expected_channel2 = 0;
	uint8_t expected_channel3 = 0;

	for (uint8_t i = 0; i < HUBBLE_SAT_NUM_CHANNELS; i++) {
		if (_channel_hops[_hopping_info][i] == _last_channel) {
			expected_channel1 =
				_channel_hops[_hopping_info]
					     [(i + 1) % HUBBLE_SAT_NUM_CHANNELS];
			expected_channel2 =
				_channel_hops[_hopping_info]
					     [(i + 2) % HUBBLE_SAT_NUM_CHANNELS];
			expected_channel3 =
				_channel_hops[_hopping_info]
					     [(i + 3) % HUBBLE_SAT_NUM_CHANNELS];
			break;
		}
	}

	return (expected_channel1 == channel1) &&
	       (expected_channel2 == channel2) &&
	       (expected_channel3 == channel3);
}

int hubble_sat_board_packet_send(const struct hubble_sat_packet_frames *packet)
{
	int ret = 0;

	if (_fail_send) {
		if (_fail_after == 0U) {
			return -EIO;
		}
		_fail_after--;
	}

	if (_board_tx_count < _TX_RECORD_MAX) {
		_board_channels[_board_tx_count] = packet->frame[0].channel;
	}
	_board_tx_count++;

	if (_test_hopping) {
		if (_hopping_info == -1) {
			ret = _hopping_sequence_find(packet->frame[0].channel,
						     packet->frame[1].channel,
						     packet->frame[2].channel);
			if (ret >= 0) {
				_hopping_info = ret;
			}
		} else {
			ret = _channel_hopping_check(packet->frame[0].channel,
						     packet->frame[1].channel,
						     packet->frame[2].channel);
		}
		_last_channel = packet->frame[2].channel;
	}

	_transmission_count++;

	return ret;
}

ZTEST(sat_test, test_packet)
{
	int err;
	uint8_t buffer[64] = {0};
	struct hubble_sat_packet pkt;

	/* Packet without data is valid */
	err = hubble_sat_packet_get(&pkt, NULL, 0);
	zassert_ok(err);

	/* NULL packet is invalid */
	err = hubble_sat_packet_get(NULL, NULL, 0);
	zassert_not_ok(err);

	/* NULL payload with invalid length must return error */
	err = hubble_sat_packet_get(&pkt, NULL, 20);
	zassert_not_ok(err);

	err = hubble_sat_packet_get(&pkt, buffer, 1);

	/* Available sizes are: 0, 4, 9 and 13 (HUBBLE_SAT_PAYLOAD_MAX) */
	zassert_not_ok(err);

	/* Additional check to confirm it. */
	err = hubble_sat_packet_get(&pkt, buffer, 4);
	zassert_ok(err);

	err = hubble_sat_packet_get(&pkt, buffer, 9);
	zassert_ok(err);

	err = hubble_sat_packet_get(&pkt, buffer, HUBBLE_SAT_PAYLOAD_MAX);
	zassert_ok(err);

	/* Let's try beyond the max size. It must fail */
	err = hubble_sat_packet_get(&pkt, buffer, HUBBLE_SAT_PAYLOAD_MAX + 1);
	zassert_not_ok(err);
}

ZTEST(sat_test, test_profile)
{
	int err;
	struct hubble_sat_packet pkt;
	const struct hubble_sat_transmission_mode *mode;

	/* Packet without data is valid */
	err = hubble_sat_packet_get(&pkt, NULL, 0);
	zassert_ok(err);

	/* Sanity check. Invalid packet */
	err = hubble_sat_packet_send(NULL, HUBBLE_SAT_RELIABILITY_NORMAL);
	zassert_not_ok(err);

	/* Presets are constant objects: they compare by address */
	mode = HUBBLE_SAT_RELIABILITY_NORMAL;
	zassert_equal_ptr(mode, HUBBLE_SAT_RELIABILITY_NORMAL);
	zassert_true(mode != HUBBLE_SAT_RELIABILITY_HIGH);
	zassert_equal(20000U, mode->interval_ms);
	zassert_equal(10000U, HUBBLE_SAT_RELIABILITY_HIGH->interval_ms);
	zassert_equal(UINT16_MAX, mode->tx_count_max);
	zassert_equal(UINT16_MAX, HUBBLE_SAT_RELIABILITY_HIGH->tx_count_max);

	/*
	 * The port starts a transmission every interval_ms with a random
	 * offset in [-1s, 1s] while less than 160s have passed since the first
	 * one. The k-th transmission (zero based) starts between
	 * k * (interval_ms - 1000) and k * (interval_ms + 1000) ms, which
	 * bounds the count.
	 */

	/* RELIABILITY_NONE: one transmission */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, HUBBLE_SAT_RELIABILITY_NONE);
	zassert_ok(err);
	zassert_equal(1U, _transmission_count);

	/* RELIABILITY_NORMAL (20s interval): 8 or 9 transmissions in 160s */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, HUBBLE_SAT_RELIABILITY_NORMAL);
	zassert_ok(err);
	zassert_between_inclusive(_transmission_count, 8U, 9U);

	/* RELIABILITY_HIGH (10s interval): 15 to 18 transmissions in 160s */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, HUBBLE_SAT_RELIABILITY_HIGH);
	zassert_ok(err);
	zassert_between_inclusive(_transmission_count, 15U, 18U);

	/* Application-defined mode (40s interval): 4 or 5 in 160s */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, &(struct hubble_sat_transmission_mode){
						   .interval_ms = 40000U,
						   .tx_count_max = UINT16_MAX,
					   });
	zassert_ok(err);
	zassert_between_inclusive(_transmission_count, 4U, 5U);

	/* 10s interval gives at least 15 transmissions, capped at 5 */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, &(struct hubble_sat_transmission_mode){
						   .interval_ms = 10000U,
						   .tx_count_max = 5U,
					   });
	zassert_ok(err);
	zassert_equal(5U, _transmission_count);

	/* A mode without a cap must fail without transmitting */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, &(struct hubble_sat_transmission_mode){
						   .interval_ms = 10000U,
					   });
	zassert_equal(err, -EINVAL);
	zassert_equal(0U, _transmission_count);

	/* An interval under the minimum must fail without transmitting */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, &(struct hubble_sat_transmission_mode){
						   .interval_ms = 999U,
						   .tx_count_max = 5U,
					   });
	zassert_equal(err, -EINVAL);
	zassert_equal(0U, _transmission_count);

	/* Interval longer than 160s -> one transmission */
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, &(struct hubble_sat_transmission_mode){
						   .interval_ms = 200000U,
						   .tx_count_max = UINT16_MAX,
					   });
	zassert_ok(err);
	zassert_equal(1U, _transmission_count);
}

ZTEST(sat_test, test_channel_hopping)
{
	int err;
	struct hubble_sat_packet pkt;

	_test_hopping = true;

	/* Packet without data is valid */
	err = hubble_sat_packet_get(&pkt, NULL, 0);
	zassert_ok(err);

	err = hubble_sat_packet_send(&pkt, HUBBLE_SAT_RELIABILITY_NONE);
	zassert_ok(err);

	err = hubble_sat_packet_send(&pkt, HUBBLE_SAT_RELIABILITY_NONE);
	zassert_ok(err);

	_test_hopping = false;
}

ZTEST(sat_test, test_packet_send_from_pass)
{
	int err;
	struct hubble_sat_packet pkt;
	struct hubble_sat_pass_info pass = {0};

	err = hubble_sat_packet_get(&pkt, NULL, 0);
	zassert_ok(err);

	/* NULL packet must fail */
	err = hubble_sat_packet_pass_send(NULL, HUBBLE_SAT_RELIABILITY_NORMAL,
					  &pass);
	zassert_not_ok(err);

	/* NULL pass must fail */
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_NORMAL,
					  NULL);
	zassert_not_ok(err);

	/* RELIABILITY_NONE is invalid: a single shot does not cover a pass */
	pass.duration = 160000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_NONE,
					  &pass);
	zassert_equal(err, -EINVAL);
	zassert_equal(0U, _transmission_count);

	/* An interval under the minimum must fail without transmitting */
	pass.duration = 5000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt,
					  &(struct hubble_sat_transmission_mode){
						  .interval_ms = 999U,
						  .tx_count_max = 1000U,
					  },
					  &pass);
	zassert_equal(err, -EINVAL);
	zassert_equal(0U, _transmission_count);

	/*
	 * Minimum interval: with the random offset the transmissions are 0 to
	 * 2s apart, so a 5s pass has at least 3.
	 */
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(
		&pkt,
		&(struct hubble_sat_transmission_mode){
			.interval_ms = HUBBLE_SAT_TX_INTERVAL_MIN_MS,
			.tx_count_max = 1000U,
		},
		&pass);
	zassert_ok(err);
	zassert_true(_transmission_count >= 3U);
	zassert_true(_transmission_count < 1000U);

	/* Same, capped at 3 */
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(
		&pkt,
		&(struct hubble_sat_transmission_mode){
			.interval_ms = HUBBLE_SAT_TX_INTERVAL_MIN_MS,
			.tx_count_max = 3U,
		},
		&pass);
	zassert_ok(err);
	zassert_equal(3U, _transmission_count);

	/*
	 * The number of transmissions is not limited to 255: with a 1s
	 * interval the 300th transmission starts at most 598s after the first.
	 */
	pass.duration = 600000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt,
					  &(struct hubble_sat_transmission_mode){
						  .interval_ms = 1000U,
						  .tx_count_max = 300U,
					  },
					  &pass);
	zassert_ok(err);
	zassert_equal(300U, _transmission_count);

	/*
	 * The presets do not limit a pass to 255 transmissions: with HIGH (10s
	 * interval) the 273rd transmission of a 50 minute pass starts at most
	 * 2992s after the first, the 335th at least 3006s after it.
	 */
	pass.duration = 3000000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_HIGH,
					  &pass);
	zassert_ok(err);
	zassert_between_inclusive(_transmission_count, 273U, 334U);

	/* A mode without a cap must fail without transmitting */
	pass.duration = 160000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt,
					  &(struct hubble_sat_transmission_mode){
						  .interval_ms = 10000U,
					  },
					  &pass);
	zassert_equal(err, -EINVAL);
	zassert_equal(0U, _transmission_count);

	/* 160s pass with a 10s interval -> at least 15, capped at 3 */
	pass.duration = 160000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt,
					  &(struct hubble_sat_transmission_mode){
						  .interval_ms = 10000U,
						  .tx_count_max = 3U,
					  },
					  &pass);
	zassert_ok(err);
	zassert_equal(3U, _transmission_count);

	/* Application-defined mode (40s interval): 160s pass -> 4 or 5 */
	pass.duration = 160000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt,
					  &(struct hubble_sat_transmission_mode){
						  .interval_ms = 40000U,
						  .tx_count_max = UINT16_MAX,
					  },
					  &pass);
	zassert_ok(err);
	zassert_between_inclusive(_transmission_count, 4U, 5U);

	/* RELIABILITY_NORMAL (20s interval): 160s pass -> 8 or 9 */
	pass.duration = 160000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_NORMAL,
					  &pass);
	zassert_ok(err);
	zassert_between_inclusive(_transmission_count, 8U, 9U);

	/* RELIABILITY_HIGH (10s interval): 160s pass -> 15 to 18 */
	pass.duration = 160000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_HIGH,
					  &pass);
	zassert_ok(err);
	zassert_between_inclusive(_transmission_count, 15U, 18U);

	/* Shorter pass: 30s with NORMAL -> 2, not the 8 of a 160s window */
	pass.duration = 30000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_NORMAL,
					  &pass);
	zassert_ok(err);
	zassert_equal(2U, _transmission_count);

	/* Pass shorter than one interval -> one transmission */
	pass.duration = 5000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_NORMAL,
					  &pass);
	zassert_ok(err);
	zassert_equal(1U, _transmission_count);
}

ZTEST(sat_test, test_packet_sent_cb)
{
#ifdef CONFIG_HUBBLE_SAT_NETWORK_PACKET_SENT_CB
	int err;
	struct hubble_sat_packet pkt;
	struct hubble_sat_pass_info pass = {0};

	err = hubble_sat_packet_get(&pkt, NULL, 0);
	zassert_ok(err);

	/* RELIABILITY_NONE: one transmission, one call */
	_sent_cb_reset();
	_transmission_count = 0U;
	err = hubble_sat_packet_send(&pkt, HUBBLE_SAT_RELIABILITY_NONE);
	zassert_ok(err);
	zassert_equal(1U, _transmission_count);
	zassert_equal(1U, _sent_cb_count);
	zassert_true(_sent_cb_args_ok);
	zassert_equal_ptr(&pkt, _sent_cb_packet);
	zassert_equal(_board_channels[0], _sent_cb_channels[0]);

	/*
	 * 25s pass with HIGH (10s interval): the third transmission starts
	 * within 22s, the fourth after 27s -> 3 transmissions, 3 calls
	 */
	_sent_cb_reset();
	pass.duration = 25000U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_HIGH,
					  &pass);
	zassert_ok(err);
	zassert_equal(3U, _transmission_count);
	zassert_equal(3U, _sent_cb_count);
	zassert_true(_sent_cb_args_ok);
	zassert_equal_ptr(&pkt, _sent_cb_packet);

	/* Each call gets the frames of its own transmission */
	for (uint8_t i = 0U; i < 3U; i++) {
		zassert_equal(_board_channels[i], _sent_cb_channels[i]);
	}
	zassert_not_equal(_sent_cb_channels[0], _sent_cb_channels[1]);
	zassert_not_equal(_sent_cb_channels[1], _sent_cb_channels[2]);

	/* The third transmission fails: it does not invoke the callback */
	_sent_cb_reset();
	_fail_send = true;
	_fail_after = 2U;
	_transmission_count = 0U;
	err = hubble_sat_packet_pass_send(&pkt, HUBBLE_SAT_RELIABILITY_HIGH,
					  &pass);
	_fail_send = false;
	zassert_not_ok(err);
	zassert_equal(2U, _transmission_count);
	zassert_equal(2U, _sent_cb_count);
	zassert_true(_sent_cb_args_ok);

	/* Validate packets and frames before failure */
	zassert_equal_ptr(&pkt, _sent_cb_packet);
	for (uint8_t i = 0U; i < 2U; i++) {
		zassert_equal(_board_channels[i], _sent_cb_channels[i]);
	}
#else
	ztest_test_skip();
#endif
}

static void *sat_test_setup(void)
{
	int err;

	err = hubble_init(_unix_time, sat_key);
	zassert_ok(err);

	return NULL;
}

ZTEST_SUITE(sat_test, NULL, sat_test_setup, NULL, NULL, NULL);
