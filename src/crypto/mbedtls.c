/*
 * Copyright (c) 2024 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <mbedtls/aes.h>
#include <mbedtls/cmac.h>

#include <hubble/ble.h>
#include <hubble/port/sys.h>
#include <hubble/port/crypto.h>

#define _STREAM_BLOCK_LEN 16

#if defined(CONFIG_HUBBLE_NETWORK_KEY_256)
#define CIPHER_TYPE MBEDTLS_CIPHER_AES_256_ECB
#elif defined(CONFIG_HUBBLE_NETWORK_KEY_128)
#define CIPHER_TYPE MBEDTLS_CIPHER_AES_128_ECB
#else
#error "Invalid Hubble Key size"
#endif

static int _mbedtls_err_to_errno(int err)
{
	int ret = -EIO;

	switch (err) {
	case 0:
		ret = 0;
		break;
	case MBEDTLS_ERR_AES_INVALID_KEY_LENGTH:
	case MBEDTLS_ERR_AES_BAD_INPUT_DATA:
	case MBEDTLS_ERR_CIPHER_BAD_INPUT_DATA:
		ret = -EINVAL;
		break;
	case MBEDTLS_ERR_CIPHER_ALLOC_FAILED:
		ret = -ENOMEM;
		break;
	case MBEDTLS_ERR_CIPHER_FEATURE_UNAVAILABLE:
		ret = -ENOTSUP;
		break;
	default:
		break;
	}

	return ret;
}

int hubble_crypto_cmac(const uint8_t key[CONFIG_HUBBLE_KEY_SIZE],
		       const uint8_t *data, size_t len,
		       uint8_t output[HUBBLE_AES_BLOCK_SIZE])
{
	int ret;
	mbedtls_cipher_context_t ctx;
	const mbedtls_cipher_info_t *cipher_info;

	/* Initialize CMAC context */
	mbedtls_cipher_init(&ctx);

	/* Get cipher info for AES-256 ECB (Electronic Codebook) mode */
	cipher_info = mbedtls_cipher_info_from_type(CIPHER_TYPE);
	if (cipher_info == NULL) {
		ret = MBEDTLS_ERR_CIPHER_FEATURE_UNAVAILABLE;
		goto exit;
	}

	/* Setup the CMAC context with AES ECB */
	ret = mbedtls_cipher_setup(&ctx, cipher_info);
	if (ret) {
		goto exit;
	}

	ret = mbedtls_cipher_cmac_starts(&ctx, key, HUBBLE_KEY_SIZE_BITS);
	if (ret) {
		goto exit;
	}

	/* Mbed TLS rejects a NULL input even when it is empty, while the CMAC
	 * of an empty message is well defined.
	 */
	if (len > 0U) {
		ret = mbedtls_cipher_cmac_update(&ctx, data, len);
		if (ret != 0) {
			goto exit;
		}
	}

	ret = mbedtls_cipher_cmac_finish(&ctx, output);
	if (ret != 0) {
		goto exit;
	}

exit:
	mbedtls_cipher_free(&ctx);
	return _mbedtls_err_to_errno(ret);
}

int hubble_crypto_aes_ctr(const uint8_t key[CONFIG_HUBBLE_KEY_SIZE],
			  uint8_t nonce_counter[HUBBLE_NONCE_BUFFER_SIZE],
			  const uint8_t *data, size_t len, uint8_t *output)
{
	int ret;
	size_t nc_off = 0;
	mbedtls_aes_context aes_ctx;
	uint8_t stream_block[_STREAM_BLOCK_LEN] = {0};

	/* No data to encrypt */
	if (len == 0) {
		return 0;
	}

	/* Initialize AES context */
	mbedtls_aes_init(&aes_ctx);

	/* Set the AES key */
	ret = mbedtls_aes_setkey_enc(&aes_ctx, key, HUBBLE_KEY_SIZE_BITS);
	if (ret) {
		goto key_error;
	}

	ret = mbedtls_aes_crypt_ctr(&aes_ctx, len, &nc_off, nonce_counter,
				    stream_block, data, output);
	if (ret != 0) {
		goto crypt_ctr_error;
	}

crypt_ctr_error:
	mbedtls_platform_zeroize(stream_block, sizeof(stream_block));
key_error:
	mbedtls_aes_free(&aes_ctx);

	return _mbedtls_err_to_errno(ret);
}

void hubble_crypto_zeroize(void *buf, size_t len)
{
	mbedtls_platform_zeroize(buf, len);
}

int hubble_crypto_init(void)
{
	return 0;
}
