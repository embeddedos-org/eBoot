// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file fuzz_image_tlv.c
 * @brief libFuzzer harness for the image TLV area parser.
 *
 * eos_tlv_parse() is called directly. On the boot path
 * eos_rollback_read_image_counter() first checks the area against the
 * header's tlv_hash, which random input does not pass, so a harness that
 * starts there never reaches the parser.
 */

#include "eos_image_tlv.h"
#include "fuzz_sim_flash.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define REQUIRE(cond) do { if (!(cond)) abort(); } while (0)

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const uint32_t addr = 0x4000;   /* slot A */
    eos_tlv_ctx_t ctx;

    if (size < sizeof(eos_tlv_info_t)) return 0;

    fuzz_flash_load(addr, data, size);

    if (eos_tlv_parse(&ctx, addr) != EOS_OK) return 0;

    REQUIRE(ctx.count <= EOS_TLV_MAX_ENTRIES);
    REQUIRE(ctx.total_len <= EOS_TLV_MAX_SIZE);

    for (uint32_t i = 0; i < ctx.count; i++) {
        const eos_tlv_parsed_entry_t *entry = &ctx.entries[i];
        eos_tlv_parsed_entry_t found;
        uint8_t buf[EOS_TLV_MAX_SIZE];

        /* Every entry the parser reports lies inside the area. */
        REQUIRE(entry->offset >= addr + sizeof(eos_tlv_info_t)
                                 + sizeof(eos_tlv_entry_hdr_t));
        REQUIRE(entry->offset - addr + entry->len <= ctx.total_len);

        REQUIRE(eos_tlv_find(&ctx, entry->type, &found) == EOS_OK);
        REQUIRE(found.type == entry->type);
        REQUIRE(eos_tlv_read_data(&ctx, entry, buf, sizeof(buf)) == EOS_OK);
    }
    return 0;
}
