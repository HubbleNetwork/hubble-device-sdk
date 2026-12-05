/*
 * Copyright (c) 2026 HubbleNetwork
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <hubble/hubble.h>
#include <hubble/port/sys.h>
#include <hubble/port/crypto.h>

#include "hubble_priv.h"
#include "utils/macros.h"


#define _MESSAGE_SIZE  64U
#define _CONTEXT_SIZE  12U
#define _NONCE_SIZE    12U
#define _AUTH_TAG_SIZE 16U

enum hubble_key_label {
	HUBBLE_DEVICE_KEY,
	HUBBLE_NONCE_KEY,
	HUBBLE_ENCRYPTION_KEY,
	HUBBLE_CHALLENGE_KEY
};

enum hubble_value_label {
	HUBBLE_DEVICE_VALUE,
	HUBBLE_NONCE_VALUE,
	HUBBLE_ENCRYPTION_VALUE
};

static const void *master_key;

const void *hubble_internal_key_get(void)
{
	return master_key;
}

int hubble_key_set(const void *key)
{
	master_key = key;

	return 0;
}

#ifndef CONFIG_HUBBLE_NETWORK_SEQUENCE_NONCE_CUSTOM
uint16_t hubble_sequence_counter_get(void)
{
	/* Sequence number used to rotate keys */
	static uint16_t _sequence_number = 0U;

	if (_sequence_number > HUBBLE_MAX_SEQ_COUNTER) {
		_sequence_number = 0U;
	}

	return _sequence_number++;
}
#endif /* CONFIG_HUBBLE_NETWORK_SEQUENCE_NONCE_CUSTOM */

/**
 * Returns true if the time_counter and seq_no are unique (not reused)
 * or false otherwise.
 * This assumes that the sequence is incremental. Wrapping is allowed.
 */
bool hubble_internal_nonce_values_check(uint32_t time_counter, uint16_t seq_no)
{
#ifdef CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK
	static bool _check_initialized;
	/* Set when the start of the current time counter period happens,
	 * so sequence numbers below the daily reference are invalid.
	 */
	static bool _check_wrap_allowed;
	static bool _check_seq_no_wrapped;
	static uint32_t _check_time_counter;
	static uint16_t _check_seq_no;
	static uint16_t _check_seq_daily_reference_no;

	if (seq_no > HUBBLE_MAX_SEQ_COUNTER) {
		return false;
	}

	/* Time counter changed, any sequence number is valid.
	 * We just need to update our daily reference for checking for
	 * sequence wrapper.
	 */
	if (!_check_initialized || (_check_time_counter != time_counter)) {
#ifdef CONFIG_HUBBLE_COUNTER_SOURCE_DEVICE_UPTIME
		/* Uptime is monotonic, every change is a step forward. */
		bool forward = true;
#else
		bool forward = time_counter > _check_time_counter;
#endif

		/* After a boot, or when time moved backwards, the device
		 * joins the period midway: values below the reference may
		 * already have been used, so a wrap must not be accepted.
		 */
		_check_wrap_allowed = _check_initialized && forward;
		_check_seq_daily_reference_no = seq_no;
		_check_seq_no_wrapped = false;
		_check_time_counter = time_counter;
		_check_seq_no = seq_no;
		_check_initialized = true;
		return true;
	}

	if (_check_seq_no == seq_no) {
		return false;
	}

	if (seq_no < _check_seq_no) {
		/* A second wrap within the same time counter means every
		 * value has been used.
		 */
		if (_check_seq_no_wrapped) {
			return false;
		}
		_check_seq_no_wrapped = true;
	}

	/* After wrapping, only values below the first one used with the
	 * current time counter are still unused, and only if that first
	 * value was really the start of the period.
	 */
	if (_check_seq_no_wrapped &&
	    (!_check_wrap_allowed || (seq_no >= _check_seq_daily_reference_no))) {
		return false;
	}

	_check_seq_no = seq_no;

#else
	(void)time_counter;
	(void)seq_no;
#endif /* CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK */
	return true;
}

int hubble_internal_sequence_acquire(uint32_t time_counter, uint16_t *seq_no)
{
	int ret = 0;

	/* Allocate the sequence number and validate the nonce as a single
	 * critical section. Doing both under the lock prevents two concurrent
	 * callers from being handed the same sequence number.
	 */
	hubble_lock();

	*seq_no = hubble_sequence_counter_get();
	if (!hubble_internal_nonce_values_check(time_counter, *seq_no)) {
		ret = -EPERM;
	}

	hubble_unlock();

	return ret;
}

static int _kbkdf_counter(const uint8_t *key, const char *label, size_t label_len,
			  bool hubble_key, const uint8_t *context,
			  size_t context_len, uint8_t *output, size_t olen)
{
	int ret = 0;
	uint8_t prf_output[HUBBLE_AES_BLOCK_SIZE];
	uint8_t message[_MESSAGE_SIZE];
	uint32_t counter = 1U;
	uint32_t total = 0U;
	uint8_t separation_byte = 0x00;
	size_t message_length;

	/* Check each length first so that the sum below cannot wrap */
	if ((label_len >= sizeof(message)) || (context_len >= sizeof(message))) {
		ret = -EINVAL;
		goto exit;
	}

	/* Message format: Counter + Label + Context + Length (in bits) */
	message_length = sizeof(counter) + label_len + sizeof(separation_byte) +
			 context_len + sizeof(uint32_t);

	/* Check for message length overflow */
	if (message_length >= sizeof(message)) {
		ret = -EINVAL;
		goto exit;
	}

	/* Prepare the message with Label, Context, and bit size */

	/* Copy label after the counter */
	memcpy((message + sizeof(counter)), label, label_len);
	/* Separation byte (as defined by the standard) */
	message[sizeof(counter) + label_len] = separation_byte;
	/* Copy the context */
	memcpy((message + sizeof(counter) + label_len + sizeof(separation_byte)),
	       context, context_len);
	/* Length in bits at the end */
	memcpy((message + sizeof(counter) + label_len +
		sizeof(separation_byte) + context_len),
	       (uint8_t *)&(uint32_t){
		       HUBBLE_CPU_TO_BE32(olen * HUBBLE_BITS_PER_BYTE)},
	       sizeof(uint32_t));

	while (total < olen) {
		size_t remaining = olen - total;

		/* Insert counter into the message */
		memcpy(message,
		       (uint8_t *)&(uint32_t){HUBBLE_CPU_TO_BE32(counter)},
		       sizeof(counter));

#ifdef CONFIG_HUBBLE_NETWORK_CRYPTO_PSA_USE_KEY_ID
		/* Perform AES-CMAC with the key and the prepared message */
		if (hubble_key) {
			ret = hubble_crypto_key_id_cmac(
				key, message, message_length, prf_output);
		} else {
			ret = hubble_crypto_cmac(key, message, message_length,
						 prf_output);
		}
#else
		(void)hubble_key;
		ret = hubble_crypto_cmac(key, message, message_length,
					 prf_output);
#endif

		if (ret != 0) {
			goto exit;
		}

		/* Copy the output */
		if (remaining > HUBBLE_AES_BLOCK_SIZE) {
			remaining = HUBBLE_AES_BLOCK_SIZE;
		}

		memcpy(output + total, prf_output, remaining);
		total += remaining;
		counter++;
	}

exit:
	/* Clear sensitive information */
	hubble_crypto_zeroize(prf_output, sizeof(prf_output));
	hubble_crypto_zeroize(message, sizeof(message));
	if (ret != 0) {
		/* Do not leave a partially derived value behind */
		hubble_crypto_zeroize(output, olen);
	}

	return ret;
}

/**
 * Writes the decimal representation of @p value into @p out.
 * The output is not NUL terminated.
 *
 * Returns the number of digits written.
 */
static size_t _uint_to_digits(uint32_t value, uint8_t *out)
{
	uint8_t digits[_CONTEXT_SIZE];
	size_t len = 0U;

	do {
		digits[len] = (uint8_t)('0' + (value % 10U));
		len++;
		value /= 10U;
	} while (value != 0U);

	for (size_t i = 0U; i < len; i++) {
		out[i] = digits[len - 1U - i];
	}

	return len;
}

static int _derived_key_get(enum hubble_key_label label, uint32_t counter,
			    uint8_t output_key[CONFIG_HUBBLE_KEY_SIZE])
{
	int err = 0;
	uint8_t context[_CONTEXT_SIZE];
	size_t context_len = _uint_to_digits(counter, context);

	switch (label) {
	case HUBBLE_DEVICE_KEY:
		err = _kbkdf_counter(master_key, "DeviceKey", strlen("DeviceKey"),
				     true, context, context_len, output_key,
				     CONFIG_HUBBLE_KEY_SIZE);
		break;
	case HUBBLE_NONCE_KEY:
		err = _kbkdf_counter(master_key, "NonceKey", strlen("NonceKey"),
				     true, context, context_len, output_key,
				     CONFIG_HUBBLE_KEY_SIZE);
		break;
	case HUBBLE_ENCRYPTION_KEY:
		err = _kbkdf_counter(master_key, "EncryptionKey",
				     strlen("EncryptionKey"), true, context,
				     context_len, output_key,
				     CONFIG_HUBBLE_KEY_SIZE);
		break;
	case HUBBLE_CHALLENGE_KEY:
		err = _kbkdf_counter(master_key, "ChallengeKey",
				     strlen("ChallengeKey"), true, context,
				     context_len, output_key,
				     CONFIG_HUBBLE_KEY_SIZE);
		break;
	default:
		err = -EINVAL;
		break;
	}

	return err;
}

static int _derived_value_get(enum hubble_value_label label,
			      uint32_t time_counter, uint16_t seq_no,
			      uint8_t *output_value, size_t output_len)
{
	int ret = 0;
	uint8_t context[_CONTEXT_SIZE];
	uint8_t derived_key[CONFIG_HUBBLE_KEY_SIZE] = {0};
	size_t context_len = _uint_to_digits(seq_no, context);

	switch (label) {
	case HUBBLE_DEVICE_VALUE:
		ret = _derived_key_get(HUBBLE_DEVICE_KEY, time_counter,
				       derived_key);
		if (ret != 0) {
			goto exit;
		}
		ret = _kbkdf_counter(derived_key, "DeviceID",
				     strlen("DeviceID"), false, context,
				     context_len, output_value, output_len);
		break;
	case HUBBLE_NONCE_VALUE:
		ret = _derived_key_get(HUBBLE_NONCE_KEY, time_counter,
				       derived_key);
		if (ret != 0) {
			goto exit;
		}
		ret = _kbkdf_counter(derived_key, "Nonce", strlen("Nonce"),
				     false, context, context_len, output_value,
				     output_len);
		break;
	case HUBBLE_ENCRYPTION_VALUE:
		ret = _derived_key_get(HUBBLE_ENCRYPTION_KEY, time_counter,
				       derived_key);
		if (ret != 0) {
			goto exit;
		}
		ret = _kbkdf_counter(derived_key, "Key", strlen("Key"), false,
				     context, context_len, output_value,
				     output_len);
		break;
	default:
		ret = -EINVAL;
		break;
	}

exit:
	hubble_crypto_zeroize(derived_key, sizeof(derived_key));
	return ret;
}

int hubble_internal_device_id_get(uint8_t *device_id, size_t device_id_len,
				  uint32_t counter)
{
	return _derived_value_get(HUBBLE_DEVICE_VALUE, counter, 0, device_id,
				  device_id_len);
}

int hubble_internal_challenge_response_get(
	uint32_t counter, const uint8_t *challenge, size_t challenge_len,
	uint8_t *response, size_t response_len)
{
	int err;
	uint8_t challenge_key[CONFIG_HUBBLE_KEY_SIZE] = {0};

	err = _derived_key_get(HUBBLE_CHALLENGE_KEY, counter, challenge_key);
	if (err == 0) {
		err = _kbkdf_counter(challenge_key, "Response",
				     strlen("Response"), false, challenge,
				     challenge_len, response, response_len);
	}

	hubble_crypto_zeroize(challenge_key, sizeof(challenge_key));

	return err;
}

int hubble_internal_data_encrypt(uint32_t counter, uint16_t seq_no,
				 const uint8_t *input, size_t input_len,
				 uint8_t *out, uint8_t *tag, size_t tag_len)
{
	int err;
	uint8_t auth_tag[_AUTH_TAG_SIZE] = {0};
	uint8_t encryption_key[CONFIG_HUBBLE_KEY_SIZE] = {0};
	uint8_t nonce_counter[HUBBLE_NONCE_BUFFER_SIZE] = {0};

	err = _derived_value_get(HUBBLE_NONCE_VALUE, counter, seq_no,
				 nonce_counter, _NONCE_SIZE);
	if (err != 0) {
		goto exit;
	}

	err = _derived_value_get(HUBBLE_ENCRYPTION_VALUE, counter, seq_no,
				 encryption_key, sizeof(encryption_key));
	if (err != 0) {
		goto exit;
	}

	err = hubble_crypto_aes_ctr(encryption_key, nonce_counter, input,
				    input_len, out);
	if (err != 0) {
		goto exit;
	}

	err = hubble_crypto_cmac(encryption_key, out, input_len, auth_tag);
	if (err != 0) {
		goto exit;
	}

	memcpy(tag, auth_tag, tag_len);

exit:
	hubble_crypto_zeroize(auth_tag, sizeof(auth_tag));
	hubble_crypto_zeroize(encryption_key, sizeof(encryption_key));
	hubble_crypto_zeroize(nonce_counter, sizeof(nonce_counter));
	return err;
}
