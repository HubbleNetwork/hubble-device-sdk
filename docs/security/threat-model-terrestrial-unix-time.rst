.. _threat_model_terrestrial_unix_time:

Threat Model: Terrestrial Network, Unix Time
############################################

This page is the threat model for a device that uses the Hubble Terrestrial
Network (BLE) with ``CONFIG_HUBBLE_COUNTER_SOURCE_UNIX_TIME``. The model for
``CONFIG_HUBBLE_COUNTER_SOURCE_DEVICE_UPTIME`` is in
:ref:`threat_model_terrestrial_uptime`.

Scope
*****

In scope:

* The device side of the terrestrial network: :c:func:`hubble_init`,
  :c:func:`hubble_time_set`, :c:func:`hubble_key_set` and
  :c:func:`hubble_ble_advertise_get`, and the common code behind them.
* The advertisement on the air, from the device antenna to a gateway.
* The application duties the SDK depends on: key storage, time provisioning
  and handing the advertisement to the BLE stack.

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
      timesrc [label = "Time source\n(RTC, NTP, GNSS, phone)"];
      app [label = "Application"];
      sdk [label = "Hubble Device SDK"];
      stack [label = "BLE stack"];
      gw [label = "Gateway"];
      backend [label = "Hubble backend"];

      keystore -> app [label = "key or key id"];
      timesrc -> app [label = "Unix time"];
      app -> sdk [label = "key, time, payload"];
      sdk -> app [label = "service data"];
      app -> stack;
      stack -> gw [label = "BLE advertisement", style = dashed];
      gw -> backend;
   }

The dashed edge is the radio link. Anyone in range can receive it and transmit
on it.

The SDK derives everything in the advertisement from the master key, a time
counter and a sequence number:

* The time counter is ``unix_time_ms / 86400000``, the number of days since the
  Unix epoch. The rotation period is fixed at 86400 seconds, so every device
  rotates at 00:00 UTC.
* The ephemeral device identifier (EID) is 32 bits, derived from the master key
  and the time counter. It is constant for the whole day.
* The sequence number is 10 bits (0 to 1023), sent in clear. The default
  implementation keeps it in RAM, starts at 0 on boot and increments on every
  call to :c:func:`hubble_ble_advertise_get`. It does not reset when the EID
  rotates.
* The encryption key and the AES-CTR nonce are both derived from the master
  key, the time counter and the sequence number. One (time counter, sequence
  number) pair gives one key and one nonce.
* The payload (0 to 13 bytes) is encrypted with AES-CTR. A CMAC over the
  ciphertext, computed with the same per-message key and truncated to 32 bits,
  is the authentication tag. The sequence number and the EID are not CMAC
  input; they are bound to the tag through key derivation. The 6-bit protocol
  version is not authenticated.
* The SDK holds no time of its own. The application supplies Unix time through
  :c:func:`hubble_init` or :c:func:`hubble_time_set` and the SDK advances it
  with the platform uptime. The SDK accepts any value, forward or backward.
* With ``CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK`` (default) the SDK
  refuses to reuse a (time counter, sequence number) pair within the current
  time counter value. The check state lives in RAM and restarts when the
  counter changes, in either direction.

Assets
******

.. list-table::
   :header-rows: 1
   :widths: 25 75

   * - Asset
     - Property to protect
   * - Master key
     - Confidentiality. All EIDs, keys and nonces, past and future, derive from
       it. There is no forward secrecy.
   * - Customer payload
     - Confidentiality and integrity on the air.
   * - Device identity
     - An observer without the key cannot tell which device sent an
       advertisement, and cannot link advertisements from different days.
   * - Location and presence
     - The backend places a device where a gateway heard it. A false sighting
       is an integrity failure.
   * - Time base
     - Integrity. The time counter selects the EID and the keys.
   * - Availability
     - Advertisements reach a gateway and resolve to the device.

Assumptions
***********

* The master key is unique per device and is provisioned over a channel the
  attacker cannot read.
* AES, CMAC and the SP 800-108 KDF hold their standard security claims, and
  the selected crypto provider implements them correctly.
* The backend knows the master key and resolves an advertisement by trying the
  time counters it considers current.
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
   * - Time source attacker
     - Controls or spoofs the channel the application gets Unix time from
       (NTP, GNSS, a phone or gateway connection).
   * - Physical attacker
     - Has the device in hand: power cycling, debug port, flash readout, fault
       injection, side channels.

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
       holds against known and chosen payloads.
     - None
   * - Payload, a pair repeated
     - Broken. Two ciphertexts under one pair share the keystream. Equal
       payloads give equal ciphertext and tag, which the adversary detects
       with certainty. Different payloads give their XOR, and the redundancy
       of a 13-byte telemetry format is enough to separate them. A known
       payload gives the other one directly. A pair repeats after a reboot
       with the default sequence number and after a backward time step.
     - TM-UT-02, TM-UT-03
   * - EID, within one day
     - Broken by design. The EID is a fixed public value for the day, so two
       advertisements of one device are linked with certainty.
     - TM-UT-05
   * - EID, across days
     - Holds. EIDs of different days are KDF outputs for different time
       counters and are independent without the key. 32-bit EIDs of different
       devices collide by chance, which does not help the adversary.
     - TM-UT-06
   * - Authentication tag
     - No leak. The tag is a CMAC over the ciphertext, so it is a function of
       data the adversary already has and of the per-message key. The same key
       drives AES-CTR and CMAC without domain separation. The two uses collide
       only if a CMAC input block equals the CTR counter block, which a
       ciphertext-only adversary cannot arrange and which happens by chance
       with probability 2\ :sup:`-128` per message.
     - TM-UT-08
   * - Payload length
     - Leaks. The ciphertext is as long as the payload, with no padding.
       Length is outside the IND definition, but a payload whose length
       depends on its content gives that content away.
     - TM-UT-06
   * - Sequence number
     - Sent in clear. It is not a ciphertext, but it keeps counting across a
       rotation and helps the adversary in the identity game.
     - TM-UT-06
   * - Master key
     - No recovery short of exhaustive search. One advertisement carries 64
       bits of check value (EID and tag), so two or three advertisements
       confirm a key guess offline. The time counter is the date, so the
       adversary knows the KDF input. The search runs against all observed
       devices at once: with 2\ :sup:`n` devices in the table the expected
       work is 2\ :sup:`k-n` for a *k*-bit key. Select
       ``CONFIG_HUBBLE_NETWORK_KEY_256`` where a fleet-wide margin below 128
       bits is not acceptable. The result assumes a uniformly random key.
     - TM-UT-01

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
   * - TM-UT-01
     - Master key extraction
     - Information disclosure
     - High
   * - TM-UT-02
     - Time source manipulation
     - Spoofing, tampering
     - High
   * - TM-UT-03
     - Nonce reuse after a reboot
     - Information disclosure
     - High
   * - TM-UT-04
     - Lost or drifting clock
     - Denial of service
     - Medium
   * - TM-UT-05
     - Tracking within a rotation period
     - Information disclosure
     - Medium
   * - TM-UT-06
     - Linking across rotations
     - Information disclosure
     - Medium
   * - TM-UT-07
     - Replay and relay
     - Spoofing
     - Medium
   * - TM-UT-08
     - Forgery and tampering on the air
     - Spoofing, tampering
     - Low
   * - TM-UT-09
     - Sequence number exhaustion
     - Denial of service
     - Low
   * - TM-UT-10
     - Jamming and flooding
     - Denial of service
     - Medium
   * - TM-UT-11
     - Unsafe configuration
     - Tampering, information disclosure
     - Medium

Threats
*******

TM-UT-01: Master key extraction
===============================

:Adversary: Physical attacker
:Risk: High

The SDK stores the pointer passed to :c:func:`hubble_key_set` and reads the key
from the application buffer on every derivation. A flash dump, an open debug
port or a memory disclosure bug in the application exposes it. With the key the
attacker computes every EID the device has used and will use, decrypts every
recorded payload and produces valid advertisements for any day.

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

TM-UT-02: Time source manipulation
==================================

:Adversary: Time source attacker
:Risk: High

The SDK trusts the time it is given. An attacker who controls that value picks
the time counter.

* Forward, by days: the device emits advertisements for a future day. The
  attacker records them and replays them when that day comes, at a place of
  their choice (see TM-UT-07). Meanwhile the real
  advertisements do not match the day the backend expects.
* Forward, far: every advertisement is outside any window the backend can
  accept until the time is corrected.
* Backward: the device returns to a day it has already used. The nonce check
  accepts the first sequence number it sees after a counter change, so pairs
  used on that day can be used again, with the result described in TM-UT-03.

Mitigations, all in the application:

* Take time from an authenticated source. Unauthenticated NTP, GNSS without
  spoofing detection and unauthenticated BLE writes are attacker-controlled
  inputs.
* Reject a new time that is earlier than the last accepted one, and bound the
  size of a forward step against a persisted last-known time.
* Treat the first time set after a boot with the same care as later updates.

Residual risk: the SDK has no check of its own. A device whose only time source
is unauthenticated has no defense against this threat.

TM-UT-03: Nonce reuse after a reboot
====================================

:Adversary: Physical attacker, passive observer
:Risk: High

The default sequence number and the nonce check state are in RAM. After a
reboot the sequence number restarts at 0 while the time counter stays on the
same day, so the device can produce a (time counter, sequence number) pair it
used before the reboot. Key and nonce are the same, so the AES-CTR keystream is
the same. The XOR of the two ciphertexts is the XOR of the two plaintexts, and
a known or guessable payload reveals the other one. Equal payloads give equal
ciphertext and tag, which reveals that the value did not change. A
ciphertext-only observer is enough: IND-COA is lost for every repeated pair.

A reboot needs no attacker: a brownout, a watchdog reset or a battery swap is
enough. An attacker who can cut power causes it at will.

Mitigations:

* Enable ``CONFIG_HUBBLE_NETWORK_SEQUENCE_NONCE_CUSTOM`` and provide
  ``hubble_sequence_counter_get()`` backed by persistent storage. To limit
  flash wear, persist the start of a block of values and skip to the next block
  on boot.
* Keep ``CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK`` enabled. It
  covers reuse within one boot.

Residual risk: with the default sequence number implementation, payload
confidentiality does not survive a reboot within the same day. A device that
sends no payload, or the same payload all day, loses nothing.

TM-UT-04: Lost or drifting clock
================================

:Adversary: Physical attacker, or none
:Risk: Medium

Without an RTC the device has no time after a power cycle. Until the
application sets it, ``hubble_counter_get()`` fails and no advertisement is
produced. If the application restores a stale time from storage instead, the
device advertises with the counter of an old day: the backend may not resolve
it, and pairs used on that day can repeat (TM-UT-03).

Clock drift moves the rotation instant away from 00:00 UTC. Around midnight the
device and the backend disagree on the day, and a device that rotates early or
late stands out from its neighbors (TM-UT-06).

Mitigations:

* Follow :ref:`hubble_timing`: battery-backed RTC where the product allows it,
  periodic resynchronization sized to the oscillator tolerance.
* Do not advertise on a restored time that is known to be stale; wait for a
  synchronization.

Residual risk: a device that cannot reach a time source after a power loss is
silent or unresolvable until it does. The uptime counter source exists for
devices in that position, with the trade-offs in
:ref:`threat_model_terrestrial_uptime`.

TM-UT-05: Tracking within a rotation period
===========================================

:Adversary: Passive observer
:Risk: Medium

The EID is constant for 24 hours and sent in clear. An observer with receivers
in several places follows one device for the rest of the day without any key.

Mitigations: none in the SDK. The rotation period is fixed at 86400 seconds.

Residual risk: accepted by design. Location privacy within one day is not a
property of this network.

TM-UT-06: Linking across rotations
==================================

:Adversary: Passive observer
:Risk: Medium

EIDs of different days are unlinkable without the master key, but other fields
can connect them:

* The sequence number keeps counting across the rotation. A device seen with
  sequence number *n* before midnight and *n + 1* after it is likely the same
  device, more so when few devices are in range.
* A BLE advertising address that does not change with the EID links both days.
* Payload length, advertising interval, transmit power and other AD structures
  in the same advertisement are stable fingerprints.
* A device whose clock has drifted rotates at a different instant than the
  others.

Mitigations:

* Use a non-resolvable private address and change it at the same moment as the
  EID. :c:func:`hubble_ble_advertise_expiration_get` gives the time to the next
  rotation.
* Keep the payload length constant and avoid device-specific data in other AD
  structures.
* Keep the clock synchronized so the device rotates with the rest of the fleet.

Residual risk: sequence number continuity remains. Unlinkability across days
depends on how many Hubble devices rotate in range at the same time.

TM-UT-07: Replay and relay
==========================

:Adversary: Active radio attacker
:Risk: Medium

An advertisement is a broadcast with no receiver challenge. A recorded
advertisement stays valid for the day of its time counter, and nothing in it
names a place. An attacker rebroadcasts it near another gateway, live (relay)
or later the same day (replay), and that gateway reports the device there. With
TM-UT-02 the attacker can also obtain advertisements for future days in
advance.

Mitigations: none on the device. Detection belongs to the backend, which can
compare sequence numbers, receive times and gateway positions.

Residual risk: a relayed advertisement is byte-identical to the original. A
sighting proves that some radio transmitted the advertisement near the gateway
on that day; it does not prove the device was there.

TM-UT-08: Forgery and tampering on the air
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
rate-limits. 2\ :sup:`32` attempts against one (EID, sequence number) pair are
expected to yield one accepted payload of random content.

TM-UT-09: Sequence number exhaustion
====================================

:Adversary: Any party that can trigger advertisement regeneration
:Risk: Low

With the nonce check enabled a day has at most 1024 distinct advertisements,
one every 84 seconds on average. After that
:c:func:`hubble_ble_advertise_get` returns ``-EPERM`` until the next rotation.
If an external event (button, sensor, connection) makes the application build a
new advertisement, whoever controls the event can use up the day's budget.

Mitigations: rate-limit regeneration in the application and keep the last
advertisement on the air when the call fails.

Residual risk: none beyond the 1024 per day limit.

TM-UT-10: Jamming and flooding
==============================

:Adversary: Active radio attacker
:Risk: Medium

Noise on the three BLE advertising channels keeps gateways from hearing the
device. Advertisements with the Hubble service UUID and random content cost the
gateway and the backend work, and by chance a random EID can match a real one
before the tag check rejects it.

Mitigations: none on the device.

Residual risk: availability on an open radio band cannot be guaranteed.

TM-UT-11: Unsafe configuration
==============================

:Adversary: None; integrator error that the other adversaries exploit
:Risk: Medium

* ``CONFIG_HUBBLE_NETWORK_SECURITY_ENFORCE_NONCE_CHECK=n`` removes the check
  against pair reuse within a boot.
* A ``hubble_sequence_counter_get()`` override that repeats values, or goes
  back after a reboot, causes TM-UT-03.
* A ``hubble_uptime_get()`` override (``CONFIG_HUBBLE_UPTIME_CUSTOM``) that is
  not monotonic moves the time counter backward.
* A master key shared between devices makes them indistinguishable and turns
  one extraction (TM-UT-01) into a fleet compromise.
* A key buffer on the stack or in freed memory leaves the SDK reading
  arbitrary data as the key.

Mitigations: keep the defaults in production builds and review every override
against the properties listed in `System Overview`_.

Integrator Checklist
********************

* Store the key behind a PSA key id where the platform supports it; lock debug
  access and enable readout protection.
* One key per device.
* Authenticate the time source; reject backward steps and bound forward steps.
* Persist the sequence number if the payload changes during a day.
* Rotate the BLE address together with the EID and keep the payload length
  constant.
* Keep the nonce check enabled.
* Do not treat a sighting as proof of presence without backend-side replay
  detection.
