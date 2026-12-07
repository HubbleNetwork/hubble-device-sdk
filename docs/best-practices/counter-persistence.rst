.. _hubble_counter_persistence:

Persisting Counters Across Reboots
##################################

The SDK derives the encryption key and nonce of every BLE advertisement and
satellite packet from two values:

* the **time counter**, returned by :c:func:`hubble_counter_get`, which changes
  once per EID rotation period;
* the **sequence counter**, returned by :c:func:`hubble_sequence_counter_get`,
  a 10-bit value (0 to 1023) that advances with each packet.

Encryption uses AES-CTR. Two packets built from the same time counter and
sequence counter under the same device key use the same keystream, which lets
an observer recover information about both payloads from the two ciphertexts.

Both counters live in RAM by default and restart after a reset. Applications
should persist them to non-volatile storage and restore them at boot.

.. note::

   ``CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK`` rejects a repeated
   (time counter, sequence counter) pair within one boot. Its state is kept in
   RAM, so it cannot detect a pair that was used before the last reset.

   For the same reason, after a boot the check refuses a sequence counter that
   wraps back to 0 until the time counter changes: the values below the first
   one it saw may have been used before the reset. The APIs that build a packet
   then return ``-EPERM``.

What Happens Without Persistence
********************************

**Device uptime mode** (``CONFIG_HUBBLE_COUNTER_SOURCE_DEVICE_UPTIME``)
   An application that calls ``hubble_init(0, key)`` on every boot restarts the
   time counter at 0, and the default sequence counter restarts at 0 as well.
   Each boot then produces the same (time counter, sequence counter) pairs as
   the first boot, and the device repeats the EIDs it used before.

**Unix time mode** (``CONFIG_HUBBLE_COUNTER_SOURCE_UNIX_TIME``)
   The time counter comes from the provisioned Unix time, so it does not need
   to be saved. The sequence counter still restarts at 0, so a device that
   reboots within an EID rotation period reuses the sequence values it already
   sent with that time counter.

Persisting the Time Counter (Device Uptime Mode)
************************************************

Read the counter with :c:func:`hubble_counter_get` and store it. On the next
boot, pass the stored value to :c:func:`hubble_init` as ``initial_time``. The
value is the wrapped pool counter (0 to 127), which is the form
:c:func:`hubble_init` expects.

The counter changes once per ``CONFIG_HUBBLE_EID_ROTATION_PERIOD_SEC`` (one day
by default). Saving it when it changes costs one write per rotation period.

.. code-block:: c

   uint32_t counter;
   uint32_t saved_counter;

   /* At boot */
   saved_counter = app_nvs_read_u32("hubble_counter"); /* 0 if never written */
   err = hubble_init(saved_counter, master_key);

   /* Periodically, for example before each transmission */
   if ((hubble_counter_get(&counter) == 0) && (counter != saved_counter)) {
           app_nvs_write_u32("hubble_counter", counter);
           saved_counter = counter;
   }

Limits of Device Uptime Mode
============================

The SDK adds the number of whole rotation periods of uptime to the initial
value. The time spent in the current period is lost on a reset, so a device
that resets more often than once per rotation period stays at the same time
counter. It has 1024 sequence values to use with that counter, and with a
persisted sequence counter the packet APIs return ``-EPERM`` once they are
used up. Such a device can move on by storing the counter plus one and passing
that to :c:func:`hubble_init` on the next boot.

The time counter wraps at 128, so a (time counter, sequence counter) pair comes
back after 128 rotation periods whether or not the counters are persisted.
Persistence prevents reuse within one pass through the 128 values.

Persisting the Sequence Counter
*******************************

Enable ``CONFIG_HUBBLE_NETWORK_SEQUENCE_NONCE_CUSTOM`` and implement
:c:func:`hubble_sequence_counter_get` in the application. The implementation
must not return, after a reboot, a value it returned before the reboot with the
same time counter.

Writing the counter on every packet wears flash. Reserve a block of values
instead: store the time counter and the end of the block, hand out values up to
that end from RAM, and write the next block end only when the block is used up.
After a reset in the same rotation period the device resumes at the stored
block end, skipping at most one block of unused values. When the time counter
differs from the stored one, every sequence value is unused and the device
starts again at 0.

.. code-block:: c

   #define SEQ_BLOCK   64U
   #define SEQ_INVALID UINT16_MAX

   struct seq_record {
           uint32_t time_counter;
           uint16_t block_end;
   };

   uint16_t hubble_sequence_counter_get(void)
   {
           static struct seq_record rec;
           static uint16_t next;
           static bool loaded;
           uint32_t time_counter;

           if (hubble_counter_get(&time_counter) != 0) {
                   return SEQ_INVALID;
           }

           if (!loaded) {
                   /* Zeroes the record when none is stored. */
                   if (app_nvs_read("hubble_seq", &rec, sizeof(rec)) != 0) {
                           return SEQ_INVALID;
                   }
                   next = rec.block_end;
                   loaded = true;
           }

           if (time_counter != rec.time_counter) {
                   /* New rotation period: every sequence value is unused. */
                   next = 0U;
           } else if (next > HUBBLE_MAX_SEQ_COUNTER) {
                   /* Every value of this time counter is used. */
                   return SEQ_INVALID;
           }

           if ((time_counter != rec.time_counter) || (next == rec.block_end)) {
                   struct seq_record new_rec = {
                           .time_counter = time_counter,
                           .block_end = next + SEQ_BLOCK,
                   };

                   /* Store the block before using any value from it. */
                   if (app_nvs_write("hubble_seq", &new_rec, sizeof(new_rec)) != 0) {
                           return SEQ_INVALID;
                   }
                   rec = new_rec;
           }

           return next++;
   }

The function has no error return. When it cannot provide a value (storage
failure, or all 1024 values of the current time counter used) it returns a
value above ``HUBBLE_MAX_SEQ_COUNTER``. With
``CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK`` enabled, which is the
default, the SDK rejects that value and the packet API returns ``-EPERM``. Keep
the check enabled with an implementation like this one.

Within one time counter the values only go up and never wrap, so the sample
does not run into the wrap restriction described in the note above. Each reset
costs up to ``SEQ_BLOCK - 1`` of the 1024 values of the current rotation
period.

The sample assumes the time counter does not go back to a value the device has
already used. In Unix time mode, do not provision a time earlier than one the
device has transmitted with.

The SDK calls :c:func:`hubble_sequence_counter_get` with its internal lock held,
so the function may block on a flash write. See :c:func:`hubble_lock` for the
lock requirements.

``samples/zephyr/ble-beacon/src/store.c`` is a smaller implementation for
Zephyr that writes the counter to NVS on every call. The sample builds it when
``CONFIG_NVS`` is enabled.

Storage Considerations
**********************

The risks listed in :ref:`hubble_timing` for storing time in flash apply here:

* **Wear**: size the sequence block so the write rate fits the flash
  endurance over the product lifetime. A larger block means fewer writes and
  more values lost per reset.
* **Tearing**: a power failure during a write can corrupt the stored value. Use
  a storage layer that keeps the previous record until the new one is complete
  (for example Zephyr NVS or ZMS, ESP-IDF NVS), or keep two copies with a
  checksum.
* **Write before use**: store the new sequence block end before transmitting
  with any value from that block, and do not transmit when the write fails.
