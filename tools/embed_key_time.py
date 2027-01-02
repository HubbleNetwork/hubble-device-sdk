#!/usr/bin/env python3
#
# Copyright (c) 2025 Hubble Network, Inc.
#
# SPDX-License-Identifier: Apache-2.0

import argparse
import base64
import sys
import time

# CONFIG_HUBBLE_KEY_SIZE is either 16 (AES-128) or 32 (AES-256) bytes
VALID_KEY_SIZES = (16, 32)

KEY_TEMPLATE = """
/*
 * This file contents was automatically generated.
 */
#define HUBBLE_KEY_SET 1

static uint8_t master_key[CONFIG_HUBBLE_KEY_SIZE] = {key};
"""

UNIX_TIME_TEMPLATE = """
/*
 * This file contents was automatically generated.
 */
#define HUBBLE_UNIX_TIME_SET 1

static uint64_t unix_time = {unix_time};
"""


def check_key_size(key: str, key_data: bytearray, encoded: bool) -> None:
    """
    Exit with an error unless the key is 16 or 32 bytes long.

    A shorter key would be zero-padded to CONFIG_HUBBLE_KEY_SIZE in key.c
    without any warning, so the device would run with a wrong key.
    """
    if len(key_data) in VALID_KEY_SIZES:
        return

    hint = ""
    if not encoded:
        try:
            decoded = base64.b64decode(bytes(key_data).strip(), validate=True)
            if len(decoded) in VALID_KEY_SIZES:
                hint = " The file holds a base64 encoded key: pass -b."
        except ValueError:
            pass

    sys.exit(f"error: {key}: the key is {len(key_data)} bytes, expected 16 or 32.{hint}")


def provision_data(key: str, encoded: bool, path: str, dry: bool) -> None:
    with open(key, "rb") as f:
        key_data = bytearray(f.read())
        if encoded:
            try:
                key_data = bytearray(base64.b64decode(key_data))
            except ValueError as e:
                sys.exit(f"error: {key}: not a base64 encoded key ({e})")

    check_key_size(key, key_data, encoded)

    key_hex = "{" + ", ".join([hex(x) for x in key_data]) + "}"
    unix_time_ms = str(int(time.time() * 1000))

    if dry:
        print(f"static uint8_t master_key[CONFIG_HUBBLE_KEY_SIZE] = {key_hex}")
        print(f"static uint64_t unix_time = {unix_time_ms}")
        return

    with open(path + "/key.c", "w") as f:
        f.write(KEY_TEMPLATE.format(key=key_hex))

    with open(path + "/time.c", "w") as f:
        f.write(UNIX_TIME_TEMPLATE.format(unix_time=unix_time_ms))


def parse_args() -> None:
    """
    Embed key & unix_time into the fw.

    This is a simple script to provision a key and unix_time into a device
    for test purpose.

    usage: provisioning-key.py [-h] [-b] key
    """

    global args

    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        allow_abbrev=False,
    )

    parser.add_argument("key", help="The key to provision")
    parser.add_argument(
        "-b", "--base64", help="The key is encoded in base64", action='store_true', default=False
    )
    parser.add_argument(
        "-o", "--output-dir", help="Path where time and key will be generated", default="."
    )
    parser.add_argument(
        "-d",
        "--dry-run",
        help="Just print the data into console",
        action='store_true',
        default=False,
    )
    args = parser.parse_args()


def main():
    parse_args()

    provision_data(args.key, args.base64, args.output_dir, args.dry_run)


if __name__ == '__main__':
    main()
