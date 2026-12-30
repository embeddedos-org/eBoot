# Proof of concept — unauthenticated anti-rollback counter

`tlv_downgrade_poc.c` demonstrates, against **unmodified** eBoot at `13a7a02`,
that the security counter gating `eos_rollback_verify()` can be raised by
rewriting four bytes that neither the image signature nor the payload hash
covers.

It is a host program, not a test: it links `libeboot_core` and a simulated
flash, lays down a well-formed image declaring counter 3, sets the device
anti-rollback floor to 9, and then rewrites the `EOS_TLV_MIN_SEC_VER` value in
the TLV area that sits after the payload. It calls
`eos_rollback_read_image_counter()`, `eos_rollback_verify()`,
`eos_image_parse_header()` and `eos_image_verify_integrity()` directly; it
does not verify a signature (the header's signature field is left zeroed).

The finding was fixed by #93 (`abd4dab`), which binds the TLV area to the
signed header through `tlv_len` and `tlv_hash` (see `include/eos_image.h`).

## Run it against upstream

`poc/` was added by the fix, so it does not exist at `13a7a02`. Copy the
source out before checking out the old commit:

```bash
cp poc/tlv_downgrade_poc.c /tmp/tlv_downgrade_poc.c
git checkout 13a7a02
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --parallel
gcc -I include /tmp/tlv_downgrade_poc.c -o /tmp/poc \
    build/libeboot_core.a build/libeboot_hal.a -lm
/tmp/poc
```

Expected output at `13a7a02`:

```text
device anti-rollback floor      : 9
read_image_counter (untampered) : rc=0 counter=3
rollback_verify(3)              : -14  (rejected, as it should be)

after rewriting 4 TLV bytes:
  signed header prefix changed? : NO
  parse_header                  : 0
  verify_integrity (SHA-256)    : 0  (still PASSES)
  read_image_counter            : rc=0 counter=9
  rollback_verify(9)            : 0  (ACCEPTED -- downgrade succeeded)
```

## Run it against current master

The same source builds unchanged against `master`:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --parallel
gcc -I include poc/tlv_downgrade_poc.c -o /tmp/poc \
    build/libeboot_core.a build/libeboot_hal.a -lm
/tmp/poc
```

It now reports `counter=0` in both cases, and `rollback_verify` returns `-14`
(`EOS_ERR_ANTI_ROLLBACK`) both times:

```text
device anti-rollback floor      : 9
read_image_counter (untampered) : rc=0 counter=0
rollback_verify(0)              : -14  (rejected, as it should be)

after rewriting 4 TLV bytes:
  signed header prefix changed? : NO
  parse_header                  : 0
  verify_integrity (SHA-256)    : 0  (still PASSES)
  read_image_counter            : rc=0 counter=0
  rollback_verify(0)            : -14  (rejected)
```

The PoC's header leaves `tlv_len` at 0, so the image declares no
authenticated TLV area and `eos_rollback_read_image_counter()` does not read
the bytes after the payload at all: nothing in them can raise the counter. An
image that does declare one (`tlv_len` and `tlv_hash` set, as
`tools/eos_sign.py` writes them) and is then tampered with fails with
`EOS_ERR_INVALID` instead of reporting a forged counter. The PoC does not
exercise that case.

## Regression test

The behaviour is pinned as a real regression test in
`tests/unit/test_tlv_auth.c` (CTest name `test_tlv_auth`). Among its cases:
a tampered authenticated TLV area is rejected with `EOS_ERR_INVALID`, and an
image without one reports counter 0. This directory exists so the original finding can be
reproduced against `13a7a02` without applying the patch.
