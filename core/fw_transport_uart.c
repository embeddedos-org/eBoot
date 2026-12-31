// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file fw_transport_uart.c
 * @brief UART firmware transport — raw, XMODEM, and YMODEM protocols
 */

#include "eos_fw_transport.h"
#include "eos_hal.h"
#include <string.h>

/* ================================================================
 * Common transport wrapper
 * ================================================================ */

int eos_fw_transport_update(eos_fw_transport_t *tp, eos_slot_t slot,
                             eos_upgrade_mode_t mode)
{
    if (!tp || !tp->ops) return EOS_ERR_INVALID;

    eos_fw_update_ctx_t ctx;

    /* Initialize transport */
    if (tp->ops->init) {
        int rc = tp->ops->init(tp);
        if (rc != EOS_OK) return rc;
    }

    /* Begin update */
    int rc = eos_fw_update_begin(&ctx, slot);
    if (rc != EOS_OK) goto cleanup;

    /* Receive via transport */
    rc = tp->ops->receive(tp, &ctx);
    if (rc != EOS_OK) {
        eos_fw_update_abort(&ctx);
        goto cleanup;
    }

    /* Finalize */
    rc = eos_fw_update_finalize(&ctx, mode);

cleanup:
    if (tp->ops->deinit) tp->ops->deinit(tp);
    return rc;
}

/* ================================================================
 * UART Raw Transport — simple length-prefixed byte stream
 *
 * Protocol:
 *   Sender → [4 bytes: total_len LE] [total_len bytes: firmware data]
 *   Receiver → [1 byte: 0x06 ACK or 0x15 NAK]
 *
 * total_len must be non-zero and no larger than the destination slot;
 * anything else is NAK'd with EOS_ERR_FULL before any data is read.
 * ================================================================ */

#define UART_RAW_ACK  0x06
#define UART_RAW_NAK  0x15
#define UART_RAW_CHUNK 256

static int uart_raw_init(eos_fw_transport_t *tp)
{
    return eos_hal_uart_init(tp->baudrate ? tp->baudrate : 115200);
}

static void uart_raw_deinit(eos_fw_transport_t *tp)
{
    (void)tp;
}

static int uart_raw_receive(eos_fw_transport_t *tp, eos_fw_update_ctx_t *ctx)
{
    uint32_t timeout = tp->timeout_ms ? tp->timeout_ms : 30000;

    /* Read 4-byte length prefix */
    uint8_t len_buf[4];
    int rc = eos_hal_uart_recv(len_buf, 4, timeout);
    if (rc != EOS_OK) return rc;

    uint32_t total_len = (uint32_t)len_buf[0] |
                          ((uint32_t)len_buf[1] << 8) |
                          ((uint32_t)len_buf[2] << 16) |
                          ((uint32_t)len_buf[3] << 24);

    /* The length prefix comes from an untrusted peer. Anything larger than
     * the destination slot cannot produce a valid image, so reject it here
     * rather than spinning through millions of chunk reads first. */
    if (total_len == 0 || total_len > ctx->slot_size) {
        uint8_t nak = UART_RAW_NAK;
        eos_hal_uart_send(&nak, 1);
        return EOS_ERR_FULL;
    }

    /* Receive firmware in chunks */
    uint8_t chunk[UART_RAW_CHUNK];
    uint32_t remaining = total_len;

    while (remaining > 0) {
        size_t to_read = (remaining > UART_RAW_CHUNK) ? UART_RAW_CHUNK : remaining;

        rc = eos_hal_uart_recv(chunk, to_read, timeout);
        if (rc != EOS_OK) {
            uint8_t nak = UART_RAW_NAK;
            eos_hal_uart_send(&nak, 1);
            return rc;
        }

        rc = eos_fw_update_write(ctx, chunk, to_read);
        if (rc != EOS_OK) {
            uint8_t nak = UART_RAW_NAK;
            eos_hal_uart_send(&nak, 1);
            return rc;
        }

        remaining -= (uint32_t)to_read;
        eos_hal_watchdog_feed();
    }

    /* The length prefix is the sender's framing; the container decides
     * whether what arrived is a whole image. A transfer that ends inside
     * the container must not be acknowledged as one. */
    if (eos_fw_update_bytes_wanted(ctx) != 0) {
        uint8_t nak = UART_RAW_NAK;
        eos_hal_uart_send(&nak, 1);
        return EOS_ERR_INVALID;
    }

    uint8_t ack = UART_RAW_ACK;
    eos_hal_uart_send(&ack, 1);

    return EOS_OK;
}

static int uart_raw_send_status(eos_fw_transport_t *tp, uint8_t status)
{
    (void)tp;
    return eos_hal_uart_send(&status, 1);
}

static bool uart_raw_data_available(eos_fw_transport_t *tp)
{
    (void)tp;
    uint8_t probe;
    return (eos_hal_uart_recv(&probe, 0, 0) == EOS_OK);
}

static const eos_fw_transport_ops_t uart_raw_ops = {
    .name           = "uart-raw",
    .type           = EOS_TRANSPORT_UART_RAW,
    .init           = uart_raw_init,
    .deinit         = uart_raw_deinit,
    .receive        = uart_raw_receive,
    .send_status    = uart_raw_send_status,
    .data_available = uart_raw_data_available,
};

const eos_fw_transport_ops_t *eos_fw_transport_uart_raw(void)
{
    return &uart_raw_ops;
}

/* ================================================================
 * XMODEM Transport — 128-byte blocks with CRC-16
 *
 * Protocol:
 *   Receiver sends 'C' to request CRC mode
 *   Sender → [SOH][blk#][~blk#][128 bytes data][CRC-H][CRC-L]
 *   Receiver → ACK (0x06) or NAK (0x15)
 *   Sender → EOT (0x04) when done
 * ================================================================ */

#define XMODEM_SOH  0x01
#define XMODEM_EOT  0x04
#define XMODEM_ACK  0x06
#define XMODEM_NAK  0x15
#define XMODEM_CAN  0x18
#define XMODEM_CRC  'C'
#define XMODEM_BLOCK_SIZE 128

static uint16_t xmodem_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int bit = 0; bit < 8; bit++) {
            if (crc & 0x8000) crc = (crc << 1) ^ 0x1021;
            else              crc <<= 1;
        }
    }
    return crc;
}

/**
 * Forward up to @p len bytes of a received block to the update context,
 * stopping at the end of the update container.
 *
 * Both block-framed protocols pad their final block, and
 * eos_fw_update_write() rejects bytes past the container rather than
 * discarding them, so the padding has to be dropped here instead.
 * bytes_wanted() is re-read on every pass because the payload and TLV
 * lengths only become known once the header has been parsed.
 *
 * @param ctx   Update context.
 * @param data  Block data.
 * @param len   Bytes of @p data that belong to the transfer.
 * @return EOS_OK, or the eos_fw_update_write() error.
 */
static int write_container_bytes(eos_fw_update_ctx_t *ctx,
                                 const uint8_t *data, size_t len)
{
    size_t written = 0;

    while (written < len) {
        uint32_t wanted = eos_fw_update_bytes_wanted(ctx);
        if (wanted == 0) break;

        size_t chunk = len - written;
        if (chunk > wanted) chunk = (size_t)wanted;

        int rc = eos_fw_update_write(ctx, data + written, chunk);
        if (rc != EOS_OK) return rc;

        written += chunk;
    }

    return EOS_OK;
}

static int xmodem_receive(eos_fw_transport_t *tp, eos_fw_update_ctx_t *ctx)
{
    uint32_t timeout = tp->timeout_ms ? tp->timeout_ms : 60000;
    uint8_t expected_blk = 1;

    /* Request CRC mode */
    uint8_t c = XMODEM_CRC;
    eos_hal_uart_send(&c, 1);

    while (1) {
        uint8_t soh;
        int rc = eos_hal_uart_recv(&soh, 1, timeout);
        if (rc != EOS_OK) return rc;

        if (soh == XMODEM_EOT) {
            c = XMODEM_ACK;
            eos_hal_uart_send(&c, 1);

            /* The handshake is complete, but the container decides whether
             * what arrived is a whole image. A sender that stops early must
             * not have its truncated transfer reported as a success. */
            if (eos_fw_update_bytes_wanted(ctx) != 0) return EOS_ERR_INVALID;
            break;
        }

        if (soh == XMODEM_CAN) return EOS_ERR_GENERIC;
        if (soh != XMODEM_SOH) continue;

        /* Read block number + complement */
        uint8_t blk_hdr[2];
        rc = eos_hal_uart_recv(blk_hdr, 2, timeout);
        if (rc != EOS_OK) return rc;

        /* Read 128 data bytes + 2 CRC bytes */
        uint8_t block[XMODEM_BLOCK_SIZE + 2];
        rc = eos_hal_uart_recv(block, XMODEM_BLOCK_SIZE + 2, timeout);
        if (rc != EOS_OK) return rc;

        /* Verify block number */
        if (blk_hdr[0] != expected_blk || blk_hdr[1] != (uint8_t)(~expected_blk)) {
            c = XMODEM_NAK;
            eos_hal_uart_send(&c, 1);
            continue;
        }

        /* Verify CRC */
        uint16_t received_crc = ((uint16_t)block[XMODEM_BLOCK_SIZE] << 8) |
                                 block[XMODEM_BLOCK_SIZE + 1];
        uint16_t computed_crc = xmodem_crc16(block, XMODEM_BLOCK_SIZE);

        if (received_crc != computed_crc) {
            c = XMODEM_NAK;
            eos_hal_uart_send(&c, 1);
            continue;
        }

        /* The container was already complete before this block arrived, so
         * these bytes are not padding on the final block -- they are an
         * entire extra block. XMODEM has no length field, so accepting them
         * would accept an unbounded amount of unaccounted data. Padding
         * inside the final block is still consumed, just below. */
        if (eos_fw_update_bytes_wanted(ctx) == 0) {
            c = XMODEM_CAN;
            eos_hal_uart_send(&c, 1);
            return EOS_ERR_INVALID;
        }

        /* XMODEM always sends whole 128-byte blocks, so the tail of the
         * final block is padding the sender invented. */
        rc = write_container_bytes(ctx, block, XMODEM_BLOCK_SIZE);
        if (rc != EOS_OK) {
            c = XMODEM_CAN;
            eos_hal_uart_send(&c, 1);
            return rc;
        }

        c = XMODEM_ACK;
        eos_hal_uart_send(&c, 1);
        expected_blk++;
        eos_hal_watchdog_feed();
    }

    return EOS_OK;
}

static const eos_fw_transport_ops_t uart_xmodem_ops = {
    .name           = "uart-xmodem",
    .type           = EOS_TRANSPORT_UART_XMODEM,
    .init           = uart_raw_init,
    .deinit         = uart_raw_deinit,
    .receive        = xmodem_receive,
    .send_status    = uart_raw_send_status,
    .data_available = uart_raw_data_available,
};

const eos_fw_transport_ops_t *eos_fw_transport_uart_xmodem(void)
{
    return &uart_xmodem_ops;
}

/* ================================================================
 * YMODEM Transport — 1024-byte blocks, filename/size header
 *
 * Protocol:
 *   Receiver sends 'C' to request CRC mode
 *   Sender → block 0: [SOH][0][~0]["name\0<decimal size>" …][CRC-H][CRC-L]
 *   Sender → data:    [SOH|STX][blk#][~blk#][128|1024 bytes][CRC-H][CRC-L]
 *   Sender → EOT when done; receiver → ACK 'C'
 *   Sender → empty block 0 (no filename): end of batch; receiver → ACK
 *
 * Block numbers are validated against their complement and against the
 * expected sequence. An exact retransmission of the previous block is
 * acknowledged but not written again; any other mismatch is NAK'd. The
 * block-0 filename and size fields are parsed with explicit bounds, as
 * the block is attacker-supplied and need not contain a NUL.
 * ================================================================ */

#define YMODEM_STX  0x02
#define YMODEM_BLOCK_SIZE 1024

/*
 * The file size declared in YMODEM block 0: a NUL-terminated filename
 * followed by a decimal size. The block holds untrusted bytes and is not
 * guaranteed to contain a NUL, so both scans are explicitly bounded; the
 * previous strlen() ran off the end of the buffer.
 *
 * Returns the size, or 0 when there is no filename, no room for a size, no
 * leading digit, or a digit run that would overflow uint32_t.
 */
static uint32_t ymodem_block0_file_size(const uint8_t *block, size_t block_size)
{
    uint32_t file_size = 0;
    size_t name_len = 0;
    while (name_len < block_size && block[name_len] != '\0') {
        name_len++;
    }

    if (name_len > 0 && name_len + 1 < block_size) {
        for (size_t i = name_len + 1; i < block_size; i++) {
            uint8_t digit = block[i];
            if (digit < '0' || digit > '9') break;
            /* Guard the accumulation: a long digit run would
             * otherwise wrap and yield a nonsense size. */
            if (file_size > (UINT32_MAX - (uint32_t)(digit - '0')) / 10u) {
                file_size = 0;
                break;
            }
            file_size = file_size * 10u + (uint32_t)(digit - '0');
        }
    }
    return file_size;
}

/* How long to wait for the rest of the end-of-batch exchange, and how many
 * times to answer something other than the empty block 0 before giving up. */
#define YMODEM_END_TIMEOUT_MS 1000
#define YMODEM_END_TRIES      4

/*
 * After the ACK and 'C' that answer EOT, a batch sender sends an empty
 * block 0 and waits for its ACK; without it the sender reports a failed
 * transfer. The image is already complete here, so nothing in this exchange
 * can fail the update: a sender that just stops ends it by timeout.
 *
 * A repeated EOT means the first answer was lost, so it is answered again.
 * A block 0 that names another file is cancelled: one update is one file.
 */
static void ymodem_end_of_batch(uint32_t timeout)
{
    uint8_t reply;

    if (timeout > YMODEM_END_TIMEOUT_MS) timeout = YMODEM_END_TIMEOUT_MS;

    for (int tries = 0; tries < YMODEM_END_TRIES; tries++) {
        uint8_t marker;
        if (eos_hal_uart_recv(&marker, 1, timeout) != EOS_OK) return;

        if (marker == XMODEM_EOT) {
            reply = XMODEM_ACK;
            eos_hal_uart_send(&reply, 1);
            reply = XMODEM_CRC;
            eos_hal_uart_send(&reply, 1);
            continue;
        }
        if (marker == XMODEM_CAN) return;
        if (marker != XMODEM_SOH) continue;

        /* blk#, ~blk#, data, CRC-16 */
        uint8_t block[2 + XMODEM_BLOCK_SIZE + 2];
        if (eos_hal_uart_recv(block, sizeof(block), timeout) != EOS_OK) return;

        const uint8_t *data = &block[2];
        uint16_t received_crc = (uint16_t)(((uint16_t)data[XMODEM_BLOCK_SIZE] << 8) |
                                           data[XMODEM_BLOCK_SIZE + 1]);
        if (block[0] != 0 || block[1] != 0xFF ||
            received_crc != xmodem_crc16(data, XMODEM_BLOCK_SIZE)) {
            reply = XMODEM_NAK;
            eos_hal_uart_send(&reply, 1);
            continue;
        }

        reply = (data[0] == '\0') ? XMODEM_ACK : XMODEM_CAN;
        eos_hal_uart_send(&reply, 1);
        return;
    }
}

static int ymodem_receive(eos_fw_transport_t *tp, eos_fw_update_ctx_t *ctx)
{
    uint32_t timeout = tp->timeout_ms ? tp->timeout_ms : 60000;
    uint8_t expected_blk = 0;

    /* Request CRC mode */
    uint8_t c = XMODEM_CRC;
    eos_hal_uart_send(&c, 1);

    bool first_block = true;
    uint32_t file_size = 0;
    uint32_t total_received = 0;

    while (1) {
        uint8_t soh;
        int rc = eos_hal_uart_recv(&soh, 1, timeout);
        if (rc != EOS_OK) return rc;

        if (soh == XMODEM_EOT) {
            c = XMODEM_ACK;
            eos_hal_uart_send(&c, 1);

            if (!first_block) {
                /* Ask for the next block 0 of the batch */
                c = XMODEM_CRC;
                eos_hal_uart_send(&c, 1);
            }

            /* The handshake is complete, but the container decides whether
             * what arrived is a whole image. A sender that stops early must
             * not have its truncated transfer reported as a success, and an
             * EOT before block 0 has delivered no image at all. */
            if (eos_fw_update_bytes_wanted(ctx) != 0) return EOS_ERR_INVALID;
            ymodem_end_of_batch(timeout);
            break;
        }

        if (soh == XMODEM_CAN) return EOS_ERR_GENERIC;

        size_t block_size;
        if (soh == XMODEM_SOH) block_size = XMODEM_BLOCK_SIZE;
        else if (soh == YMODEM_STX) block_size = YMODEM_BLOCK_SIZE;
        else continue;

        /* Read block header */
        uint8_t blk_hdr[2];
        rc = eos_hal_uart_recv(blk_hdr, 2, timeout);
        if (rc != EOS_OK) return rc;

        /* Read data + CRC */
        uint8_t block[YMODEM_BLOCK_SIZE + 2];
        rc = eos_hal_uart_recv(block, block_size + 2, timeout);
        if (rc != EOS_OK) return rc;

        /* Verify CRC */
        uint16_t received_crc = ((uint16_t)block[block_size] << 8) | block[block_size + 1];
        uint16_t computed_crc = xmodem_crc16(block, block_size);
        if (received_crc != computed_crc) {
            c = XMODEM_NAK;
            eos_hal_uart_send(&c, 1);
            continue;
        }

        /* Validate the block number against its complement, as the XMODEM
         * path does. Without this the sequence number is never checked at
         * all, so a retransmitted block is written to flash twice. */
        uint8_t blk_num = blk_hdr[0];
        if (blk_hdr[1] != (uint8_t)~blk_num) {
            c = XMODEM_NAK;
            eos_hal_uart_send(&c, 1);
            continue;
        }

        if (first_block) {
            /* Block 0 = NUL-terminated filename followed by a decimal size. */
            if (blk_num != 0) {
                c = XMODEM_NAK;
                eos_hal_uart_send(&c, 1);
                continue;
            }

            file_size = ymodem_block0_file_size(block, block_size);

            /* Without a usable size the receiver cannot tell image bytes
             * from block padding, and the padding would reach
             * eos_fw_update_write() as trailing garbage. A missing or
             * unparseable size is a protocol error, not an invitation to
             * treat the transfer as unbounded. */
            if (file_size == 0) {
                c = XMODEM_CAN;
                eos_hal_uart_send(&c, 1);
                return EOS_ERR_INVALID;
            }

            first_block = false;
            expected_blk = 1;
            c = XMODEM_ACK;
            eos_hal_uart_send(&c, 1);
            c = XMODEM_CRC;
            eos_hal_uart_send(&c, 1);
            continue;
        }

        /* A sender that missed our ACK retransmits the previous block.
         * Acknowledge it again, but do not write it a second time. */
        if (blk_num == (uint8_t)(expected_blk - 1u)) {
            c = XMODEM_ACK;
            eos_hal_uart_send(&c, 1);
            eos_hal_watchdog_feed();
            continue;
        }

        if (blk_num != expected_blk) {
            c = XMODEM_NAK;
            eos_hal_uart_send(&c, 1);
            continue;
        }

        /* The container was already complete before this block arrived, so
         * these bytes are not padding on the final block -- they are an
         * entire extra block, and ACKing them would accept an unbounded
         * amount of data no length field accounts for. Padding inside the
         * final block is still consumed, just below. */
        if (eos_fw_update_bytes_wanted(ctx) == 0) {
            c = XMODEM_CAN;
            eos_hal_uart_send(&c, 1);
            return EOS_ERR_INVALID;
        }

        /* Bytes of the declared file carried by this block. file_size stays
         * the YMODEM framing bound and still marks end of file. */
        size_t file_len = block_size;
        if (file_size > 0 && total_received + file_len > file_size) {
            file_len = file_size - total_received;
        }

        /* The declared file has already been received in full, so this block
         * falls outside the transfer entirely. eos_fw_update_write() reported
         * that as an error when it was handed the resulting empty chunk; it
         * stays an error now that the chunk is not handed over at all. */
        if (file_len == 0) {
            c = XMODEM_CAN;
            eos_hal_uart_send(&c, 1);
            return EOS_ERR_INVALID;
        }

        /* file_size is what the sender claims. The container is what the
         * image itself declares, and that is the authority on how many of
         * these bytes are image: a declared size rounded up to cover file or
         * block padding must not push the padding into
         * eos_fw_update_write(), which rejects bytes past the container. */
        rc = write_container_bytes(ctx, block, file_len);
        if (rc != EOS_OK) {
            c = XMODEM_CAN;
            eos_hal_uart_send(&c, 1);
            return rc;
        }

        total_received += (uint32_t)file_len;
        c = XMODEM_ACK;
        eos_hal_uart_send(&c, 1);
        expected_blk++;
        eos_hal_watchdog_feed();
    }

    return EOS_OK;
}

static const eos_fw_transport_ops_t uart_ymodem_ops = {
    .name           = "uart-ymodem",
    .type           = EOS_TRANSPORT_UART_YMODEM,
    .init           = uart_raw_init,
    .deinit         = uart_raw_deinit,
    .receive        = ymodem_receive,
    .send_status    = uart_raw_send_status,
    .data_available = uart_raw_data_available,
};

const eos_fw_transport_ops_t *eos_fw_transport_uart_ymodem(void)
{
    return &uart_ymodem_ops;
}
