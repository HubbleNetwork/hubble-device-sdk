/*
 * Copyright (c) 2026 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <string.h>

#include <hubble/port/crypto.h>

#if defined(CONFIG_HUBBLE_NETWORK_CRYPTO_PSA)
#include <psa/crypto.h>
#endif

#include <zephyr/ztest.h>

/*
 * Known answer tests for the crypto provider. The CMAC values are the
 * NIST SP 800-38B examples and the CTR values the NIST SP 800-38A F.5
 * examples for the key size the build selects.
 */
#if defined(CONFIG_HUBBLE_NETWORK_KEY_256)
static const uint8_t key[CONFIG_HUBBLE_KEY_SIZE] = {
	0x60, 0x3d, 0xeb, 0x10, 0x15, 0xca, 0x71, 0xbe, 0x2b, 0x73, 0xae,
	0xf0, 0x85, 0x7d, 0x77, 0x81, 0x1f, 0x35, 0x2c, 0x07, 0x3b, 0x61,
	0x08, 0xd7, 0x2d, 0x98, 0x10, 0xa3, 0x09, 0x14, 0xdf, 0xf4,
};

static const uint8_t cmac_empty[HUBBLE_AES_BLOCK_SIZE] = {
	0x02, 0x89, 0x62, 0xf6, 0x1b, 0x7b, 0xf8, 0x9e,
	0xfc, 0x6b, 0x55, 0x1f, 0x46, 0x67, 0xd9, 0x83,
};

static const uint8_t cmac_block[HUBBLE_AES_BLOCK_SIZE] = {
	0x28, 0xa7, 0x02, 0x3f, 0x45, 0x2e, 0x8f, 0x82,
	0xbd, 0x4b, 0xf2, 0x8d, 0x8c, 0x37, 0xc3, 0x5c,
};

static const uint8_t ctr_block[HUBBLE_AES_BLOCK_SIZE] = {
	0x60, 0x1e, 0xc3, 0x13, 0x77, 0x57, 0x89, 0xa5,
	0xb7, 0xa7, 0xf5, 0x04, 0xbb, 0xf3, 0xd2, 0x28,
};
#else
static const uint8_t key[CONFIG_HUBBLE_KEY_SIZE] = {
	0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
	0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c,
};

static const uint8_t cmac_empty[HUBBLE_AES_BLOCK_SIZE] = {
	0xbb, 0x1d, 0x69, 0x29, 0xe9, 0x59, 0x37, 0x28,
	0x7f, 0xa3, 0x7d, 0x12, 0x9b, 0x75, 0x67, 0x46,
};

static const uint8_t cmac_block[HUBBLE_AES_BLOCK_SIZE] = {
	0x07, 0x0a, 0x16, 0xb4, 0x6b, 0x4d, 0x41, 0x44,
	0xf7, 0x9b, 0xdd, 0x9d, 0xd0, 0x4a, 0x28, 0x7c,
};

static const uint8_t ctr_block[HUBBLE_AES_BLOCK_SIZE] = {
	0x87, 0x4d, 0x61, 0x91, 0xb6, 0x20, 0xe3, 0x26,
	0x1b, 0xef, 0x68, 0x64, 0x99, 0x0d, 0xb6, 0xce,
};
#endif

static const uint8_t message[HUBBLE_AES_BLOCK_SIZE] = {
	0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
	0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
};

static const uint8_t initial_counter[HUBBLE_NONCE_BUFFER_SIZE] = {
	0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7,
	0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff,
};

static void *crypto_provider_setup(void)
{
	zassert_ok(hubble_crypto_init());

	return NULL;
}

ZTEST(crypto_provider, test_cmac_one_block)
{
	uint8_t mac[HUBBLE_AES_BLOCK_SIZE];

	zassert_ok(hubble_crypto_cmac(key, message, sizeof(message), mac));
	zassert_mem_equal(mac, cmac_block, sizeof(mac));
}

ZTEST(crypto_provider, test_cmac_empty_message)
{
	uint8_t mac[HUBBLE_AES_BLOCK_SIZE];

	zassert_ok(hubble_crypto_cmac(key, message, 0, mac));
	zassert_mem_equal(mac, cmac_empty, sizeof(mac));
}

ZTEST(crypto_provider, test_cmac_empty_message_null_data)
{
	uint8_t mac[HUBBLE_AES_BLOCK_SIZE];

	zassert_ok(hubble_crypto_cmac(key, NULL, 0, mac));
	zassert_mem_equal(mac, cmac_empty, sizeof(mac));
}

ZTEST(crypto_provider, test_aes_ctr_one_block)
{
	uint8_t nonce_counter[HUBBLE_NONCE_BUFFER_SIZE];
	uint8_t out[HUBBLE_AES_BLOCK_SIZE];

	memcpy(nonce_counter, initial_counter, sizeof(nonce_counter));
	zassert_ok(hubble_crypto_aes_ctr(key, nonce_counter, message,
					 sizeof(message), out));
	zassert_mem_equal(out, ctr_block, sizeof(out));
}

ZTEST(crypto_provider, test_aes_ctr_empty_input)
{
	uint8_t nonce_counter[HUBBLE_NONCE_BUFFER_SIZE];
	uint8_t out[1] = {0xa5};

	memcpy(nonce_counter, initial_counter, sizeof(nonce_counter));
	zassert_ok(hubble_crypto_aes_ctr(key, nonce_counter, NULL, 0, out));
	zassert_equal(out[0], 0xa5, "output written for an empty input");
}

#if defined(CONFIG_HUBBLE_NETWORK_CRYPTO_PSA)
ZTEST(crypto_provider, test_key_id_cmac_unaligned_id)
{
	psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t id;
	uint8_t id_buf[sizeof(psa_key_id_t) + 1U];
	uint8_t mac[HUBBLE_AES_BLOCK_SIZE];
	int err;

	psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
	psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
	psa_set_key_algorithm(&attributes, PSA_ALG_CMAC);
	psa_set_key_bits(&attributes, HUBBLE_KEY_SIZE_BITS);
	zassert_equal(psa_import_key(&attributes, key, sizeof(key), &id),
		      PSA_SUCCESS);

	/* Hand the identifier over at an odd address */
	memcpy(&id_buf[1], &id, sizeof(id));
	err = hubble_crypto_key_id_cmac(&id_buf[1], message, sizeof(message),
					mac);
	(void)psa_destroy_key(id);

	zassert_ok(err);
	zassert_mem_equal(mac, cmac_block, sizeof(mac));
}
#endif /* CONFIG_HUBBLE_NETWORK_CRYPTO_PSA */

ZTEST_SUITE(crypto_provider, NULL, crypto_provider_setup, NULL, NULL, NULL);
