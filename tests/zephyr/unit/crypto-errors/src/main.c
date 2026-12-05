/*
 * Copyright (c) 2026 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <hubble/hubble.h>
#include <hubble/port/crypto.h>

#include <zephyr/ztest.h>

#include "hubble_priv.h"

/* Every CMAC output of the fake provider is filled with this byte */
#define CMAC_FILL  0xa5U

/* CMAC blocks needed to derive one key */
#define KEY_BLOCKS (CONFIG_HUBBLE_KEY_SIZE / HUBBLE_AES_BLOCK_SIZE)

static const uint8_t master_key[CONFIG_HUBBLE_KEY_SIZE];

/* CMAC call that fails, counting from 1; 0 never fails */
static unsigned int cmac_fail_at;
static unsigned int cmac_calls;

/*
 * Crypto provider (CONFIG_HUBBLE_NETWORK_CRYPTO_CUSTOM) that fails one
 * chosen CMAC call, so the error paths of the key derivation can be
 * exercised.
 */
void hubble_crypto_zeroize(void *buf, size_t len)
{
	volatile uint8_t *p = buf;

	while (len-- > 0U) {
		*p++ = 0U;
	}
}

int hubble_crypto_init(void)
{
	return 0;
}

int hubble_crypto_aes_ctr(const uint8_t key[CONFIG_HUBBLE_KEY_SIZE],
			  uint8_t nonce_counter[HUBBLE_NONCE_BUFFER_SIZE],
			  const uint8_t *data, size_t len, uint8_t *output)
{
	ARG_UNUSED(key);
	ARG_UNUSED(nonce_counter);

	if (len > 0U) {
		memcpy(output, data, len);
	}

	return 0;
}

int hubble_crypto_cmac(const uint8_t key[CONFIG_HUBBLE_KEY_SIZE],
		       const uint8_t *data, size_t len,
		       uint8_t output[HUBBLE_AES_BLOCK_SIZE])
{
	ARG_UNUSED(key);
	ARG_UNUSED(data);
	ARG_UNUSED(len);

	cmac_calls++;
	if (cmac_calls == cmac_fail_at) {
		return -EIO;
	}

	memset(output, CMAC_FILL, HUBBLE_AES_BLOCK_SIZE);

	return 0;
}

int hubble_crypto_key_id_cmac(const void *key_id, const uint8_t *data,
			      size_t len, uint8_t output[HUBBLE_AES_BLOCK_SIZE])
{
	ARG_UNUSED(key_id);

	return hubble_crypto_cmac(NULL, data, len, output);
}

static bool all_bytes_equal(const uint8_t *buf, size_t len, uint8_t value)
{
	for (size_t i = 0U; i < len; i++) {
		if (buf[i] != value) {
			return false;
		}
	}

	return true;
}

static void crypto_errors_before(void *fixture)
{
	ARG_UNUSED(fixture);

	cmac_calls = 0U;
	cmac_fail_at = 0U;
	zassert_ok(hubble_key_set(master_key));
}

ZTEST(crypto_errors, test_kdf_output_on_success)
{
	uint8_t challenge[HUBBLE_AES_BLOCK_SIZE] = {0};
	uint8_t response[2 * HUBBLE_AES_BLOCK_SIZE] = {0};

	zassert_ok(hubble_internal_challenge_response_get(
		1U, challenge, sizeof(challenge), response, sizeof(response)));
	zassert_true(all_bytes_equal(response, sizeof(response), CMAC_FILL));
}

ZTEST(crypto_errors, test_kdf_failure_clears_partial_output)
{
	uint8_t challenge[HUBBLE_AES_BLOCK_SIZE] = {0};
	uint8_t response[2 * HUBBLE_AES_BLOCK_SIZE];

	/* Let the challenge key derivation and the first response block
	 * succeed, then fail the second response block.
	 */
	cmac_fail_at = KEY_BLOCKS + 2U;
	memset(response, 0x5a, sizeof(response));

	zassert_equal(hubble_internal_challenge_response_get(
			      1U, challenge, sizeof(challenge), response,
			      sizeof(response)),
		      -EIO);
	zassert_equal(cmac_calls, cmac_fail_at);
	zassert_true(all_bytes_equal(response, sizeof(response), 0U),
		     "partially derived response left in the output buffer");
}

ZTEST(crypto_errors, test_encrypt_failure_leaves_tag_untouched)
{
	const uint8_t input[4] = {1, 2, 3, 4};
	uint8_t out[sizeof(input)];
	uint8_t tag[4];

	/* Nonce key and nonce, encryption key and per packet key succeed,
	 * the CMAC over the ciphertext fails.
	 */
	cmac_fail_at = KEY_BLOCKS + 1U + KEY_BLOCKS + KEY_BLOCKS + 1U;
	memset(tag, 0x5a, sizeof(tag));

	zassert_equal(hubble_internal_data_encrypt(1U, 0U, input, sizeof(input),
						   out, tag, sizeof(tag)),
		      -EIO);
	zassert_equal(cmac_calls, cmac_fail_at);
	zassert_true(all_bytes_equal(tag, sizeof(tag), 0x5a));
}

ZTEST_SUITE(crypto_errors, NULL, NULL, crypto_errors_before, NULL, NULL);
