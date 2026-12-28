/*
 * Copyright (c) 2025 Hubble Network, Inc.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/storage/flash_map.h>

#include <zephyr/version.h>

#define NVS_PARTITION        storage_partition

#if KERNEL_VERSION_NUMBER >= ZEPHYR_VERSION(4, 4, 0)
#include <zephyr/kvss/nvs.h>

#define NVS_PARTITION_DEVICE PARTITION_DEVICE(NVS_PARTITION)
#define NVS_PARTITION_OFFSET PARTITION_OFFSET(NVS_PARTITION)

#else

#include <zephyr/fs/nvs.h>

#define NVS_PARTITION_DEVICE FIXED_PARTITION_DEVICE(NVS_PARTITION)
#define NVS_PARTITION_OFFSET FIXED_PARTITION_OFFSET(NVS_PARTITION)

#endif /* KERNEL_VERSION_NUMBER >= ZEPHYR_VERSION(4, 4, 0)  */

#include <hubble/port/crypto.h>
#include <hubble/port/sys.h>

#define SEQUENCE_COUNTER_ID  1U
#define NVS_SECTOR_COUNT     2U

/* Returned when no sequence number can be handed out safely. It is above
 * HUBBLE_MAX_SEQ_COUNTER, so the SDK refuses to advertise with it.
 */
#define SEQUENCE_COUNTER_INVALID (HUBBLE_MAX_SEQ_COUNTER + 1U)

static struct nvs_fs beacon_fs = {
	.flash_device = NVS_PARTITION_DEVICE,
	.offset = NVS_PARTITION_OFFSET,
};

static int beacon_nvs_init(void)
{
	int ret;
	struct flash_pages_info info;

	if (!device_is_ready(beacon_fs.flash_device)) {
		return 0;
	}

	ret = flash_get_page_info_by_offs(beacon_fs.flash_device,
					  beacon_fs.offset, &info);
	if (ret != 0) {
		return ret;
	}

	beacon_fs.sector_size = info.size;
	beacon_fs.sector_count = NVS_SECTOR_COUNT;

	return nvs_mount(&beacon_fs);
}

uint16_t hubble_sequence_counter_get(void)
{
	ssize_t ret;
	uint16_t counter = 0U;
	uint16_t next;

	ret = nvs_read(&beacon_fs, SEQUENCE_COUNTER_ID, &counter,
		       sizeof(counter));
	if (ret == -ENOENT) {
		counter = 0U;
	} else if (ret != sizeof(counter)) {
		/* Without the stored value, any number may already be in use */
		return SEQUENCE_COUNTER_INVALID;
	} else if (counter > HUBBLE_MAX_SEQ_COUNTER) {
		counter = 0U;
	}

	/* Store the next value before this one is used, so that a reset
	 * does not hand it out again.
	 */
	next = counter + 1U;
	ret = nvs_write(&beacon_fs, SEQUENCE_COUNTER_ID, &next, sizeof(next));
	if (ret < 0) {
		return SEQUENCE_COUNTER_INVALID;
	}

	return counter;
}

SYS_INIT(beacon_nvs_init, APPLICATION, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT);
