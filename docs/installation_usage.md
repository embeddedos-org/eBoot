# eboot Installation & Usage Guide

## Installation

eboot is a C project built with CMake. No package manager needed — just clone, configure, and build.

### Prerequisites

| Tool | Required? | Purpose |
|---|---|---|
| CMake 3.15+ | Required | Build system generator |
| GCC / Clang / MSVC | Required | C compiler (any) |
| ARM GCC | For ARM boards | `arm-none-eabi-gcc` |
| RISC-V GCC | For RISC-V boards | `riscv64-unknown-elf-gcc` |
| Python 3 | For host tools and board builds | image packing and signing (`requirements.txt`); a board build runs `tools/embed_stage1_hash.py` and checks `EBLDR_PRODUCTION_KEY` with `tools/check_production_key.py` |

### Linux

```bash
# Install build tools
sudo apt install cmake gcc g++ make python3

# Clone and build
git clone https://github.com/embeddedos-org/eBoot.git
cd eBoot
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build

# Run tests (48 C unit tests)
ctest --test-dir build --output-on-failure

# Install cross-compilers for target boards
sudo apt install gcc-arm-none-eabi   # ARM Cortex-M/R
sudo apt install gcc-aarch64-linux-gnu  # ARM64 Linux
```

### Windows

```powershell
# Option A: Visual Studio
# Install "Desktop development with C++" workload from Visual Studio Installer
# Install CMake from https://cmake.org/download/

git clone https://github.com/embeddedos-org/eBoot.git
cd eBoot
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build --config Release

# Option B: MinGW / MSYS2
pacman -S cmake gcc make
cmake -B build -G "MinGW Makefiles" -DEBLDR_BUILD_TESTS=ON
cmake --build build
```

### macOS

```bash
brew install cmake
xcode-select --install  # Clang compiler

git clone https://github.com/embeddedos-org/eBoot.git
cd eBoot
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build
```

CI builds and runs the tests on Linux only (`.github/workflows/ci.yml`).
Windows and macOS hosts are not tested there.

### Via ebuild

```bash
# If you have ebuild (a separate EmbeddedOS tool) installed, it reads
# build.yaml: a Release CMake build with EBLDR_BUILD_TESTS=ON
cd eBoot
ebuild build
```

---

## Usage — How to Use eboot in Your Project

### Step 1: Choose your board

```bash
# See available boards (83 ports, one directory each)
ls boards/

# Build for STM32F4 (requires arm-none-eabi-gcc and Python 3).
# Debug compiles in the RFC 8032 test key: bring-up only. Any other build
# type needs -DEBLDR_PRODUCTION_KEY=<64 hex characters>.
cmake -B build -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build
```

A port in `boards/` is not necessarily a working board: see
[board-ops-status.md](board-ops-status.md). Only `stm32f4` and `cortex_r5`
ship linker scripts, so only they link `ebldr_stage0.elf` / `.bin` (Stage-0)
and `eboot_firmware.elf` / `.bin` (Stage-1). Any other port builds static
libraries only, and when cross compiled needs `-DEBLDR_VERIFY_STAGE1=OFF`.
The [quickstart](quickstart.md) covers flashing.

### Step 2: Configure boot policy

Create a `boot.yaml` in the format of `configs/boot.schema.yaml`.
`configs/example_boot.yaml` is a complete example for STM32F4; its regions
are the ones in `boards/stm32f4/board_stm32f4.h`:

```yaml
boot:
  board: stm32f4
  arch: arm
  flash_base: "0x08000000"
  flash_size: 1048576
  layout:
    stage0: { offset: "0x0", size: 16384 }
    stage1: { offset: "0x4000", size: 49152 }
    slot_a: { offset: "0x20000", size: 262144 }
    slot_b: { offset: "0x60000", size: 262144 }
    bootctl_primary: { offset: "0xC0000", size: 131072 }
    bootctl_backup: { offset: "0xE0000", size: 131072 }
  policy:
    max_boot_attempts: 3
    watchdog_timeout_ms: 5000
    require_signature: true
```

(Excerpt; see the file for the rest.)

### Step 3: Generate C headers from config

```bash
# Generate flash layout header + linker script
python scripts/generate_config.py boot.yaml generated/

# Output:
#   generated/eboot_generated_layout.h   — #define constants
#   generated/eboot_generated_memory.ld  — MEMORY regions
```

The eBoot CMake build does not include these files; it uses the board
header. They are for your application's build.

### Step 4: Build your firmware application

```c
// Your app (runs after eboot hands off)
#include <stdint.h>

void main(void) {
    // eboot already initialized hardware, verified image, jumped here
    // Your application starts running
    while (1) {
        // application logic
    }
}
```

### Step 5: Pack and sign firmware image

```bash
# Install Python tool dependencies
python3 -m pip install -r requirements.txt

# Pack firmware with eboot image header. The input limits (size, load and
# entry addresses) are listed in quickstart.md and in tools/imgpack.py.
python tools/imgpack.py --input firmware.bin --output firmware.eimg \
    --version 1.0.0 --load-addr 0x08020000 --entry-addr 0x08020100

# Sign the image with the Ed25519 private key whose public half the
# bootloader was built with (sign_image.py --genkey --output keys/ makes one)
python tools/sign_image.py --image firmware.eimg --method ed25519 \
    --key keys/private.pem

# Set the recovery shared secret used by the UART tool
export EBOOT_RECOVERY_SECRET_HEX=<64-hex-char-secret>

# Upload the image to slot B over UART recovery
python tools/uart_recovery.py --port /dev/ttyUSB0 upload --slot B --image firmware.eimg
```

`upload` (like `erase`, `verify`, `boot`, `factory-reset` and `log`) needs
the device to accept a challenge-response computed with that secret. The
device takes the challenge from the board's `rng_get` operation and reads the
secret from OTP offset `0x180` (`core/recovery.c`); it refuses
authentication when the board has no `rng_get`, when it cannot read the
secret, or when the secret reads as all zeros or all ones. A board needs an
entropy source and provisioned OTP for these commands, and no port under
`boards/` implements `rng_get` today (see
[board-ops-status.md](board-ops-status.md)), so on every in-tree board they
are refused. The secret can also be passed as `--secret-hex`.

### Step 6: Confirm boot (in your app)

```c
#include "eos_bootctl.h"

void app_init(void) {
    eos_bootctl_t bctl;
    eos_bootctl_load(&bctl);

    // Tell eboot this boot succeeded — don't rollback.
    // eos_bootctl_confirm() writes the block back with eos_bootctl_save().
    eos_bootctl_confirm(&bctl);
}
```

`eos_fw_confirm_running_image()` in `eos_fwsvc.h` does the same load and
confirm in one call.

---

## Boot Flow

```
Power On
  │
  ▼
Stage-0 (16 KB on stm32f4)
  ├── Board HAL and early init (clocks, flash latency)
  ├── Debug lock, bootloader write protection (where the board has them)
  ├── Watchdog, load boot control block, open boot log
  ├── Check recovery triggers
  ├── Run a pending Stage-1 replacement, if any
  ├── Verify Stage-1 SHA-256 (EBLDR_VERIFY_STAGE1)
  └── Jump to Stage-1
        │
        ▼
Stage-1 (48 KB on stm32f4)
  ├── Load boot control block, open boot log
  ├── Check recovery triggers
  ├── Scan slots A and B
  ├── Select boot slot; fail over to the other slot
  │   when the boot attempt limit is reached
  ├── Verify image (SHA-256 + Ed25519 signature) and anti-rollback counter
  ├── Jump to application
  └── Enter recovery if nothing boots
        │
        ▼
Application (your firmware / RTOS / Linux)
  └── Call eos_bootctl_confirm() to mark boot successful
```

---

## API Quick Reference

| Header | Purpose | Key Functions |
|---|---|---|
| `eos_bootctl.h` | Boot control block | `eos_bootctl_load`, `_save`, `_confirm`, `_set_pending`, `_request_recovery` |
| `eos_image.h` | Image verification | `eos_image_parse_header`, `eos_image_verify_integrity`, `eos_image_verify_signature`, `eos_image_check_version` |
| `eos_fwsvc.h` | Firmware services | `eos_fw_get_status`, `eos_fw_get_slot_version`, `eos_fw_confirm_running_image`, `eos_fw_request_upgrade` |
| `eos_fw_update.h` | OTA update | `eos_fw_update_begin`, `_write`, `_finalize`, `_abort`, `_get_state` |
| `eos_rtos_boot.h` | RTOS boot | `eos_rtos_detect`, `eos_rtos_boot`, `eos_rtos_configure_mpu` |
| `eos_multicore.h` | Multicore | `eos_multicore_start_smp`, `_start_amp`, `_boot_all` |
| `eos_board_config.h` | HW config | Pin/memory/clock/IRQ macros |
| `eos_boot_menu.h` | Boot menu | UART-based interactive menu |
| `eos_device_table.h` | Device table | UEFI-style resource table |
| `eos_runtime_svc.h` | Runtime services | `eos_rtsvc_get_variable`, `_set_variable`, `_reset_system`, `_get_next_boot` |
