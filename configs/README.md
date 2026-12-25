# eboot Configuration Schemas

Machine-readable boot configuration contracts shared with ebuild, plus the
board-to-flash-tool table used by eFlash. ebuild is meant to generate
`boot.yaml` files in the `boot.schema.yaml` format; eboot renders them into C
and linker fragments deterministically with `scripts/generate_config.py`.

The ebuild-side names below (`EosConfigGenerator`, `EosConfigValidator`,
`EosBootIntegrator`, `ebuild generate-boot`) live in the ebuild repository and
are not part of this tree.

## Files

| File | Purpose | Produced by | Read by (in this repo) |
|---|---|---|---|
| `boot.schema.yaml` | Boot config format: board, arch, flash, layout, policy, image, RTOS params | Hand-written | Nothing parses it; it documents the input `scripts/generate_config.py` expects |
| `example_boot.yaml` | Example `boot.yaml` for the STM32F407 (1 MB flash), matching `boards/stm32f4/board_stm32f4.h` | Hand-written | `tests/unit/test_example_boot_config.py`; the check in `CONTRIBUTING.md` and `AGENTS.md` |
| `flash_layout.schema.yaml` | Flash partitioning constraints, rules and three typical layouts | Hand-written | Nothing parses it; the rules are meant for ebuild's validator |
| `image.schema.yaml` | 156-byte v2 image header format and signing specs, generated from `include/eos_image.h` | `tools/gen_image_schema.py` | `tests/unit/test_image_schema.py`; ebuild packer/signer; any consumer of the image format |
| `flash_tools.yaml` | Per-board flash tool, commands and setup hints for 26 boards | Hand-written | `tools/eflash.py` |

## Integration flow

```text
ebuild (external) → boot.yaml in the boot.schema.yaml format
                      ↓
python scripts/generate_config.py boot.yaml <out_dir>
  ├── eboot_generated_layout.h   (#define constants)
  └── eboot_generated_memory.ld  (linker MEMORY block)
```

No file in this tree includes `eboot_generated_layout.h` or
`eboot_generated_memory.ld` today. A board build selects its flash layout
from the board port (`boards/<board>/board_<board>.h`) and its linker
scripts, not from these files:

```bash
# Debug build; any other build type of a real board also needs
# -DEBLDR_PRODUCTION_KEY=<64 hex> or -DEBLDR_ALLOW_DEV_KEY=ON
cmake -B build -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
```

## Using generate_config.py

```bash
# Render C artifacts from a boot.yaml (no LLM, pure template rendering)
python scripts/generate_config.py configs/example_boot.yaml generated/

# Output:
#   generated/eboot_generated_layout.h
#   generated/eboot_generated_memory.ld
```

- Usage: `generate_config.py <boot.yaml> [output_dir]`. `output_dir` defaults
  to `generated` and is created if missing. With no arguments the script
  prints the usage line and exits with status 1.
- Needs PyYAML (`yaml.safe_load`). The top-level `boot:` key is optional;
  without it the whole document is read as the boot config.
- The script does not validate the input against `boot.schema.yaml` or
  `flash_layout.schema.yaml`: it does not check sizes, alignment, overlap,
  required regions or enum values. Validate before running it.
- `eboot_generated_layout.h` contains:
  - `EBOOT_FLASH_BASE`, `EBOOT_FLASH_SIZE`
  - for every key under `layout`: `EBOOT_<NAME>_OFFSET`, `EBOOT_<NAME>_ADDR`
    (`flash_base + offset`), `EBOOT_<NAME>_SIZE`
  - `EBOOT_MAX_BOOT_ATTEMPTS` (default 3), `EBOOT_WATCHDOG_MS` (default 5000),
    `EBOOT_REQUIRE_SIGNATURE`, `EBOOT_ANTI_ROLLBACK` (1 only when the key is
    present and true; a missing key gives 0)
  - `EBOOT_HASH_ALGO`, `EBOOT_SIGN_ALGO` as strings (defaults `"sha256"`,
    `"ed25519"`)
  - when `rtos` is present: `EBOOT_RTOS_TYPE`, `EBOOT_MPU_MODE`,
    `EBOOT_RTOS_TICK_HZ`, `EBOOT_RTOS_PRIORITIES`
- `eboot_generated_memory.ld` has one `MEMORY` entry per `layout` key; regions
  whose name contains `stage` are `(rx)`, all others `(rw)`.

## Schema details

### boot.schema.yaml

- Required: `board` (an eboot board port name), `arch` (one of `arm`,
  `arm64`, `riscv32`, `riscv64`, `xtensa`, `x86_64`), `flash_base` (hex
  string), `flash_size` (bytes), `layout`.
- Layout: `stage0` (max 16384 bytes), `stage1` (max 65536 bytes),
  `bootctl_primary` and `bootctl_backup` (default 4096 bytes each), `slot_a`;
  `slot_b` is optional (absent means single-slot, no A/B update). Offsets are
  hex strings relative to `flash_base`.
- Policy: `max_boot_attempts` (default 3), `watchdog_timeout_ms` (default
  5000), `require_signature` (default true), `anti_rollback` (default true).
- Image: `header_version` (default 1), `hash_algo` (`sha256`, `sha512`),
  `sign_algo` (`ed25519`, `rsa2048`, `rsa4096`, `ecdsa_p256`).
- RTOS (optional): `type` (`freertos`, `zephyr`, `nuttx`, `baremetal`,
  `linux`), `mpu_mode` (`disabled`, `protected`, `isolated`), `tick_rate_hz`,
  `num_priorities`.

The `image` enums are wider than what the bootloader accepts. The image
format eBoot verifies is v2 only, the payload hash is SHA-256 (or CRC32), and
only Ed25519 signatures verify; see `image.schema.yaml` below.

### example_boot.yaml

- STM32F407 with 1 MB of flash at `0x08000000`: stage0 16 KB at `0x0`,
  stage1 48 KB at `0x4000`, slot A and slot B 256 KB each at `0x20000` and
  `0x60000`, bootctl primary and backup 128 KB each at `0xC0000` and
  `0xE0000`. Each region owns whole flash sectors.
- The boot log (sector 4) and the recovery image (sector 9) are not
  `boot.yaml` regions.
- `tests/unit/test_example_boot_config.py` runs the documented command on it,
  checks the regions fit the flash without overlap, and pins them to the
  `STM32F4_*` defines in `boards/stm32f4/board_stm32f4.h`.

### flash_layout.schema.yaml

- Constraints: `stage0_max_size` 16384, `stage1_max_size` 65536,
  `bootctl_size` 4096, `min_slot_size` 32768, `alignment` 4096.
- Rules: stage0 and stage1 size limits, primary and backup bootctl both
  present and the same size, every offset aligned, no overlap, everything
  within `flash_size`.
- Typical layouts for 256 KB, 1 MB and 2 MB flash.
- Real parts may need larger regions than these defaults: the STM32F4
  example uses 128 KB bootctl regions because each one must own whole flash
  sectors.

### image.schema.yaml

- 156-byte v2 header: magic, version, size, load and entry address, image
  version, flags, SHA-256 hash, signature type and length, TLV length and
  hash, signature
- Generated from `include/eos_image.h` — do not edit by hand:
  `python tools/gen_image_schema.py` (options `--out` and `--cc`; the
  compiler defaults to `$CC`, then `cc`)
- `tests/unit/test_image_schema.py` regenerates it and fails if the committed
  file differs
- Verification flow: magic → slot fit → hash → signature over the 92-byte
  signed prefix → TLV anti-rollback → accept; the stage1→payload handoff is
  contracted in `docs/design/stage1-payload-handoff.md`
- eBoot itself parses `include/eos_image.h`, not this file; the schema is the
  machine-readable contract for ebuild's packer/signer and any future consumer

### flash_tools.yaml

- Top-level `boards:` map, one entry per board, read by
  `load_board_configs()` in `tools/eflash.py`.
- Keys per board: `arch`, `tool`, `tool_check`, `interface`, `flash_address`,
  `flash_command`, `erase_command`, `reset_command`, `install_hint`, `notes`;
  optional `verify_command`, `extra_args`, and `custom_handler` (`rpi4` or
  `qemu`) for boards that are not flashed with a single command.
- Command templates may use `{image}`, `{address}`, `{board}`, `{port}` and
  `{device}`; `tools/eflash.py` substitutes them before running the command.
- Usage and adding a board: `docs/eflash.md`.
