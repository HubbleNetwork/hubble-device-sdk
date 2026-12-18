.. _hubble_satellite_reliability:

Reliability and Power Consumption
#################################

The reliability mode passed to :c:func:`hubble_sat_packet_send` and
:c:func:`hubble_sat_packet_pass_send` controls how many times the SDK asks the
platform radio port to send the same packet and how far apart those
transmissions are spaced. It is the primary trade-off between delivery
probability and energy use.

Reliability Modes
*****************

.. list-table:: Satellite Reliability Modes
   :widths: 30 20 20 30
   :header-rows: 1

   * - Mode
     - Baseline transmissions
     - Interval
     - Intended use
   * - ``HUBBLE_SAT_RELIABILITY_NONE``
     - 1
     - n/a
     - Testing or externally managed retries
   * - ``HUBBLE_SAT_RELIABILITY_NORMAL``
     - 8 or 9
     - 20 seconds
     - Default balance of reliability and power
   * - ``HUBBLE_SAT_RELIABILITY_HIGH``
     - 15 to 18
     - 10 seconds
     - Higher reliability with higher energy cost

:c:func:`hubble_sat_packet_send` starts a transmission every interval, moved by
a random offset of -1, -0.5, 0, 0.5 or 1 second, while less than 160 seconds
have passed since the first transmission. The offset makes the count vary by
one between calls. For every mode except ``HUBBLE_SAT_RELIABILITY_NONE``, the
160 seconds are extended by the estimated clock drift since the last time
synchronization. See :ref:`hubble_satellite_clock_drift`.

Custom Modes
************

When none of the presets fits, define a
:c:struct:`hubble_sat_transmission_mode` and pass its address:

.. code-block:: c

   static const struct hubble_sat_transmission_mode tx_mode = {
           .interval_ms = 16000U, /* milliseconds between transmissions */
           .tx_count_max = 20U,   /* at most 20 transmissions */
   };

   err = hubble_sat_packet_send(&packet, &tx_mode);

:c:func:`hubble_sat_packet_send` transmits for 160 seconds, so the packet is
transmitted about 160000 / ``interval_ms`` times and at least once: 10 or 11 times
in this example. The send call stops after ``tx_count_max`` transmissions even
if time is left; it goes up to 65535, which the presets use. Whatever the mode,
:c:func:`hubble_sat_packet_send` makes at most 255 transmissions, a limit that
only drift compensation can reach. A ``tx_count_max`` of 0 is rejected with
``-EINVAL``.

``interval_ms`` must be at least :c:macro:`HUBBLE_SAT_TX_INTERVAL_MIN_MS`
(1000 ms), so the random offset of up to one second never makes the wait
negative. A shorter interval is rejected with ``-EINVAL``.

Choosing a Mode
***************

Satellite reliability and power consumption are directly related. More retries
increase the chance that a satellite receives the packet, but they keep the
radio active for longer and increase total energy use.

Use these guidelines when selecting a mode:

* Use ``HUBBLE_SAT_RELIABILITY_NONE`` only for testing, lab validation, or
  applications that implement their own scheduling and retry policy.
* Use ``HUBBLE_SAT_RELIABILITY_NORMAL`` as the default production setting.
* Use ``HUBBLE_SAT_RELIABILITY_HIGH`` when delivery probability is more
  important than energy consumption.
* Use pass prediction to avoid transmitting when a satellite is unlikely to be
  visible.
* Keep time synchronized to minimize drift-compensation retries.
* Avoid very short continuous-transmission intervals on battery-powered devices.

For battery-powered products, the most power-efficient design is usually a
pass-predicted workflow: sleep or use low-power BLE between passes, wake before
``pass.start``, transmit with the lowest reliability mode that meets the product
delivery requirement, then return to the low-power state.

Pass-Adaptive Transmission
***************************

:c:func:`hubble_sat_packet_pass_send` sends a packet using a
:c:struct:`hubble_sat_pass_info` window instead of the fixed baselines in the
table above. Rather than transmitting for the fixed 160 seconds, it transmits
for ``pass.duration`` so the packet is retransmitted as many times as will fit
while the satellite is overhead.

.. code-block:: c

   struct hubble_sat_pass_info pass;

   err = hubble_sat_next_pass_region_get(hubble_time_get(), &region, &pass);
   if (err != 0) {
           return err;
   }

   err = hubble_sat_packet_pass_send(&packet, HUBBLE_SAT_RELIABILITY_NORMAL,
                                     &pass);
   if (err != 0) {
           return err;
   }

* **Required for a region pass.** A pass obtained from
  :c:func:`hubble_sat_next_pass_region_get` has no single point of reference
  the fixed baselines were tuned for, so :c:func:`hubble_sat_packet_send` has
  no way to fit its retries to that window. Use
  :c:func:`hubble_sat_packet_pass_send` whenever the pass came from a region
  query.
* **Also usable for a single-point pass.** A pass from
  :c:func:`hubble_sat_next_pass_get` works too — in that case
  :c:func:`hubble_sat_packet_pass_send` is a drop-in alternative to
  :c:func:`hubble_sat_packet_send` that adapts retries to that specific pass's
  duration instead of using the mode's fixed baseline.
* A transmission starts every ``interval_ms``, with the same random offset, while
  less than ``pass.duration`` has passed since the first one. The last
  transmission can end after the pass by up to its on-air time. The count is
  at least 1 and at most the ``tx_count_max`` of the mode: 65535 for the
  presets, so they do not shorten a pass.
  No drift compensation is added.
* ``HUBBLE_SAT_RELIABILITY_NONE`` is rejected with ``-EINVAL``: a single
  transmission does not cover a pass window.

See :ref:`hubble_pass_prediction_best_practices` for how to obtain a
:c:struct:`hubble_sat_pass_info`.
