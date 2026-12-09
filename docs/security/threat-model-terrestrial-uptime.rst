.. _threat_model_terrestrial_uptime:

Threat Model: Terrestrial Network, Device Uptime
################################################

This page is the threat model for a device that uses the Hubble Terrestrial
Network (BLE) with ``CONFIG_HUBBLE_COUNTER_SOURCE_DEVICE_UPTIME``. The model
for ``CONFIG_HUBBLE_COUNTER_SOURCE_UNIX_TIME`` is in
:ref:`threat_model_terrestrial_unix_time`.

Scope
*****

In scope:

* The device side of the terrestrial network: :c:func:`hubble_init`,
  :c:func:`hubble_key_set` and :c:func:`hubble_ble_advertise_get`, and the
  common code behind them.
* The advertisement on the air, from the device antenna to a gateway.
* The application duties the SDK depends on: key storage, the initial counter
  value and handing the advertisement to the BLE stack.

Out of scope:

* The satellite network and the challenge-response API.
* Gateway and backend implementation. Where a threat depends on backend
  behavior, the entry says so and states no backend guarantee.
* The BLE controller and host stack, the bootloader and firmware update.

System Overview
***************

.. graphviz::

   digraph {
      rankdir = LR;
      node [shape = box, style = rounded];
      keystore [label = "Key storage"];
      nvm [label = "Counter storage\n(optional)"];
      app [label = "Application"];
      sdk [label = "Hubble Device SDK"];
      stack [label = "BLE stack"];
      gw [label = "Gateway"];
      backend [label = "Hubble backend"];

      keystore -> app [label = "key or key id"];
      nvm -> app [label = "initial counter"];
      app -> sdk [label = "key, counter, payload"];
      sdk -> app [label = "service data"];
      app -> stack;
      stack -> gw [label = "BLE advertisement", style = dashed];
      gw -> backend;
   }

The dashed edge is the radio link. Anyone in range can receive it and transmit
on it.

The SDK derives everything in the advertisement from the master key, a time
counter and a sequence number:

* The time counter is ``(initial_counter + uptime_days) % 128``.
  ``initial_counter`` is the ``initial_time`` argument of
  :c:func:`hubble_init` and ``uptime_days`` is the platform uptime divided by
  the rotation period of 86400 seconds. The counter takes 128 values and
  repeats every 128 days of uptime. It carries no wall-clock time.
* The device rotates at multiples of 24 hours after boot, at an instant that is
  specific to the device.
* The ephemeral device identifier (EID) is 32 bits, derived from the master key
  and the time counter. A device has a pool of 128 EIDs.
* The sequence number is 10 bits (0 to 1023), sent in clear. The default
  implementation keeps it in RAM, starts at 0 on boot and increments on every
  call to :c:func:`hubble_ble_advertise_get`. It does not reset when the EID
  rotates.
* The encryption key and the AES-CTR nonce are both derived from the master
  key, the time counter and the sequence number. One (time counter, sequence
  number) pair gives one key and one nonce, and a device has 128 x 1024 such
  pairs in total.
* The payload (0 to 13 bytes) is encrypted with AES-CTR. A CMAC over the
  ciphertext, computed with the same per-message key and truncated to 32 bits,
  is the authentication tag. The sequence number and the EID are not CMAC
  input; they are bound to the tag through key derivation. The 6-bit protocol
  version is not authenticated.
* With ``CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK`` (default) the SDK
  refuses to reuse a (time counter, sequence number) pair within the current
  counter value. The check state lives in RAM and restarts when the counter
  changes, so it does not see a pair that returns in a later pool cycle or
  after a reboot.

Assets
******

.. list-table::
   :header-rows: 1
   :widths: 25 75

   * - Asset
     - Property to protect
   * - Master key
     - Confidentiality. All EIDs, keys and nonces derive from it. There is no
       forward secrecy.
   * - Customer payload
     - Confidentiality and integrity on the air.
   * - Device identity
     - An observer without the key cannot tell which device sent an
       advertisement, and cannot link advertisements from different rotation
       periods.
   * - Location and presence
     - The backend places a device where a gateway heard it. A false sighting
       is an integrity failure.
   * - Counter state
     - Integrity and forward progress. The time counter selects the EID and the
       keys.
   * - Availability
     - Advertisements reach a gateway and resolve to the device.

Assumptions
***********

* The master key is unique per device and is provisioned over a channel the
  attacker cannot read.
* AES, CMAC and the SP 800-108 KDF hold their standard security claims, and
  the selected crypto provider implements them correctly.
* The backend knows the master key and resolves an advertisement by matching
  the EID against the 128 values of the device pool.
* Firmware is authentic. An attacker who runs code on the device has the same
  access as the application.

Adversaries
***********

.. list-table::
   :header-rows: 1
   :widths: 20 80

   * - Adversary
     - Capabilities
   * - Passive observer
     - Receives advertisements at one or more places, over any length of time.
       Holds no key.
   * - Active radio attacker
     - Passive observer that also transmits: replays, relays, forges and jams.
   * - Physical attacker
     - Has the device in hand: power cycling, debug port, flash readout and
       rewrite, fault injection, side channels.

There is no time source to attack in this mode. The power supply takes its
place: a reset moves the counter.

Cryptographic Attack Model
**************************

Attacks on the cryptography are assessed against indistinguishability under a
ciphertext-only attack (IND-COA). The adversary and its goal are defined in
:ref:`crypto_attack_model`. The results for this counter source are:

.. list-table:: IND-COA assessment
   :header-rows: 1
   :widths: 22 58 20

   * - Target
     - Result
     - Threat
   * - Payload, pairs never repeated
     - Holds. Each (time counter, sequence number) pair selects a fresh key
       and nonce through the KDF, and AES-CTR under a key used once gives a
       ciphertext that is indistinguishable from random. The result also
       holds against known and chosen payloads. In this mode the condition
       can be met for eight pool cycles at most at a constant advertising
       rate, and only with both counters persisted.
     - None
   * - Payload, a pair repeated
     - Broken. Two ciphertexts under one pair share the keystream. Equal
       payloads give equal ciphertext and tag, which the adversary detects
       with certainty. Different payloads give their XOR, and the redundancy
       of a 13-byte telemetry format is enough to separate them. A known
       payload gives the other one directly. A pair repeats after every
       reboot that restarts the counters and, for a device that advertises at
       a constant rate, within one to eight pool cycles. An adversary that
       records for eight cycles (1024 days of uptime) always gets repeated
       pairs, so IND-COA does not hold for a changing payload over the life
       of a device.
     - TM-UP-02, TM-UP-03
   * - EID, within one rotation period
     - Broken by design. The EID is a fixed public value for the period, so
       two advertisements of one device are linked with certainty.
     - TM-UP-07
   * - EID, across rotation periods
     - Holds within one pool cycle, for advertisements taken from different
       counter values: the 128 EIDs are KDF outputs for different inputs and
       are independent without the key. Broken beyond that. The pool repeats,
       so an EID seen once identifies the device whenever it returns.
     - TM-UP-04, TM-UP-08
   * - Authentication tag
     - No leak. The tag is a CMAC over the ciphertext, so it is a function of
       data the adversary already has and of the per-message key. The same key
       drives AES-CTR and CMAC without domain separation. The two uses collide
       only if a CMAC input block equals the CTR counter block, which a
       ciphertext-only adversary cannot arrange and which happens by chance
       with probability 2\ :sup:`-128` per message.
     - TM-UP-09
   * - Payload length
     - Leaks. The ciphertext is as long as the payload, with no padding.
       Length is outside the IND definition, but a payload whose length
       depends on its content gives that content away.
     - TM-UP-08
   * - Sequence number
     - Sent in clear. It is not a ciphertext, but it keeps counting across a
       rotation and helps the adversary in the identity game.
     - TM-UP-08
   * - Master key
     - No recovery short of exhaustive search. One advertisement carries 64
       bits of check value (EID and tag), so two or three advertisements
       confirm a key guess offline. The time counter is one of 128 values, so
       the adversary knows the KDF input up to that choice. The search runs
       against all observed devices at once: with 2\ :sup:`n` devices in the
       table the expected work is 2\ :sup:`k-n` for a *k*-bit key. Select
       ``CONFIG_HUBBLE_NETWORK_KEY_256`` where a fleet-wide margin below 128
       bits is not acceptable. The result assumes a uniformly random key.
     - TM-UP-01

Threat Summary
**************

Risk is a qualitative rating for a device with default configuration that
sends a changing payload.

.. list-table::
   :header-rows: 1
   :widths: 12 48 25 15

   * - ID
     - Threat
     - STRIDE
     - Risk
   * - TM-UP-01
     - Master key extraction
     - Information disclosure
     - High
   * - TM-UP-02
     - Counter restart at reboot
     - Information disclosure, tampering
     - High
   * - TM-UP-03
     - Key and nonce reuse across pool cycles
     - Information disclosure
     - High
   * - TM-UP-04
     - Long-term tracking through the EID pool
     - Information disclosure
     - High
   * - TM-UP-05
     - Replay without time limit
     - Spoofing
     - High
   * - TM-UP-06
     - Tampering with the stored counter
     - Tampering
     - Medium
   * - TM-UP-07
     - Tracking within a rotation period
     - Information disclosure
     - Medium
   * - TM-UP-08
     - Linking across rotations
     - Information disclosure
     - Medium
   * - TM-UP-09
     - Forgery and tampering on the air
     - Spoofing, tampering
     - Low
   * - TM-UP-10
     - Sequence number exhaustion
     - Denial of service
     - Low
   * - TM-UP-11
     - Jamming and flooding
     - Denial of service
     - Medium
   * - TM-UP-12
     - Unsafe configuration
     - Tampering, information disclosure
     - Medium

Threats
*******

TM-UP-01: Master key extraction
===============================

:Adversary: Physical attacker
:Risk: High

The SDK stores the pointer passed to :c:func:`hubble_key_set` and reads the key
from the application buffer on every derivation. A flash dump, an open debug
port or a memory disclosure bug in the application exposes it. With the key the
attacker computes the 128 EIDs of the device, decrypts every recorded payload
and produces valid advertisements for any counter value.

Mitigations:

* Use ``CONFIG_HUBBLE_NETWORK_CRYPTO_PSA_USE_KEY_ID`` and provision the key into
  secure storage (TF-M ITS, KMU). The SDK then handles a key id only.
* Enable readout protection and lock the debug port in production.
* Derived keys and intermediate buffers are wiped with
  ``hubble_crypto_zeroize()`` after use.

Residual risk: without key-id support the key is in application memory for the
lifetime of the device. Side-channel and fault resistance depend on the crypto
provider and the hardware. A leaked key cannot be rotated from the device; the
device has to be provisioned again.

TM-UP-02: Counter restart at reboot
===================================

:Adversary: Physical attacker, passive observer
:Risk: High

Uptime restarts at zero on every boot, and so does the default sequence number.
An application that calls ``hubble_init(0, key)`` on every boot starts each
time at counter 0, sequence number 0:

* The device shows the same EID after every reboot. A device that reboots at
  least once a day never leaves the first EID of its pool.
* The (time counter, sequence number) pairs of the previous boot are used
  again. Key and nonce are the same, so the AES-CTR keystream is the same. The
  XOR of two ciphertexts is the XOR of the two plaintexts, and a known or
  guessable payload reveals the other one. Equal payloads give equal ciphertext
  and tag.

A reboot needs no attacker: a brownout, a watchdog reset or a battery swap is
enough. An attacker who can cut power holds the device at counter 0 for as long
as they want.

Mitigations, all in the application:

* Persist the time counter (read it with :c:func:`hubble_counter_get`) when it
  changes, one write a day, and pass the stored value to :c:func:`hubble_init`
  on boot.
* Persist the sequence number as well:
  ``CONFIG_HUBBLE_NETWORK_SEQUENCE_NONCE_CUSTOM`` with a
  ``hubble_sequence_counter_get()`` backed by storage. Resuming the counter
  alone still restarts the sequence number inside the current counter value.
  To limit flash wear, persist the start of a block of values and skip to the
  next block on boot.

Residual risk: with the documented ``hubble_init(0, key)`` and the default
sequence number, neither payload confidentiality nor EID rotation survives a
reboot. Time spent powered off is not counted, which is harmless here because
the counter has no wall-clock meaning.

TM-UP-03: Key and nonce reuse across pool cycles
================================================

:Adversary: Passive observer
:Risk: High

The counter wraps at 128. After 128 days of uptime the device is back on a
counter value it has used, and the nonce check starts fresh on every counter
change, so each sequence number is accepted again. A device that persists both
counters as described in TM-UP-02 still comes back to (time counter, sequence
number) pairs it has used.

How soon depends on the advertising rate, because the sequence number keeps
counting across rotations. With *N* advertisements per rotation period, the
sequence numbers used on a given counter value move by ``(128 * N) % 1024``
from one cycle to the next. That shift is a multiple of 128, so the device is
back on the same sequence numbers after at most eight cycles (1024 days of
uptime):

* *N* a multiple of 8, for example 96: the shift is 0 and every pair repeats
  after one cycle.
* *N* = 100: the shift is 512 and the pairs repeat after two cycles.
* *N* odd, for example 101: the pairs repeat after eight cycles.

With more than 128 advertisements per period the windows of different cycles
can overlap, and part of the pairs repeat before the windows line up. Above
512 per period two windows always overlap, so pairs repeat after one cycle
whatever the value of *N*: at least ``2 * N - 1024`` of them, which is 1022
out of 1023 for *N* = 1023. At a rate that is not constant the pattern is
irregular; a counter value has 1024 sequence numbers and reuse is certain once
they are used up.

An observer who records advertisements for that long obtains pairs of
ciphertexts under the same keystream, with the result described in TM-UP-02.
No plaintext knowledge and no access to the device are needed, so IND-COA is
lost by recording alone.

Mitigations: none in the SDK. The pool size is fixed.

Residual risk: by design. Against an observer who records the traffic, payload
confidentiality in this mode holds until the first pair recurs: one pool cycle
in the worst case and eight in the best, at a constant rate. It is unaffected
for a device that sends no payload, or a payload that is the same every time a
pair recurs. Use the Unix time counter source when changing payloads must stay
confidential for longer.

TM-UP-04: Long-term tracking through the EID pool
=================================================

:Adversary: Passive observer
:Risk: High

A device has 128 EIDs and cycles through them in order. An observer who has
seen one EID recognizes the device when that EID returns 128 days later. An
observer who has followed the device across rotations (TM-UP-08) and collected
the pool recognizes it on any day, anywhere, for the life of the key. With
TM-UP-02 the collection is much faster, since a rebooting device keeps showing
the same few EIDs.

Mitigations: none in the SDK. Persisting the counter (TM-UP-02) restores the
full 128-day cycle.

Residual risk: by design. This mode does not provide long-term unlinkability.
Use the Unix time counter source when it is required.

TM-UP-05: Replay without time limit
===================================

:Adversary: Active radio attacker
:Risk: High

An advertisement is a broadcast with no receiver challenge, and in this mode
nothing in it is tied to wall-clock time. The backend cannot know from the
packet which counter value the device is on today, so a recording made months
ago resolves to the same device as a fresh advertisement. An attacker
rebroadcasts it near any gateway, live (relay) or at any later time (replay),
and that gateway reports the device there.

Mitigations: none on the device. Detection belongs to the backend, which can
track the last counter position and sequence number seen per device, receive
times and gateway positions. Reboots without persisted counters (TM-UP-02)
make legitimate traffic look like replay and weaken that detection.

Residual risk: a replayed advertisement is byte-identical to the original. A
sighting proves that some radio transmitted an advertisement of this device
near the gateway; it proves neither that the device was there nor when.

TM-UP-06: Tampering with the stored counter
===========================================

:Adversary: Physical attacker
:Risk: Medium

A device that persists its counters (TM-UP-02) trusts that storage. Rewriting
it, restoring an old flash image or corrupting it during a write moves the
device to a counter position of the attacker's choice or back to zero, which
leads to TM-UP-02 and TM-UP-03.

Mitigations:

* Keep the counters in storage with integrity protection (for example PSA
  Protected Storage or ITS) and write them atomically.
* On a failed read, do not fall back to 0 silently. Advance past any value that
  may have been used.

Residual risk: an attacker with write access to internal flash usually has the
key as well (TM-UP-01).

TM-UP-07: Tracking within a rotation period
===========================================

:Adversary: Passive observer
:Risk: Medium

The EID is constant for 24 hours and sent in clear. An observer with receivers
in several places follows one device for that period without any key.

Mitigations: none in the SDK. The rotation period is fixed at 86400 seconds.

Residual risk: accepted by design.

TM-UP-08: Linking across rotations
==================================

:Adversary: Passive observer
:Risk: Medium

Several observable properties connect the EID before a rotation to the one
after it:

* The rotation instant is boot time plus a multiple of 24 hours. Devices do not
  rotate together, so an observer in range sees one EID stop and one new EID
  start at the same moment and place.
* The sequence number keeps counting across the rotation.
* A BLE advertising address that does not change with the EID links both
  periods.
* Payload length, advertising interval, transmit power and other AD structures
  in the same advertisement are stable fingerprints.

Mitigations:

* Use a non-resolvable private address and change it at the same moment as the
  EID. :c:func:`hubble_ble_advertise_expiration_get` gives the time to the next
  rotation.
* Keep the payload length constant and avoid device-specific data in other AD
  structures.

Residual risk: an observer who is in range at the rotation instant links the
two EIDs regardless. Rotation in this mode protects against observers who see
the device at separate times, within the limits of TM-UP-04.

TM-UP-09: Forgery and tampering on the air
==========================================

:Adversary: Active radio attacker
:Risk: Low

Without the key, a forged or modified advertisement passes the tag check with
probability 2\ :sup:`-32` per attempt. AES-CTR ciphertext is malleable, but any
change to the ciphertext, the sequence number or the EID changes the expected
tag. The protocol version bits are outside the tag; changing them makes the
backend reject or misparse a relayed copy, which is a denial of service on that
copy only.

Mitigations: the 32-bit tag. A longer tag would take bytes from the customer
payload, since the legacy advertisement is limited to 31 bytes.

Residual risk: gateways forward any advertisement that carries the Hubble
service UUID, so the number of attempts is bounded only by what the backend
rate-limits. A target EID stays valid for the life of the key, so guessing
against it has no deadline. With TM-UP-02 or TM-UP-03 an attacker who knows one
plaintext can read other payloads under the same pair, but still cannot compute
a tag for a new ciphertext.

TM-UP-10: Sequence number exhaustion
====================================

:Adversary: Any party that can trigger advertisement regeneration
:Risk: Low

With the nonce check enabled a rotation period has at most 1024 distinct
advertisements, one every 84 seconds on average. After that
:c:func:`hubble_ble_advertise_get` returns ``-EPERM`` until the next rotation.
If an external event (button, sensor, connection) makes the application build a
new advertisement, whoever controls the event can use up the budget.

Mitigations: rate-limit regeneration in the application and keep the last
advertisement on the air when the call fails.

Residual risk: none beyond the 1024 per period limit.

TM-UP-11: Jamming and flooding
==============================

:Adversary: Active radio attacker
:Risk: Medium

Noise on the three BLE advertising channels keeps gateways from hearing the
device. Advertisements with the Hubble service UUID and random content cost the
gateway and the backend work. Each device occupies 128 EIDs at all times, so a
random 32-bit EID matches a real one 128 times more often than with one EID per
device, before the tag check rejects it.

Mitigations: none on the device.

Residual risk: availability on an open radio band cannot be guaranteed.

TM-UP-12: Unsafe configuration
==============================

:Adversary: None; integrator error that the other adversaries exploit
:Risk: Medium

* ``CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK=n`` removes the check
  against pair reuse within a counter value.
* A ``hubble_sequence_counter_get()`` override that repeats values, or goes
  back after a reboot, causes TM-UP-02.
* A ``hubble_uptime_get()`` override (``CONFIG_HUBBLE_UPTIME_CUSTOM``) that is
  not monotonic moves the counter backward. The nonce check treats every
  counter change in this mode as a step forward.
* A master key shared between devices makes them indistinguishable and turns
  one extraction (TM-UP-01) into a fleet compromise.
* A key buffer on the stack or in freed memory leaves the SDK reading
  arbitrary data as the key.

Mitigations: keep the defaults in production builds and review every override
against the properties listed in `System Overview`_.

Comparison with Unix Time
*************************

.. list-table::
   :header-rows: 1
   :widths: 34 33 33

   * - Property
     - Unix time
     - Device uptime
   * - External dependency
     - Authenticated time source
     - None
   * - EIDs per device
     - One per day, never repeated
     - 128, repeated every 128 days of uptime
   * - Key and nonce reuse
     - After a reboot or a backward time step, within the same day
     - After a reboot, and within one to eight pool cycles
   * - Replay window given by the packet
     - The day of the time counter
     - Unlimited
   * - Rotation instant
     - 00:00 UTC, fleet-wide
     - Per device, relative to boot
   * - Main attack surface added
     - Time source
     - Power cycling and counter storage

Integrator Checklist
********************

* Store the key behind a PSA key id where the platform supports it; lock debug
  access and enable readout protection.
* One key per device.
* Persist the time counter and the sequence number in integrity-protected
  storage; do not call ``hubble_init(0, key)`` on every boot in production.
* Send no payload, or accept that changing payloads are confidential for one
  to eight pool cycles, depending on the advertising rate.
* Do not rely on this mode for long-term unlinkability.
* Rotate the BLE address together with the EID and keep the payload length
  constant.
* Keep the nonce check enabled.
* Do not treat a sighting as proof of presence or of time without backend-side
  replay detection.
