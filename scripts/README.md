# scripts/

Two helper scripts. Neither is part of the bootloader build: CMake does not
call them, and nothing in `core/`, `stage0/`, `stage1/`, `boards/` or
`CMakeLists.txt` reads what they produce.

| Script | Purpose | Used by |
|---|---|---|
| [`generate_config.py`](#generate_configpy) | Render a `boot.yaml` into a C header and a linker `MEMORY` block | `.github/workflows/nightly.yml` (job step "Test generate_config.py"), `tests/unit/test_example_boot_config.py` |
| [`check_board_config.sh`](#check_board_configsh) | Configure every board port with CMake and check that an unknown board is rejected | Nothing in CI or the test suites calls it |

## generate_config.py

Reads a boot configuration in the format of
[`configs/boot.schema.yaml`](../configs/boot.schema.yaml) (the `boot:` mapping
that ebuild produces) and writes two files. It is plain template rendering.

### Usage

```bash
python scripts/generate_config.py <boot.yaml> [output_dir]
python scripts/generate_config.py configs/example_boot.yaml /tmp/generated/
```

| Argument | Meaning |
|---|---|
| `boot.yaml` | Input YAML (required). The top-level `boot:` key is used if present, otherwise the whole document |
| `output_dir` | Output directory (default `generated`, relative to the current directory); created if missing |

Run it with `python`: the `#!/usr/bin/env python3` line is not the first line
of the file and the file is not marked executable, so `./scripts/generate_config.py`
does not work. It needs `pyyaml` (`requirements.txt`). With no argument it
prints a usage line and exits 1; on success it prints the two paths it wrote
and exits 0.

### Input

[`configs/example_boot.yaml`](../configs/example_boot.yaml) is a complete input
for the STM32F407. Keys the script reads:

| Key | Used for | Default when absent |
|---|---|---|
| `flash_base` | Base of every `_ADDR` and `ORIGIN`; an integer, or a string parsed as hex (so `"100"` means 0x100) | `"0x08000000"` |
| `flash_size` | `EBOOT_FLASH_SIZE` | `0` |
| `layout.<name>.offset` | Region offset; an integer, or a string parsed as hex | `"0x0"` |
| `layout.<name>.size` | Region size in bytes | `0` |
| `policy.max_boot_attempts` | `EBOOT_MAX_BOOT_ATTEMPTS` | `3` |
| `policy.watchdog_timeout_ms` | `EBOOT_WATCHDOG_MS` | `5000` |
| `policy.require_signature` | `EBOOT_REQUIRE_SIGNATURE` (1 if true) | `0` |
| `policy.anti_rollback` | `EBOOT_ANTI_ROLLBACK` (1 if true) | `0` |
| `image.hash_algo` | `EBOOT_HASH_ALGO` string | `"sha256"` |
| `image.sign_algo` | `EBOOT_SIGN_ALGO` string | `"ed25519"` |
| `rtos.type`, `rtos.mpu_mode`, `rtos.tick_rate_hz`, `rtos.num_priorities` | RTOS block, emitted only when `rtos` is present | `"baremetal"`, `"protected"`, `1000`, `8` |

`board`, `arch` and `image.header_version` are not read. Every `layout` entry is
emitted, in file order, whatever its name.

The script validates nothing. It does not load `configs/boot.schema.yaml`, so a
missing required key, an overlapping region, an out-of-range size or an `enum`
value outside the schema is rendered as given. Two defaults differ from the
schema: a missing `policy.require_signature` or `policy.anti_rollback` renders
as `0`, while the schema's default for both is `true`.

### Output

`<output_dir>/eboot_generated_layout.h`, guarded by `EBOOT_GENERATED_LAYOUT_H`:

```c
#define EBOOT_FLASH_BASE         0x8000000
#define EBOOT_FLASH_SIZE         1048576

#define EBOOT_STAGE0_OFFSET     0x0
#define EBOOT_STAGE0_ADDR       (0x8000000 + 0x0)
#define EBOOT_STAGE0_SIZE       16384
/* ... one OFFSET/ADDR/SIZE triple per layout entry, name upper-cased ... */

#define EBOOT_MAX_BOOT_ATTEMPTS  3
#define EBOOT_WATCHDOG_MS        5000
#define EBOOT_REQUIRE_SIGNATURE  1
#define EBOOT_ANTI_ROLLBACK      0
#define EBOOT_HASH_ALGO          "sha256"
#define EBOOT_SIGN_ALGO          "ed25519"
```

When `rtos` is present it adds `EBOOT_RTOS_TYPE`, `EBOOT_MPU_MODE`,
`EBOOT_RTOS_TICK_HZ` and `EBOOT_RTOS_PRIORITIES`.

`<output_dir>/eboot_generated_memory.ld`, a linker `MEMORY` block with one line
per layout entry. Regions whose name contains `stage` get `(rx)`, all others
`(rw)`:

```text
MEMORY
{
    stage0                   (rx) : ORIGIN = 0x8000000, LENGTH = 16384
    slot_a                   (rw) : ORIGIN = 0x8020000, LENGTH = 262144
}
```

The excerpts above are from `configs/example_boot.yaml`. The emitted values do
not change how eBoot builds or boots: board builds take their memory map from
`boards/<board>/` (the ops table and `<board>_stage0.ld` / `<board>_stage1.ld`),
and no source file includes `eboot_generated_layout.h`.

### Where it is checked

- `.github/workflows/nightly.yml` writes a small `boot.yaml`, runs the script
  and checks that both files exist.
- `tests/unit/test_example_boot_config.py` runs it on
  `configs/example_boot.yaml`, checks that each region's `EBOOT_<NAME>_ADDR`
  and `MEMORY` line is present, and checks that the example layout fits its
  flash and matches `boards/stm32f4/board_stm32f4.h`. It runs in CI through
  `python3 -m pytest tests/` in `.github/workflows/ci.yml`.

## check_board_config.sh

Configure-only regression check for the `EBLDR_BOARD` dispatch chain in
`CMakeLists.txt`. For each directory under `boards/` it runs

```bash
cmake -S <repo> -B <tmp>/<board> -DEBLDR_BOARD=<board>
```

and reports `OK` or `FAIL (configure rejected)` with the last five lines of the
CMake log. It then configures `-DEBLDR_BOARD=no_such_board` and expects that to
fail. It prints `RESULT: PASS` and exits 0 when every board configures and the
unknown board is rejected, otherwise `RESULT: FAIL` and exits 1. Build
directories go in a `mktemp -d` directory that is removed on exit.

### Usage

```bash
scripts/check_board_config.sh
```

No arguments or options. Needs `bash` and `cmake` with a working default
generator and host C compiler (`CMAKE_GENERATOR` and `CC` from the environment
apply). No cross toolchain is needed: only the configure step runs, which compiles nothing beyond CMake's own host compiler check.

### Current state

The script passes no `CMAKE_BUILD_TYPE` and no `EBLDR_PRODUCTION_KEY`. Since
the production-key gate in `CMakeLists.txt` treats every build type except
`Debug` (including an unset one) as release-shaped, each board configure stops
with "EBLDR_PRODUCTION_KEY is not set" and the script reports the board as
`FAIL`, so it ends with `RESULT: FAIL`. It does not test the dispatch chain
until it passes `-DCMAKE_BUILD_TYPE=Debug` or `-DEBLDR_ALLOW_DEV_KEY=ON`; with
`-DCMAKE_BUILD_TYPE=Debug` a board such as `avr` configures, and
`no_such_board` is still rejected with "Unknown board".
`tests/unit/test_cmake_board_dispatch.py` checks the same dispatch chain
statically and runs in CI.
