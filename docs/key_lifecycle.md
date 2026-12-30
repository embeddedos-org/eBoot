# Key Lifecycle Management — eBootloader

> **Last updated:** 2026-12-24
>
> **Applies to:** Ed25519 signing keys used for firmware image verification in the eBootloader secure boot chain.

---

## 1. Overview

eBootloader uses **Ed25519** (RFC 8032) digital signatures to verify firmware image authenticity and integrity. This document defines the full lifecycle of the signing keypair — from generation through rotation, revocation, and emergency response.

```text
┌──────────────┐     ┌──────────────┐     ┌──────────────┐
│  Generate    │────>│   Deploy     │────>│   Verify     │
│  Keypair     │     │   Public Key │     │   at Boot    │
└──────────────┘     └──────────────┘     └──────────────┘
       │                    │                     │
       │              ┌─────┴─────┐               │
       │              │ Key Slot 0│               │
       │              │ Key Slot 1│               │
       │              └───────────┘               │
       │                                          │
       ▼                                          ▼
┌──────────────┐                          ┌──────────────┐
│   Rotate     │                          │   Revoke     │
│   (new key)  │                          │ (OTP mask)   │
└──────────────┘                          └──────────────┘
```

---

## 2. Ed25519 Keypair Generation

### 2.1 Algorithm Specification

| Parameter | Value |
|---|---|
| Algorithm | Ed25519 (EdDSA over Curve25519) |
| Private key size | 32 bytes |
| Public key size | 32 bytes |
| Signature size | 64 bytes |
| Hash function | SHA-512 (internal to Ed25519) |
| Reference | RFC 8032, Section 5.1 |

### 2.2 Generation Procedure

**Prerequisites:**
- Air-gapped workstation running a hardened OS (no network interfaces active)
- Hardware random number generator (TRNG) or `/dev/random` with sufficient entropy
- OpenSSL ≥ 1.1.1, or Python with the `cryptography` package for `tools/sign_image.py --genkey`

**Steps:**

```bash
# 1. Generate Ed25519 private key (PEM format)
openssl genpkey -algorithm Ed25519 -out eboot_signing_key.pem

# 2. Extract public key
openssl pkey -in eboot_signing_key.pem -pubout -out eboot_signing_pub.pem

# 3. Export raw 32-byte public key for embedding
openssl pkey -in eboot_signing_key.pem -pubout -outform DER | \
    tail -c 32 > eboot_signing_pub.raw

# 4. Generate SHA-256 hash of public key (optional; tools/eos_sign.py
#    computes it itself for the EOS_TLV_KEYHASH entry, and the boot path
#    does not check that entry)
sha256sum eboot_signing_pub.raw > eboot_signing_pub.sha256

# 5. Verify the keypair
echo "test" | openssl pkeyutl -sign -inkey eboot_signing_key.pem | \
    openssl pkeyutl -verify -pubin -inkey eboot_signing_pub.pem
```

**Alternative — using eBootloader tooling:**

```bash
# Generate the keypair and the value the bootloader build takes as its
# trust anchor. Writes keys/private.pem, keys/public.pem and
# keys/public_key.hex (64 hex characters). There is no header to embed:
# the anchor is compiled in at configure time from the flag below.
python3 tools/sign_image.py --genkey --output keys/
cmake -B build -DEBLDR_BOARD=<board> -DCMAKE_BUILD_TYPE=Release \
      -DEBLDR_PRODUCTION_KEY=$(cat keys/public_key.hex)
```

### 2.3 Key Storage After Generation

| Storage Location | Content | Access Control |
|---|---|---|
| HSM or air-gapped vault | Private key (`eboot_signing_key.pem`) | Two-person access; encrypted at rest |
| CI/CD signing server | Private key (encrypted) | Build system service account only |
| Source repository | **Never** — private keys must never be committed | N/A |

---

## 3. Public Key Embedding

### 3.1 Compiled-In Key (Default)

The public key is compiled into the bootloader. `eos_keystore_init()`
(`core/keystore.c`) uses it only when the board has no OTP at all — when
`eos_hal_otp_read()` returns `EOS_ERR_NOT_SUPPORTED` because the board port
provides no `otp_read` hook. Today that is every board under `boards/`
except `stm32f4`, the only port with `otp_read`; on every other board the
compiled-in key *is* the trust anchor. On STM32F4 the key comes from OTP
(§3.2) and the compiled-in key is not used, even if the OTP slots are
unprovisioned or the OTP read fails.

**Which key gets compiled in is a configure-time decision:**

```bash
# A real key: the raw 32-byte Ed25519 public key as 64 hex characters,
# e.g. eboot_signing_pub.raw from §2.2 step 3, hex-encoded.
cmake -B build -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Release \
      -DEBLDR_PRODUCTION_KEY=3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c
```

`cmake/ProductionKey.cmake` checks the value (exactly 64 hex characters, not
the development key, and — through `tools/check_production_key.py` — a point
in the prime-order subgroup of edwards25519; the configure fails if `python3`
is not found), generates `build/generated/production_key.c`
defining `ebldr_production_key[]` (declared in `include/eos_production_key.h`),
compiles it into `eboot_core`, and defines `EBLDR_PRODUCTION_KEY` so
`core/keystore.c` uses that symbol in place of its development key.

**Without `EBLDR_PRODUCTION_KEY` the compiled-in key is the development key**
(§7.4), and the build says so with a `#warning` on every compile of
`core/keystore.c`. **Any build of a real board (`EBLDR_BOARD` other than
`none`) that is not `CMAKE_BUILD_TYPE=Debug` refuses to configure** in that
state — `Release`, `MinSizeRel`, `RelWithDebInfo`, any spelling, or no build
type. For example, `-DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=MinSizeRel`:

```text
CMake Error at CMakeLists.txt:88 (message):
  EBLDR_PRODUCTION_KEY is not set: a MinSizeRel build of board 'stm32f4'
  would compile in the RFC 8032 test key as its trust anchor, and anyone can
  sign for that key.  Only a Debug build is exempt.  Pass
  -DEBLDR_PRODUCTION_KEY=<64 hex characters> (the raw Ed25519 public key),
  or, for a bring-up or CI build that will never reach a device,
  -DEBLDR_ALLOW_DEV_KEY=ON.
```

`-DEBLDR_ALLOW_DEV_KEY=ON` is the one way past the gate. It exists for
bring-up on a bench and for CI cross-compiles that only check the tree
builds; it is never passed by `.github/workflows/release.yml`, and
`tests/unit/test_release_workflow_production_key.py` fails if it ever is.
`tests/unit/test_production_key_gate.py` runs real configures against the
tree and pins each of the behaviours above.

**Verification** uses whatever the keystore selected: `eos_image_verify_signature()`
takes the active key from `eos_keystore_get_active_key()` and checks the
Ed25519 signature over the signed header prefix (`EOS_IMG_SIGNED_LEN`).

### 3.2 OTP/eFuse Key Storage

For devices with one-time-programmable memory (today only `stm32f4`
implements `otp_read`/`otp_write`). Offsets are the values passed to
`eos_hal_otp_read()` (`core/keystore.c`, `core/secure_boot.c`):

| Field (label, not a code symbol) | OTP offset | Size | Description |
|---|---|---|---|
| `pubkey_slot_0` | `0x100` | 32 bytes | Primary public key |
| `pubkey_slot_1` | `0x120` | 32 bytes | Backup public key |
| `key_revoke_mask` | `0x140` | 1 byte read | A cleared (burned) bit N revokes slot N (bits 0 and 1 are used); the erased byte (`0xFF`) revokes nothing |
| `security_version` | `0x144` | 4 bytes | Monotonic counter for anti-rollback (unary fuse bitmap on STM32F4, §6.1) |
| recovery secret | `0x180` | — | Used by `core/recovery.c`; not part of the keystore |

`core/secure_boot.c` reads the same 32 bytes at `0x100` as a SHA-256 key
hash (`OTP_KEY_HASH_OFFSET`), not as the raw slot-0 key, in `eos_secure_boot()`
step 4 and `eos_secure_boot_verify_key()`. Neither function is on the
stage-1 boot path; with `require_signature` set, `eos_secure_boot()` refuses
every image when that field is non-zero or cannot be read.

How `eos_keystore_init()` reads this:

- A slot counts as provisioned only if its 32 bytes are neither all `0x00`
  nor all `0xFF`.
- If the board has OTP and the slot-0 or slot-1 read fails, the keystore
  returns `EOS_ERR_KEY`; it does not fall back to the compiled-in key.
- If the revoke-mask read fails, every OTP slot is treated as revoked, so
  no key is handed out.
- If neither OTP slot is provisioned, there is no active key and every
  signature check fails with `EOS_ERR_KEY`.

Revocation is clear-to-revoke (#183): OTP bits only clear, so burning a
bit is the only way a revocation can persist — the STM32F4 `otp_write`
refuses any write that asks to set a bit, which is what the old
set-to-revoke encoding asked it to do. The same old reading made an
erased revoke byte mean both slots revoked. Provisioning leaves the
revoke byte erased, which is the unrevoked state; nothing has to be
written first, and a revoked slot can never be un-revoked.

`eos_keystore_revoke_slot()` burns the bit and reports a failed read or
write; the in-RAM revocation applies for the current boot either way.

There is no in-tree provisioning path: no tool or recovery command writes
the key slots, and nothing outside the unit tests calls
`eos_keystore_revoke_slot()`. Provisioning and revocation have to be done
by board-specific production code or an external programmer.

**Advantages over compiled-in:**
- Public key cannot be modified by flash reprogramming
- Key revocation is permanent (OTP bits are one-way)
- Survives complete flash erase

### 3.3 Secure Element Key Storage

**Not implemented.** No secure-element driver or API exists in this repository. The table below is a design sketch for an external secure element (e.g., ATECC608B, OPTIGA Trust M); none of these functions exist:

| Operation | API |
|---|---|
| Store public key | `se_write_slot(slot_id, pubkey, 32)` |
| Verify signature | `se_verify_ed25519(slot_id, hash, sig)` |
| Read key hash | `se_read_slot_hash(slot_id, hash_out)` |

With such a design the secure element would perform the signature verification internally, and the public key would be protected from modification by the SE's tamper-resistant hardware.

---

## 4. Dual-Key Slot Support

The keystore has **two key slots** (`EOS_KEY_SLOTS` = 2). Both are only populated on a board with OTP; with the compiled-in key there is exactly one key, in slot 0. At any time only **one** slot — the active slot — verifies signatures.

### 4.1 Key Slot Architecture

```text
┌─────────────────────────────────┐
│        Image Header             │
│   sig_type = ED25519            │
│   signature[64]                 │
│   (signed with either key)      │
└──────────────┬──────────────────┘
               │
        ┌──────┴──────┐
        ▼             ▼
  ┌──────────┐  ┌──────────┐
  │ Slot 0   │  │ Slot 1   │
  │ Primary  │  │ Backup   │
  │ pubkey   │  │ pubkey   │
  └──────────┘  └──────────┘
   active if       active only if slot 0
   provisioned     is unprovisioned or revoked
   and not revoked
```

"Signed with either key" is true only across a revocation: before slot 0
is revoked only the slot-0 key verifies, afterwards only the slot-1 key.

### 4.2 Verification Algorithm

`eos_image_verify_signature()` (`core/image_verify.c`) does not try each slot.
It calls `eos_keystore_init()` and `eos_keystore_get_active_key()` and
verifies with that one key:

1. `eos_keystore_init()` sets the active slot to the first slot that is
   provisioned and not revoked (slot 0 before slot 1).
2. `eos_keystore_get_active_key()` returns that slot's key, or
   `EOS_ERR_KEY` if there is none. `eos_image_verify_signature()` then
   returns `EOS_ERR_KEY`.
3. The Ed25519 signature over the header prefix (`EOS_IMG_SIGNED_LEN`) is
   checked with the active key, twice. Any failure → `EOS_ERR_SIGNATURE`.
   An image signed with the non-active slot's key is refused.

`eos_keystore_find_by_hash()` can find a non-revoked slot by the SHA-256 of
its key, but no verification path calls it.

### 4.3 Slot Assignment Convention

| Slot | Purpose | Typical Usage |
|---|---|---|
| Slot 0 | Primary production key | Signs all production firmware releases |
| Slot 1 | Backup / rotation target | Receives new key during rotation; becomes new primary |

---

## 5. Key Rotation Procedure

Key rotation replaces the active signing key. Because only one slot verifies at a time (§4.2), the current code does not let a device accept both the old and the new key during a transition window; the switch happens at the moment slot 0 is revoked.

### 5.1 Rotation Timeline

```text
Phase 1: Prepare          Phase 2: Cut over         Phase 3: Clean up
(before rotation)         (per device)              (after fleet cut-over)

┌─────────────────┐      ┌─────────────────┐      ┌─────────────────┐
│ Generate new    │      │ Revoke slot 0   │      │ Destroy old     │
│ keypair         │      │ (clear the bit) │      │ private key     │
│                 │      │                 │      │                 │
│ Provision new   │      │ Slot 1 becomes  │      │ Raise security  │
│ pubkey in OTP   │      │ the active key  │      │ counter in new  │
│ slot 1          │      │                 │      │ images if old   │
│                 │      │ Install images  │      │ images must not │
│ Keep signing    │      │ signed with the │      │ boot            │
│ with OLD key    │      │ NEW key         │      │                 │
└─────────────────┘      └─────────────────┘      └─────────────────┘
```

### 5.2 Step-by-Step Procedure

**OTP boards (STM32F4):**

1. Generate the new Ed25519 keypair on an air-gapped workstation (see §2.2).
2. Write the new public key to OTP slot 1 (`0x120`). There is no in-tree tool for this (§3.2).
3. Keep signing firmware with the old key. While slot 0 is provisioned and not revoked, slot 1 is ignored.
4. Revoke slot 0 by clearing bit 0 of the revoke mask, for example with `eos_keystore_revoke_slot(ks, 0)` from board-specific code (no in-tree caller exists).
5. From the next keystore initialisation, only the new key verifies. Images already in slots A and B that were signed with the old key now fail the scan, and `fw_update` refuses old-key images at install time. Plan how each device gets a new-key image (for example through UART recovery) before revoking; the in-tree code has no sequence that keeps a bootable image across the switch.
6. Destroy the old private key material.
7. Slot 0 cannot be reused: OTP bits cannot be set again, so a device supports one rotation (slot 0 → slot 1).

**Boards with a compiled-in key (every board except STM32F4):**

1. Generate the new keypair (§2.2).
2. Rebuild with `-DEBLDR_PRODUCTION_KEY=<new key>`. The key is in `eboot_core`, which stage-1 links, and stage-0 pins the stage-1 bytes by a build-time SHA-256 (`EBLDR_VERIFY_STAGE1`), so stage-0 and stage-1 must be reflashed together.
3. Reflash the bootloader with a debug probe or the SoC's ROM bootloader (see the §8.2 note), then install application images signed with the new key.

### 5.3 Rotation Checklist

- [ ] New keypair generated on air-gapped workstation
- [ ] New public key tested in CI with `sign_image.py --verify`
- [ ] New public key provisioned (OTP slot 1) or bootloader rebuilt and reflashed with it, and confirmed on a test device
- [ ] A path to deliver new-key-signed images to every device after cut-over is in place
- [ ] Old key revocation applied (OTP bit; compiled-in boards: old bootloader replaced)
- [ ] Old private key material securely destroyed
- [ ] Key inventory updated in HSM management system
- [ ] Security counter incremented

---

## 6. Anti-Rollback Counter and Key Revocation

Keys are revoked through the OTP revoke mask (§3.2). The monotonic counter does not revoke keys; it stops older images — including images signed with a key that has since been rotated out, if they still verify — from booting once the floor has been raised.

### 6.1 Security Version Counter

The security version is a monotonic counter that can only increment. It is reached through the board ops `monotonic_read`/`monotonic_increment`; only the OTP row below is implemented in this repository (STM32F4). Possible storage:

| Storage | Mechanism | Reversibility |
|---|---|---|
| OTP/eFuse | One-time programmable bits | Irreversible |
| Dedicated flash sector | Counter with anti-tearing write | Reversible (with flash access) |
| Secure element | SE-managed counter | Irreversible |

On STM32F4 the OTP counter is a unary fuse bitmap in the
`security_version` field: the value is the number of cleared (0) bits in
the four bytes at OTP offset `0x144`, so the floor can only rise and each
increment burns exactly one fuse. Four bytes hold 32 steps; see
`docs/secure_boot_chain.md` §4.1. The encoding is the board's
(`boards/stm32f4`); `eos_secure_boot_update_rollback()` advances it
through the monotonic counter rather than writing a value, because OTP
bits only clear and a value write could not raise it.

### 6.2 Revocation Flow

The image's counter is the `EOS_TLV_MIN_SEC_VER` TLV (authenticated through `tlv_len`/`tlv_hash` in the signed header prefix), not a header field. An image without it counts as 0.

```text
Image TLV:  EOS_TLV_MIN_SEC_VER = 5
Device OTP: security_version    = 5   → ACCEPT (5 ≥ 5)

Image TLV:  EOS_TLV_MIN_SEC_VER = 4
Device OTP: security_version    = 5   → REJECT (4 < 5, EOS_ERR_ANTI_ROLLBACK)

Image TLV:  EOS_TLV_MIN_SEC_VER = 6
Device OTP: security_version    = 5   → ACCEPT (6 ≥ 5)
                                        OTP raised to 6 only when the image
                                        is confirmed (eos_rollback_commit())
```

A board without a counter refuses every image (`EOS_ERR_NOT_SUPPORTED`) unless built with `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`, which CMake allows only for Debug builds and `EBLDR_BOARD=none`. See [Secure Boot Chain](secure_boot_chain.md) §4.1 for staging and commit.

Neither `tools/sign_image.py` nor `tools/eos_sign.py` has an option to emit `EOS_TLV_MIN_SEC_VER`; only the test fixture generators (`tools/gen_fw_update_test_sigs.py`, `tools/gen_bootloader_replace_fixture.py`) write it.

### 6.3 Counter Management Rules

1. **Never decrement.** The counter is monotonic — `eos_rollback_commit()` and `eos_secure_boot_update_rollback()` return `EOS_OK` without burning anything for a lower value, and refuse an advance larger than `EOS_ROLLBACK_MAX_STEP` (16).
2. **Increment on key rotation.** Every key rotation bumps the security version by 1.
3. **Increment on critical CVE.** A security-critical fix may bump the counter to prevent rollback to vulnerable versions.
4. **Coordinate with fleet.** Before incrementing, ensure the new firmware is available for all devices.

---

## 7. Production vs. Development Key Separation

### 7.1 Key Environments

| Environment | Key Purpose | Storage | Signing Authority |
|---|---|---|---|
| **Development** | Local builds, unit tests, CI | Plaintext PEM in developer workspace | Any developer |
| **Staging** | Pre-production validation | Encrypted PEM on staging build server | Release engineer |
| **Production** | Release firmware | HSM-protected; two-person authorization | Release manager + security officer |

### 7.2 Enforcement Mechanism

There is one switch, and it is structural rather than advisory:

- `core/keystore.c` compiles the development key under `#ifndef
  EBLDR_PRODUCTION_KEY` and the generated `ebldr_production_key[]` under
  `#else`. The two never coexist in one object.
- `CMakeLists.txt` defines `EBLDR_PRODUCTION_KEY` only when a key was given,
  and refuses a Release build of a real board that gives none (§3.1).
- `.github/workflows/release.yml` first runs `tools/check_production_key.py`
  on the `EBLDR_PRODUCTION_KEY_HEX` repository secret (a missing or empty
  secret fails), then passes the secret on every board configure; with the
  secret unset the value is empty and the configure fails closed. After every
  firmware build it runs `tools/check_no_dev_anchor.py build`, which searches
  every `.elf`, `.bin`, `.a`, `.o`, `.obj`, `.efi`, `.hex` and `.uf2` under
  `build/` (decoding Intel HEX and UF2 first) for the development key's 32
  bytes and fails the job on a hit or on a file it cannot decode.

Staging keys are not modelled: a staging build is a production-shaped build
configured with a staging public key.

### 7.3 Development Key Policy

| Rule | Rationale |
|---|---|
| Development private key is **committed** to the repository | Enables any developer to build and test signed images locally |
| Development key does not reach a production artifact **built through the gate** | Any build of a real board that is not `CMAKE_BUILD_TYPE=Debug` -- `Release`, `MinSizeRel`, `RelWithDebInfo`, any spelling, or no build type at all -- refuses to configure without `EBLDR_PRODUCTION_KEY` unless `EBLDR_ALLOW_DEV_KEY=ON` is passed explicitly; the key it accepts is checked to be a point in the prime-order subgroup (`tools/check_production_key.py`); and the release workflow validates the secret before any board is configured and scans every artifact for the development key's bytes (§3.1, §7.2). What the gate cannot see: a Debug build flashed to a device, a build that passes `EBLDR_ALLOW_DEV_KEY=ON`, or a fork that removes the gate. Those are policy, not mechanism. |
| Production key **never** appears in source control | Only the public key is embedded; private key stays in HSM |
| The stored `EBLDR_PRODUCTION_KEY_HEX` is checked against the generated `.pub` **before** it is stored | The configure-time and release-time checks refuse a key that is off the curve, of low order, or outside the prime-order subgroup -- but about **one in sixteen** single-hex-digit typos of a key lands on a *different valid key* inside the subgroup, which no check on the key alone can distinguish from the real one. That rate is derivable, not measured: a mutated encoding decodes to a curve point with probability about 1/2 and lands in the prime-order subgroup with probability 1/8. Measured counts for specific keys vary around it -- 52/960 for the development key, 64/960 for the RFC 8032 TEST 2 key, 75/960 for TEST 3. A device built on it refuses every image, with a green build. The only control for that case is comparing the secret to the `.pub` the key generator wrote, by eye or by `cmp`, before it enters the secret store. |
| Unit tests use the **development** key and a fixture key | `tools/gen_fw_update_test_sigs.py` signs fixtures with the RFC 8032 key; `tests/CMakeLists.txt` builds a fixture production key through `cmake/ProductionKey.cmake` so the production branch of `core/keystore.c` is compiled and tested. No staging key exists in CI. |

### 7.4 Well-Known Development Key

The development key is the RFC 8032 section 7.1 TEST 1 key pair. Its secret
scalar is printed in the RFC, so images signed with it are not authenticated
by anyone in particular:

```text
Public key (compiled in by core/keystore.c without EBLDR_PRODUCTION_KEY):
  d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a
Secret (RFC 8032 §7.1 TEST 1):
  9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60

WARNING: THIS KEY IS PUBLIC. Images signed with this key are NOT authenticated.
```

`tools/gen_fw_update_test_sigs.py` signs the unit-test fixtures with it, and
`tests/unit/test_keystore.c` checks that the compiled-in bytes are exactly
this key (an earlier revision of the array was off the curve, so nothing
could verify against it at all). `cmake/ProductionKey.cmake` refuses it as a
value for `EBLDR_PRODUCTION_KEY`.

---

## 8. Emergency Key Compromise Response

### 8.1 Compromise Classification

| Severity | Scenario | Response Time |
|---|---|---|
| **P0 — Confirmed compromise** | Private key material exposed publicly or to unauthorized party | Immediate (< 4 hours) |
| **P1 — Suspected compromise** | Unauthorized access to signing infrastructure detected | < 24 hours |
| **P2 — Precautionary** | Personnel change, infrastructure migration, policy violation | < 7 days |

### 8.2 P0 Response Procedure

```text
┌─ HOUR 0 ──────────────────────────────────────────────┐
│ 1. Notify security team: security@embeddedos.org      │
│ 2. Revoke compromised key in CI/CD pipeline           │
│ 3. Halt all firmware signing with compromised key     │
└───────────────────────────────────────────────────────┘
         │
┌─ HOURS 1-4 ───────────────────────────────────────────┐
│ 4. Generate emergency replacement keypair (§2.2)      │
│ 5. OTP boards: revoke the compromised slot (§5.2)     │
│    Compiled-in boards: build bootloader with new key  │
│ 6. Sign replacement application images with new key   │
│ 7. Deliver to devices (OTA, recovery, or probe)       │
└───────────────────────────────────────────────────────┘
         │
┌─ HOURS 4-24 ──────────────────────────────────────────┐
│ 8. Increment security version counter                 │
│ 9. Confirm the OTP revocation persisted per device    │
│ 10. Monitor fleet for devices still on old key        │
│ 11. Publish security advisory                         │
└───────────────────────────────────────────────────────┘
         │
┌─ DAYS 1-7 ────────────────────────────────────────────┐
│ 12. Root cause analysis                               │
│ 13. Update key management procedures                  │
│ 14. Rotate all related credentials                    │
│ 15. Post-incident review                              │
└───────────────────────────────────────────────────────┘
```

> **Note — bootloader-region protection:** on boards that declare a bootloader region (today: STM32F4, sectors 0–3), the HAL refuses ordinary bootloader-region writes with `EOS_ERR_WRITE_PROTECTED`, so step 7 cannot deliver an emergency *bootloader* by OTA. An in-band stage-1 replacement path now exists ([ADR-022](adr/ADR-022-bootloader-replacement-entry-point.md)), but ADR-022 records that it is not usable while stage-0 pins stage-1 by a build-time hash (`EBLDR_VERIFY_STAGE1`): the replaced stage-1 fails that check and the device enters recovery. Deliver an emergency bootloader with a debug probe (SWD/JTAG) or a mass erase and re-flash instead; application-slot OTA is unaffected.

### 8.3 Key Compromise Indicators

- Firmware images signed with the production key that were not produced by the authorized build pipeline
- Unauthorized access logs on the HSM or signing server
- Public disclosure of key material (paste sites, repositories, social media)
- Anomalous device behavior consistent with unauthorized firmware

### 8.4 Limitations

- **Compiled-in keys:** Devices with compiled-in public keys hold one key and require a bootloader update to rotate it. If the key is compromised and the device cannot receive OTA updates, physical UART recovery is required. On boards that declare a bootloader region, the emergency bootloader cannot be delivered by OTA — the HAL refuses bootloader-region writes (`EOS_ERR_WRITE_PROTECTED`); use a debug probe or mass erase (see the §8.2 note).
- **OTP/eFuse keys:** Once all OTP key slots are revoked, the device cannot verify any firmware. This is a permanent brick condition — plan key slots carefully.
- **Offline devices:** Devices not connected to the network cannot receive emergency key rotation. They remain vulnerable until physically recovered.

---

## References

- [Secure Boot Chain](secure_boot_chain.md)
- [Threat Model](threat_model.md)
- [Security Model](security.md)
- [Architecture](architecture.md)
- RFC 8032 — Edwards-Curve Digital Signature Algorithm (EdDSA)
