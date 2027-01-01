# eBootloader Memory Map

## Default Layout (STM32F407, 1MB Flash)

```
┌──────────────────────────────────────────────────────────┐
│ 0x08000000  Stage-0 (eBootloader)              16 KB   │
├──────────────────────────────────────────────────────────┤
│ 0x08004000  Stage-1 (E-Boot)                    48 KB   │
├──────────────────────────────────────────────────────────┤
│ 0x08010000  Boot Log                             64 KB   │
├──────────────────────────────────────────────────────────┤
│ 0x08020000  Slot A (Active Firmware)            256 KB   │
├──────────────────────────────────────────────────────────┤
│ 0x08060000  Slot B (Candidate Firmware)         256 KB   │
├──────────────────────────────────────────────────────────┤
│ 0x080A0000  Recovery Image (Golden)             128 KB   │
├──────────────────────────────────────────────────────────┤
│ 0x080C0000  Boot Control (Primary)              128 KB   │
├──────────────────────────────────────────────────────────┤
│ 0x080E0000  Boot Control (Backup)               128 KB   │
└──────────────────────────────────────────────────────────┘
```

## Design Rules

1. **Stage-0 is never updated in the field** — it must remain immutable
   after manufacturing to guarantee recovery is always possible.

2. **Boot control is dual-copied** — primary at 0x080C0000, backup at
   0x080E0000. Both carry CRC32 protection. On load, if primary is
   corrupt the backup is used.

3. **Slot A and Slot B are identical in size** — this simplifies the
   swap/upgrade logic and allows either slot to be active.

4. **Recovery image is optional but recommended** — on flash-constrained
   devices, Slot B can double as recovery storage.

5. **Boot log fills from the start of its sector** — `eos_boot_log_init()`
   opens it at the first erased slot. When all 32 slots are written, the
   next append keeps the newest 16 entries, erases the sector and writes
   them back, so that append takes as long as a sector erase. The
   `log_head` field in the boot control block records the position at the
   last save; the log does not depend on it.

6. **Every region owns whole erase sectors** — flash is erased a sector at
   a time, so a region that shares a sector is wiped whenever its neighbour
   is erased. On the F407 (4 x 16K, 1 x 64K, 7 x 128K sectors) that is why
   the small regions take a full sector each.

## Stage-0 size budget

Stage-0 is 16 KiB and almost full: 12 bytes free on master at #207
filing (CI toolchain), so any security fix that adds an instruction to
code stage-0 links can fail to link, and the pressure is to drop the
check rather than find the room. The budget is therefore gated, not
just documented: `tools/check_stage0_size.py` prints the figure and
the Cross-compile STM32F4 job fails with a clear message when the free
space drops under the 16-byte minimum. Do not lower the minimum to
make a change fit; a change that does not fit needs a slimmer verify
path or a larger stage-0 (moving the stage-0/stage-1 boundary, which
needs its own decision). What is measured: the stage-0 link emits
`ebldr_stage0.map`; LTO was tried and breaks the firmware link; and
linking newlib-nano (`-specs=nano.specs`) changes nothing, because its
`memcpy`/`memset` are the same code. `core/` calls those two from ~17
sites, and newlib's versions took 470 bytes of the region. Stage-0 now
links its own byte-loop versions, `stage0/libc_min.c` (44 bytes), which
freed 424 bytes with arm-none-eabi-gcc 13.2.1 (#219); CI's toolchain
printed 436 bytes free on that change. That room is for
checks stage-0 still lacks; the gate and its minimum are unchanged.

## Adapting to Other MCUs

To port to a different MCU, create a new `boards/<mcu>/` directory and:

1. Define the memory map addresses in a board header
2. Implement `eos_board_ops_t` with appropriate flash/watchdog/UART drivers
3. Create linker scripts for stage-0 and stage-1
4. Provide `board_early_init()` and `board_get_ops()`

Example for nRF52840 (1MB Flash, 256KB RAM):

```
Stage-0:     0x00000000 - 0x00003FFF  (16K)
Stage-1:     0x00004000 - 0x0000FFFF  (48K)
Slot A:      0x00010000 - 0x0007FFFF  (448K)
Slot B:      0x00080000 - 0x000EFFFF  (448K)
Boot Ctrl:   0x000F0000 - 0x000F1FFF  (8K)
Boot Backup: 0x000F2000 - 0x000F3FFF  (8K)
Boot Log:    0x000F4000 - 0x000F5FFF  (8K)
Reserved:    0x000F6000 - 0x000FFFFF  (40K)
```
