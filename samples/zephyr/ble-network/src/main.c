/*
 * Copyright (c) 2024 Hubble Network, Inc.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <hubble/hubble.h>

#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/shell/shell.h>

#include <zephyr/app_version.h>

#include <stdlib.h>

LOG_MODULE_REGISTER(main, CONFIG_APP_LOG_LEVEL);
K_SEM_DEFINE(app_sem, 0, 1);
K_SEM_DEFINE(key_sem, 0, 1);

// Buffer used for Hubble data
// Encrypted data will go in here for the advertisement.
#define HUBBLE_USER_BUFFER_LEN 31
static uint8_t _hubble_user_buffer[HUBBLE_USER_BUFFER_LEN];

/* Converts milliseconds to advertising interval units of 0.625 ms. */
#define MS_TO_ADV_INTERVAL(_ms) ((_ms) * 1000U / 625U)

#define ADV_INTERVAL_MIN_MS     1000U
#define ADV_INTERVAL_MAX_MS     1200U

static uint8_t master_key[CONFIG_HUBBLE_KEY_SIZE];
static uint64_t unix_time;
static int sum;
static int chunk_element;
/* Two hex digits and the terminator strtoul() needs */
static char chunk[3];
static uint16_t app_adv_uuids = HUBBLE_BLE_UUID;
static struct bt_data app_ad[2] = {
	BT_DATA(BT_DATA_UUID16_ALL, &app_adv_uuids, sizeof(app_adv_uuids)),
	{},
};


static inline bool is_hexchar(uint8_t data)
{
	return (data >= 0x30 && data <= 0x39) ||
	       (data >= 0x61 && data <= 0x66) || (data >= 0x41 && data <= 0x46);
}

#define CHAR_CAN 0x18 /* ctrl-x */
#define CHAR_DC1 0x11 /* ctrl-q */

static void bypass_cb(const struct shell *sh, uint8_t *recv, size_t len,
		      void *user_data)
{
	/* Last character seen, the escape sequence can span two chunks */
	static uint8_t prev;

	ARG_UNUSED(user_data);

	/* A chunk can hold many characters: when the key is sent in one go,
	 * every character of it arrives here, along with the escape.
	 */
	for (size_t i = 0; i < len; i++) {
		uint8_t c = recv[i];

		if ((prev == CHAR_CAN) && (c == CHAR_DC1)) {
			prev = 0U;
			shell_set_bypass(sh, NULL, NULL);

			if (sum != sizeof(master_key)) {
				shell_print(sh,
					    "Expected %d key bytes, got %d. "
					    "Run key again.",
					    (int)sizeof(master_key), sum);
				return;
			}

			shell_print(sh, "Number of bytes read: %d", sum);
			k_sem_give(&key_sem);

			return;
		}
		prev = c;

		if (!is_hexchar(c)) {
			continue;
		}

		/* The key buffer is full, drop everything else. */
		if (sum >= sizeof(master_key)) {
			prev = 0U;
			shell_print(sh, "Given key is too big !");
			shell_set_bypass(sh, NULL, NULL);
			return;
		}

		chunk[chunk_element] = (char)c;
		chunk_element++;

		if (chunk_element == 2) {
			master_key[sum] = (uint8_t)strtoul(chunk, NULL, 16);
			sum++;
			chunk_element = 0;
		}
	}
}

#undef CHAR_CAN
#undef CHAR_DC1

static int cmd_key(const struct shell *sh, size_t argc, char **argv, void *data)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	ARG_UNUSED(data);

	shell_print(sh, "Please transmit the key through the serial. e.g: "
			"xxd -p key > /dev/ttyX\n"
			"Loading...\npress ctrl-x ctrl-q to escape");

	chunk_element = 0;
	sum = 0;

	shell_set_bypass(sh, bypass_cb, NULL);

	return 0;
}

static int cmd_time(const struct shell *sh, size_t argc, char **argv, void *data)
{
	int ret = 0;
	static bool give_sem = true;

	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(data);

	unix_time = atoll(argv[1]);

	if (give_sem) {
		k_sem_give(&app_sem);
		give_sem = false;
	} else {
		ret = hubble_time_set(unix_time);
	}

	return ret;
}

static int cmd_data(const struct shell *sh, size_t argc, char **argv, void *data)
{
	size_t out_len = HUBBLE_USER_BUFFER_LEN;
	int err = hubble_ble_advertise_get((const uint8_t *)argv[1],
					   strlen(argv[1]), _hubble_user_buffer,
					   &out_len);
	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(data);

	if (err != 0) {
		LOG_ERR("Failed to get the advertisement data (err=%d)", err);
		return err;
	}

	app_ad[1].data_len = out_len;
	app_ad[1].type = BT_DATA_SVC_DATA16;
	app_ad[1].data = _hubble_user_buffer;

	LOG_DBG("Updating advertisement data (len %d bytes)", out_len);

	return bt_le_adv_update_data(app_ad, ARRAY_SIZE(app_ad), NULL, 0);
}


SHELL_CMD_REGISTER(key, NULL, "Set Hubble Network key", cmd_key);
SHELL_CMD_ARG_REGISTER(time, NULL, "Set Unix time", cmd_time, 2, 0);
SHELL_CMD_ARG_REGISTER(data, NULL, "Set data to advertise", cmd_data, 2, 0);

int main(void)
{
	int err = 0;

	LOG_DBG("Hubble Network Sample %s", APP_VERSION_STRING);

	printk("Insert key and unix_time time to start. Type help for more "
	       "information.\n");

	/* Lets wait for the user to set Unix Epoch time and Key*/
	k_sem_take(&key_sem, K_FOREVER);
	k_sem_take(&app_sem, K_FOREVER);

	LOG_DBG("Key and Unix Epoch time set");

	err = hubble_init(unix_time, master_key);
	if (err != 0) {
		LOG_ERR("Failed to initialize Hubble BLE Network");
		return err;
	}

	/* Synchrounosly initialize the Bluetooth subsystem. */
	err = bt_enable(NULL);
	if (err != 0) {
		LOG_ERR("Bluetooth init failed (err %d)", err);
		return err;
	}

	err = bt_le_adv_start(
		BT_LE_ADV_PARAM(BT_LE_ADV_OPT_USE_NRPA,
				MS_TO_ADV_INTERVAL(ADV_INTERVAL_MIN_MS),
				MS_TO_ADV_INTERVAL(ADV_INTERVAL_MAX_MS), NULL),
		NULL, 0, NULL, 0);
	if (err != 0) {
		LOG_ERR("Bluetooth advertisement failed (err %d)", err);
		goto end;
	}

	return 0;

end:
	(void)bt_disable();
	return err;
}
