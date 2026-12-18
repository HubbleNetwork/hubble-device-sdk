/*
 * Copyright (c) 2024 Hubble Network, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef INCLUDE_HUBBLE_SAT_H
#define INCLUDE_HUBBLE_SAT_H

#include <errno.h>
#include <stddef.h>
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
 * @brief Minimum time between transmissions, in milliseconds.
 *
 * The random offset of up to one second added to the interval never makes
 * the wait negative from this value on.
 */
#define HUBBLE_SAT_TX_INTERVAL_MIN_MS 1000U

/**
 * @brief Satellite transmission mode
 *
 * Use one of the predefined modes or pass a pointer to your own.
 *
 * @ref hubble_sat_packet_send() transmits for 160 seconds: it starts a
 * transmission every @p interval_ms, with a random offset of up to one second,
 * while less than 160 seconds have passed since the first one, and at least
 * once. That is about 160000 / @p interval_ms transmissions.
 *
 * @note @ref hubble_sat_packet_send() extends the 160 seconds by the clock
 *       drift since the last time synchronization, estimated from
 *       @c CONFIG_HUBBLE_SAT_NETWORK_DEVICE_TDR. It stops after
 *       @c tx_count_max transmissions, and after 255 transmissions whatever
 *       the mode. @ref hubble_sat_packet_pass_send() is bound by
 *       @c tx_count_max only.
 */
struct hubble_sat_transmission_mode {
	/**
	 * Time between consecutive transmissions, in milliseconds. The random
	 * offset of up to one second is added to it. Values under
	 * @ref HUBBLE_SAT_TX_INTERVAL_MIN_MS are invalid.
	 */
	uint32_t interval_ms;
	/**
	 * Maximum number of transmissions of one send call. The send call stops
	 * when it reaches this count, even if there is time left. 0 is
	 * invalid. @ref hubble_sat_packet_send() makes at most 255
	 * transmissions, even with a higher value.
	 */
	uint16_t tx_count_max;
};

/**
 * No retries. @ref hubble_sat_packet_send() transmits the packet exactly one
 * time, without drift compensation. Not valid for
 * @ref hubble_sat_packet_pass_send().
 *
 * Expands to NULL, so it is not a pointer to a
 * @ref hubble_sat_transmission_mode and must not be dereferenced.
 */
#define HUBBLE_SAT_RELIABILITY_NONE NULL

/** Preset behind @ref HUBBLE_SAT_RELIABILITY_NORMAL. */
extern const struct hubble_sat_transmission_mode hubble_sat_reliability_normal;

/** Preset behind @ref HUBBLE_SAT_RELIABILITY_HIGH. */
extern const struct hubble_sat_transmission_mode hubble_sat_reliability_high;

/**
 * Good balance between reliability and power consumption.
 * @ref hubble_sat_packet_send() transmits the packet every 20 seconds for
 * 160 seconds, about 8 times, and at most 255 times with drift compensation.
 * The mode itself does not limit the number of transmissions of
 * @ref hubble_sat_packet_pass_send().
 *
 * Expands to the address of a constant object, so it can be stored and
 * compared.
 */
#define HUBBLE_SAT_RELIABILITY_NORMAL (&hubble_sat_reliability_normal)

/**
 * High reliability and higher power consumption.
 * @ref hubble_sat_packet_send() transmits the packet every 10 seconds for
 * 160 seconds, about 16 times, and at most 255 times with drift compensation.
 * The mode itself does not limit the number of transmissions of
 * @ref hubble_sat_packet_pass_send().
 *
 * Expands to the address of a constant object, so it can be stored and
 * compared.
 */
#define HUBBLE_SAT_RELIABILITY_HIGH   (&hubble_sat_reliability_high)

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
 * @retval -EINVAL if @p packet is NULL, the @c tx_count_max field of
 *         @p mode is 0 or its @c interval_ms field is under
 *         @ref HUBBLE_SAT_TX_INTERVAL_MIN_MS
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
 * It starts a transmission every @c interval_ms of @p mode, with a random
 * offset of up to one second, while less than the pass duration has passed
 * since the first one, so the packet is transmitted as many times as
 * possible while the satellite is overhead. It transmits at least once and
 * at most @c tx_count_max times; the limit of 255 transmissions of
 * @ref hubble_sat_packet_send() does not apply. No drift compensation is
 * added.
 *
 * @note This function is blocking: it returns after the last transmission
 *       that starts within the pass. That transmission can end after the
 *       pass.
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
 * @param mode   Desired reliability for the transmission:
 *               @ref HUBBLE_SAT_RELIABILITY_NORMAL,
 *               @ref HUBBLE_SAT_RELIABILITY_HIGH, or a pointer to an
 *               application-defined @ref hubble_sat_transmission_mode.
 * @param pass   A pointer to the @ref hubble_sat_pass_info structure describing
 *               the satellite pass window.
 *
 * @retval 0 on successful transmission
 * @retval -EINVAL if @p packet or @p pass is NULL, if @p mode is
 *         @ref HUBBLE_SAT_RELIABILITY_NONE (NULL), if the
 *         @c tx_count_max field of @p mode is 0, or if its @c interval_ms
 *         field is under @ref HUBBLE_SAT_TX_INTERVAL_MIN_MS.
 * @retval <0 other negative error code if the transmission failed
 *
 * @warning @ref HUBBLE_SAT_RELIABILITY_NONE is not valid for this function.
 *          A single-shot transmission does not provide coverage across a
 *          satellite pass window.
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
 *       interval before the next retransmission, which leaves fewer
 *       transmissions in the time of the send call.
 *
 * @p packet and @p frames are valid only for the duration of the call: copy
 * what is needed instead of keeping the pointers.
 *
 * @param packet   The packet that was transmitted.
 * @param frames   The frames that were transmitted, including the channel of
 *                 each frame. Channels and whitening differ between
 *                 retransmissions of the same packet.
 * @param tx_index Zero-based index of this transmission among the
 *                 transmissions of @p packet in the current send call. The
 *                 number of transmissions depends on the elapsed time and
 *                 is not known in advance. If a transmission fails, the
 *                 remaining ones are not made and their callbacks never run.
 */
void hubble_sat_packet_sent_cb(const struct hubble_sat_packet *packet,
			       const struct hubble_sat_packet_frames *frames,
			       uint16_t tx_index);

/**
 * @}
 */
#ifdef __cplusplus
}
#endif

#endif /* INCLUDE_HUBBLE_SAT_H */
