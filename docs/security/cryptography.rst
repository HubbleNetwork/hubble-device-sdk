.. _hubble_ble_security:

Cryptographic Overview
######################

The Hubble Device SDK protects transmitted data with the same set of
cryptographic primitives across both the BLE (Terrestrial) Network and the
Satellite Network, ensuring the confidentiality, integrity, and authenticity of
every message. AES provides strong encryption, CMAC ensures data integrity and
authenticity, and the KBKDF securely derives keys from a master key.

Each transmission carries a sequence number, and the encryption key and nonce
are derived from it together with the time counter, so every transmission is
encrypted under its own key and nonce as long as that pair does not repeat.
The sequence number lets a receiver recognize a duplicate, but a device that
only transmits cannot prevent a recorded transmission from being replayed.
Replay, and the conditions under which a pair repeats, are covered in
:ref:`threat_model_terrestrial_unix_time` and
:ref:`threat_model_terrestrial_uptime`.

Key concepts
************

* **AES Encryption**

  The code uses AES (Advanced Encryption Standard with a 256-bit or
  128-bit keys) for encryption. AES is a symmetric encryption
  algorithm, meaning the same key is used for both encryption and
  decryption.

* **CMAC (Cipher-based Message Authentication Code)**

  CMAC is used to generate a message authentication code (MAC) to ensure data
  integrity and authenticity. The CMAC is computed over the input data using the
  provided key, and the result is stored in the output buffer.

.. _hubble_ble_kbdf:

* **KBKDF (Key-Based Key Derivation Function)**

  The code uses a KBKDF to derive keys from a master key. It derives keys
  based on a master key, a label, a context, and a counter. It uses CMAC as the
  pseudorandom function (PRF) to generate the derived keys.

* **Nonce Generation**

  A nonce (number used once) is generated for each encryption operation to
  ensure that the same plaintext encrypted multiple times will produce different
  ciphertexts. The nonce is derived using the KBKDF with a specific label
  ("Nonce") and the current sequence number.


Encryption steps
****************


An application will get the encrypted advertisement data using
:c:func:`hubble_ble_advertise_get`. This function performs the
following steps to prepare the advertisement data:

* Derives the device ID, nonce, and encryption key using the KBKDF.
* Sets the BLE address using the derived device ID and sequence number.
* Encrypts the payload data using AES in CTR mode with the derived encryption key and nonce.
* Computes the CMAC of the encrypted payload data to generate an authentication tag.
* Copies the authentication tag and encrypted data into the advertisement buffer.


.. _crypto_attack_model:

Attack model
************

This section assesses the cryptography of the Hubble Network against a
ciphertext-only adversary. It is shared by the threat models, which define the
system and give the results for each configuration.

Adversary and goal
==================

Attacks on the cryptography are assessed against indistinguishability under a
ciphertext-only attack (IND-COA). The adversary is the passive observer:

* It collects any number of advertisements from any number of devices, for as
  long as it wants.
* It knows the protocol, the SDK source and the distribution of the plaintext:
  the payload format, the value ranges and how the values change over time.
* It has no encryption oracle and no decryption oracle, and it is given no
  plaintext for the ciphertexts it collects.

The scheme meets IND-COA if this adversary learns nothing about a payload
beyond its length, which is to say it cannot tell the ciphertext of a payload
from the ciphertext of any other payload of the same length. The same game is
applied to identity: given two advertisements, the adversary should not be able
to tell whether one device sent both.

Ciphertext-only is the model that matches the protocol. The device transmits
and never receives, so it gives no decryption or verification oracle, and the
payload comes from the application, not from the attacker. Two cases fall
outside it and are noted where they change a result: an attacker who knows or
influences the payload (a sensor it can stimulate, a value it can read
elsewhere), and an attacker who submits advertisements to the backend, which
is a forgery attempt and is covered by the threat models.


Additional references
*********************

* `FIPS 197 - Advanced Encryption Standard (AES): <https://nvlpubs.nist.gov/nistpubs/FIPS/NIST.FIPS.197-upd1.pdf>`_

* `NIST - Recommendation for Key Derivation Using Pseudorandom Functions <https://nvlpubs.nist.gov/nistpubs/SpecialPublications/NIST.SP.800-108r1-upd1.pdf>`_
