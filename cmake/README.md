# cmake/

CMake modules included by the top-level `CMakeLists.txt`. Toolchain files are
not here; they are in [`toolchains/`](../toolchains/).

| File | Purpose |
|---|---|
| [`ProductionKey.cmake`](ProductionKey.cmake) | Validates the production Ed25519 public key and generates the C source that compiles it in as the trust anchor |

This page also documents the two configure-time gates in `CMakeLists.txt` that
decide whether a build may fall back to the development key
(`EBLDR_ALLOW_DEV_KEY`) or run without anti-rollback
(`EBLDR_ALLOW_NO_ROLLBACK_COUNTER`), because they use the same definition of a
release-shaped build.

## Why a production key is needed

`core/keystore.c` reads the image-signing public key from OTP on boards that
implement `otp_read` (today only `stm32f4`). On every other board it uses a key
compiled into `eboot_core`:

- with `EBLDR_PRODUCTION_KEY` set, the key given at configure time
  (`ebldr_production_key[]`);
- otherwise the RFC 8032 section 7.1 TEST 1 public key
  (`d75a9801…f707511a`), whose secret key is printed in the RFC. Anyone can
  sign images that such a build accepts. `core/keystore.c` emits a `#warning`
  on every compile in this case.

## `ProductionKey.cmake`

Included unconditionally from `CMakeLists.txt`. It defines one variable and two
functions; it does not add targets or options itself.

### `EBLDR_DEV_KEY_HEX`

The development key as 64 lower-case hex characters. Used to refuse it as a
production key.

### `ebldr_check_production_key_hex(hex)`

Stops the configure with `FATAL_ERROR` unless `hex`:

1. is exactly 64 hexadecimal characters (either case);
2. is not `EBLDR_DEV_KEY_HEX` (compared case-insensitively);
3. passes `tools/check_production_key.py`, which decodes it as an edwards25519
   point and requires it to be in the prime-order subgroup and not the
   identity — the same acceptance rule as `core/ed25519_verify.c`.

Step 3 needs a Python 3 interpreter (`find_package(Python3 COMPONENTS
Interpreter)`). If none is found, the configure fails; the key is never
compiled in unchecked. A key that fails step 3 would produce a device that
refuses every image.

### `ebldr_write_production_key_source(hex out)`

Calls `ebldr_check_production_key_hex()`, then writes a C file to `out`
defining:

```c
const uint8_t ebldr_production_key[EOS_ED25519_PUB_KEY_SIZE] = { ... };
```

declared in `include/eos_production_key.h`. The content is written to
`out.in` and copied with `configure_file(... COPYONLY)`, so `out` is only
rewritten (and `core/keystore.c` rebuilt) when the key changes.

Callers:

- `CMakeLists.txt`, when `EBLDR_PRODUCTION_KEY` is non-empty: writes
  `${CMAKE_BINARY_DIR}/generated/production_key.c`, adds it to `eboot_core`
  and defines `EBLDR_PRODUCTION_KEY=1` on `eboot_core`, which makes
  `core/keystore.c` use `ebldr_production_key[]` instead of the development
  key.
- `tests/CMakeLists.txt`: writes a fixture key (RFC 8032 TEST 2 public key)
  for `test_keystore_production`, so the production branch of
  `core/keystore.c` is compiled and tested on every host test build.

## Cache variables

Defined in `CMakeLists.txt`:

| Variable | Type | Default | Meaning |
|---|---|---|---|
| `EBLDR_PRODUCTION_KEY` | `STRING` | `""` | Raw Ed25519 public key, 64 hex characters, compiled in as the trust anchor on boards without OTP |
| `EBLDR_ALLOW_DEV_KEY` | `BOOL` | `OFF` | Lets a release-shaped build of a real board configure without `EBLDR_PRODUCTION_KEY`, i.e. with the development key |
| `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` | `BOOL` | `OFF` | Defines `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`, so `eos_rollback_verify()` accepts images on a board with no monotonic counter (anti-rollback off) |

`EBLDR_ALLOW_DEV_KEY` has no effect on the compiled code; it only relaxes the
configure gate. `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` changes the code: without
it, a board whose `monotonic_read` returns `EOS_ERR_NOT_SUPPORTED` (every board
except `stm32f4`) refuses every image.

## The gates

Both gates treat a build as release-shaped when `EBLDR_BOARD` is not `none`
and `CMAKE_BUILD_TYPE`, upper-cased, is not `DEBUG`. That includes `Release`,
`MinSizeRel`, `RelWithDebInfo` and an empty build type. Host builds
(`EBLDR_BOARD=none`, the default, used for unit tests) and Debug builds of a
board are never gated. The gates run at configure time and do not depend on
whether a cross toolchain is in use.

| `EBLDR_BOARD` | Build type | `EBLDR_PRODUCTION_KEY` | `EBLDR_ALLOW_DEV_KEY` | Result |
|---|---|---|---|---|
| any | any | set, valid | any | Production key compiled in (`EBLDR_ALLOW_DEV_KEY` ignored) |
| any | any | set, invalid | any | Configure fails in `ProductionKey.cmake` |
| real board | not Debug | empty | `OFF` | Configure fails (key gate) |
| real board | not Debug | empty | `ON` | Development key compiled in |
| real board | Debug | empty | any | Development key compiled in |
| `none` | any | empty | any | Development key compiled in |

| `EBLDR_BOARD` | Build type | `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` | Result |
|---|---|---|---|
| any | any | `OFF` | Anti-rollback enforced; boards without a counter refuse every image |
| real board | not Debug | `ON` | Configure fails (rollback gate) |
| real board | Debug | `ON` | Anti-rollback off on boards without a counter |
| `none` | any | `ON` | Anti-rollback off on boards without a counter |

### How the two options interact

They are independent. The key gate runs first (`CMakeLists.txt`, after
`include(cmake/ProductionKey.cmake)`), then the rollback gate. Passing
`EBLDR_ALLOW_DEV_KEY=ON` does not relax the rollback gate, and a production
key does not either: a release-shaped board build with
`EBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON` always fails. So the only way to build a
real board with both the development key and anti-rollback disabled is a
Debug build.

Example errors (from `-DEBLDR_BOARD=stm32f4`):

```text
CMake Error at CMakeLists.txt:88 (message):
  EBLDR_PRODUCTION_KEY is not set: a MinSizeRel build of board 'stm32f4'
  would compile in the RFC 8032 test key as its trust anchor, and anyone can
  sign for that key.  Only a Debug build is exempt.  ...

CMake Error at CMakeLists.txt:113 (message):
  EBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON: a Release build of board 'stm32f4'
  would boot and install any signed image with anti-rollback disabled.  Only
  a Debug build is exempt.  ...
```

The configure prints which anchor it chose:

```text
--   Trust anchor: production key from EBLDR_PRODUCTION_KEY
--   Trust anchor: RFC 8032 test key (development only; see core/keystore.c)
```

### Related: `EBLDR_DEBUG_BUILD`

`CMakeLists.txt` also defines the `EBLDR_DEBUG_BUILD` compile definition for a
Debug, cross-compiled build of a real board. It makes stage-0 skip the debug
lock and the bootloader write protection (`stage0/hw_init_minimal.c`), and makes
`eos_debug_lock_apply()` (`core/debug_lock.c`) and
`eos_bootloader_protect_apply()` (`core/bootloader_protect.c`) return `EOS_OK`
without touching the hardware under the production policy. It is not a cache
option and is independent of the two options above.

## Configuring a production build

1. Generate the signing key pair and keep the private key offline (see
   [Key Lifecycle](../docs/key_lifecycle.md)). `tools/sign_image.py --genkey
   --output keys/` writes `keys/public_key.hex`, the value for
   `EBLDR_PRODUCTION_KEY` (it needs the Python `cryptography` package).
2. Optionally check the key on its own:

   ```bash
   python3 tools/check_production_key.py "$(cat keys/public_key.hex)"
   ```

   Exit code 0 means accepted, 1 refused, 2 wrong usage. Also compare the hex
   against the generated public key file before storing it: a mistyped key
   can still be a valid point, and no check on the key alone detects that.
3. Configure with Python 3 on `PATH`, a non-Debug build type, the key, and
   neither `EBLDR_ALLOW_DEV_KEY` nor `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`:

   ```bash
   cmake -B build/stm32f4-rel \
     -DEBLDR_BOARD=stm32f4 \
     -DCMAKE_BUILD_TYPE=Release \
     -DEBLDR_PRODUCTION_KEY="$(cat keys/public_key.hex)" \
     -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
   cmake --build build/stm32f4-rel --parallel
   ```

   Confirm the configure output says `Trust anchor: production key from
   EBLDR_PRODUCTION_KEY`.
4. Check the artifacts do not contain the development key:

   ```bash
   python3 tools/check_no_dev_anchor.py build/stm32f4-rel
   ```

   It searches `.elf`, `.bin`, `.a`, `.o`, `.obj`, `.efi`, `.hex` and `.uf2`
   files (decoding Intel HEX and UF2) and exits 1 on a hit or an undecodable
   file. `.github/workflows/release.yml` runs both tools: the key check once
   on the `EBLDR_PRODUCTION_KEY_HEX` secret, and the scan after every board
   build.

## Limitations

- On `stm32f4` the trust anchor is read from OTP, not from
  `EBLDR_PRODUCTION_KEY`; the compiled-in key is not used there even when set.
  The gate still applies to `stm32f4` builds.
- The gates cannot see a Debug build flashed to a device, a build that passes
  `EBLDR_ALLOW_DEV_KEY=ON`, or a fork that removes them.
- Only `stm32f4` implements a monotonic counter, so a release-shaped build of
  any other board configures but refuses every image at boot and install.
- `ProductionKey.cmake` lines 34–37 describe a missing Python 3 as a warning;
  the code (lines 66–78) makes it a fatal error, as described above.
