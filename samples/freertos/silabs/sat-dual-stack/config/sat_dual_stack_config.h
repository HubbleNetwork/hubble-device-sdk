/*
 * Copyright (c) 2026 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SAT_DUAL_STACK_CONFIG_H
#define SAT_DUAL_STACK_CONFIG_H

// <<< Use Configuration Wizard in Context Menu >>>

// <s.44 HUBBLE_DEVICE_KEY> Base64-encoded Hubble master key
// <i> Leave empty to use an all-zero placeholder key.
// <d> ""
#define HUBBLE_DEVICE_KEY              ""

// <q HUBBLE_SAMPLE_DEBUG> Enable debug mode
// <i> This will set the sat timer for 2 minutes (120 seconds)
// <i> instead of waiting for the next satellite pass to transmit.
// <d> 0
#define HUBBLE_SAMPLE_DEBUG            0

// <o HUBBLE_SAMPLE_SAT_PAYLOAD_SIZE> Satellite payload size
// <0=> 0 bytes
// <4=> 4 bytes
// <9=> 9 bytes
// <13=> 13 bytes
// <i> Number of bytes sent during a satellite transmission.
// <i> The payload is all zeros.
// <d> 0
#define HUBBLE_SAMPLE_SAT_PAYLOAD_SIZE 0

// <<< end of configuration section >>>

#endif /* SAT_DUAL_STACK_CONFIG_H */
