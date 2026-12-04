/*
 * Copyright (c) 2024 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef INCLUDE_HUBBLE_SAT_H
#define INCLUDE_HUBBLE_SAT_H

#include <errno.h>
#include <stdint.h>

#include <hubble/sat/packet.h>
#include <hubble/sat/pass_prediction.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Hubble Sat Network Function APIs
 * @defgroup hubble_sat_api Satellite Network Function APIs
 * @{
 */

/**
 * @brief Satellite transmission mode
 *
 * Use one of the predefined modes or pass a pointer to your own.
 *
 * @note @ref hubble_sat_packet_send() adds one transmission for every full
 *       @p interval_s of clock drift since the last time synchronization, up
 *       to 255 transmissions in total. The drift is estimated from
 *       @c CONFIG_HUBBLE_SAT_NETWORK_DEVICE_TDR.
 */
struct hubble_sat_transmission_mode {
	/** Time between consecutive transmissions, in seconds. 0 is treated as 1. */
	uint8_t interval_s;
	/**
	 * Number of transmissions, the first one included. Not used by
	 * @ref hubble_sat_packet_pass_send().
	 */
	uint8_t retries;
};

/**
 * No retries. The packet is transmitted exactly one time, without drift
 * compensation, by both @ref hubble_sat_packet_send() and
 * @ref hubble_sat_packet_pass_send(). The pass duration is not used.
 *
 * Expands to NULL, so it is not a pointer to a
 * @ref hubble_sat_transmission_mode and must not be dereferenced.
 */
#define HUBBLE_SAT_RELIABILITY_NONE NULL

/**
 * Good balance between reliability and power consumption.
 * The packet is transmitted 8 times with a 20 second interval
 * between transmissions.
 */
#define HUBBLE_SAT_RELIABILITY_NORMAL                                          \
	&(struct hubble_sat_transmission_mode)                                 \
	{                                                                      \
		.interval_s = 20U, .retries = 8U,                              \
	}

/**
 * High reliability and higher power consumption.
 * The packet is transmitted 16 times with a 10 second interval
 * between transmissions.
 */
#define HUBBLE_SAT_RELIABILITY_HIGH                                            \
	&(struct hubble_sat_transmission_mode)                                 \
	{                                                                      \
		.interval_s = 10U, .retries = 16U,                             \
	}

/**
 * @brief Transmit a packet using the Hubble satellite communication system.
 *
 * This function sends a packet over the satellite communication channel.
 * The packet must be properly formatted and adhere to the Hubble protocol.
 *
 * @note This function is blocking: it does not return until the transmission
 *       period has completed.
 *
 * @param packet A pointer to the @ref hubble_sat_packet structure containing
 *               the data to be transmitted.
 * @param mode   Desired reliability for the transmission: one of
 *               @ref HUBBLE_SAT_RELIABILITY_NONE (NULL, one transmission),
 *               @ref HUBBLE_SAT_RELIABILITY_NORMAL,
 *               @ref HUBBLE_SAT_RELIABILITY_HIGH, or a pointer to an
 *               application-defined @ref hubble_sat_transmission_mode.
 *
 * @retval 0 on successful transmission
 * @retval -EINVAL if @p packet is NULL
 * @retval <0 other negative error code if the transmission failed
 *
 * @warning This function checks if the packet is NULL but does not perform
 *          any validation on the packet structure. It is the caller's
 *          responsibility to ensure the packet is correctly formatted.
 */
int hubble_sat_packet_send(const struct hubble_sat_packet *packet,
			   const struct hubble_sat_transmission_mode *mode);

/**
 * @brief Transmit a packet during a predicted satellite pass.
 *
 * This function sends a packet over the satellite communication channel,
 * for the duration of time provided in the satellite pass info.
 * The number of transmissions is the pass duration divided by the
 * @c interval_s of @p mode (at least 1, at most 255), so the packet is
 * transmitted as many times as possible while the satellite is overhead.
 * An @c interval_s of zero is counted as one second for this division, so
 * the packet is transmitted once for every second of the pass, back to back
 * with no wait between transmissions. The @c retries field of @p mode is not
 * used, and no drift compensation is added.
 *
 * With @ref HUBBLE_SAT_RELIABILITY_NONE the packet is transmitted one time,
 * regardless of the pass duration.
 *
 * @note This function is blocking: it does not return until the transmission
 *       window defined by the pass has completed.
 *
 * @note This function must be used for a pass over a region, i.e. when
 *       @p pass was obtained from @ref hubble_sat_next_pass_region_get(),
 *       since @ref hubble_sat_packet_send() has no way to fit its retries
 *       to a specific region pass window. It can also be used for a
 *       regular pass obtained from @ref hubble_sat_next_pass_get(),
 *       in which case it is a drop-in alternative to @ref
 *       hubble_sat_packet_send() that adapts the number of retries to
 *       that pass's duration instead of using the fixed baseline for
 *       @p mode.
 *
 * @param packet A pointer to the @ref hubble_sat_packet structure containing
 *               the data to be transmitted.
 * @param mode   Desired reliability for the transmission: one of
 *               @ref HUBBLE_SAT_RELIABILITY_NONE (NULL, one transmission),
 *               @ref HUBBLE_SAT_RELIABILITY_NORMAL,
 *               @ref HUBBLE_SAT_RELIABILITY_HIGH, or a pointer to an
 *               application-defined @ref hubble_sat_transmission_mode. Only
 *               @c interval_s is used.
 * @param pass   A pointer to the @ref hubble_sat_pass_info structure describing
 *               the satellite pass window.
 *
 * @retval 0 on successful transmission
 * @retval -EINVAL if @p packet or @p pass is NULL
 * @retval <0 other negative error code if the transmission failed
 */
int hubble_sat_packet_pass_send(const struct hubble_sat_packet *packet,
				const struct hubble_sat_transmission_mode *mode,
				const struct hubble_sat_pass_info *pass);

/**
 * @brief Called after each successful satellite packet transmission.
 *
 * Invoked once for every transmission performed by
 * @ref hubble_sat_packet_send() and @ref hubble_sat_packet_pass_send(),
 * including retransmissions, after the radio reports that the transmission
 * succeeded. A transmission that fails does not invoke it. DTM transmissions
 * do not invoke it.
 *
 * Only called when CONFIG_HUBBLE_SAT_NETWORK_PACKET_SENT_CB is enabled. The
 * SDK does not define it: an application that enables the option must define
 * it, for example to log each transmission. There is a single definition per
 * image, so only one consumer can observe transmissions.
 *
 * The send function can still return an error after the callback was invoked
 * for some or all of its transmissions, for example when the radio fails to
 * turn off afterwards.
 *
 * @note It runs in the context that called the send function, with the
 *       satellite transmission lock held and the satellite radio still
 *       enabled. It must not call @ref hubble_sat_packet_send() or
 *       @ref hubble_sat_packet_pass_send(), and it must not block: other
 *       threads waiting to transmit wait for it, and its run time adds to the
 *       interval before the next retransmission, which can push the last
 *       transmissions of @ref hubble_sat_packet_pass_send() past the end of
 *       the pass.
 *
 * @p packet and @p frames are valid only for the duration of the call: copy
 * what is needed instead of keeping the pointers.
 *
 * @param packet   The packet that was transmitted.
 * @param frames   The frames that were transmitted, including the channel of
 *                 each frame. Channels and whitening differ between
 *                 retransmissions of the same packet.
 * @param tx_index Zero-based index of this transmission among the
 *                 transmissions of @p packet in the current send call.
 * @param tx_count Number of transmissions the current send call plans.
 *                 @p tx_index equals @p tx_count - 1 on the last planned
 *                 transmission; if a transmission fails, the remaining ones
 *                 are not made and their callbacks never run.
 */
void hubble_sat_packet_sent_cb(const struct hubble_sat_packet *packet,
			       const struct hubble_sat_packet_frames *frames,
			       uint8_t tx_index, uint8_t tx_count);

/**
 * @}
 */
#ifdef __cplusplus
}
#endif

#endif /* INCLUDE_HUBBLE_SAT_H */
