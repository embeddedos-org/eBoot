# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The packets uart_recovery.py sends to erase, verify, boot and reset.

core/recovery.c reads an 8-byte little-endian packet: command, slot,
length (uint16), offset (uint32).
"""

import struct

import pytest

from tests.unit.test_uart_recovery import FakeSerial, load_uart_recovery_module

ACK = b"\xAA"
NACK = b"\x55"


def _client(monkeypatch, replies):
    serial = FakeSerial(replies)
    module = load_uart_recovery_module(monkeypatch, serial)
    return module.RecoveryClient("dummy-port"), serial


def _packet(command, slot=0):
    return struct.pack("<BBHI", command, slot, 0, 0)


@pytest.mark.parametrize("method,args,packet", [
    ("erase", (0,), _packet(0x03, slot=0)),
    ("erase", (1,), _packet(0x03, slot=1)),
    ("verify", (1,), _packet(0x05, slot=1)),
    ("boot", (1,), _packet(0x06, slot=1)),
    ("reset", (), _packet(0x08)),
    ("factory_reset", (), _packet(0x09)),
])
def test_command_packet_and_reply(monkeypatch, method, args, packet):
    for reply, expected in ((ACK, True), (NACK, False), (b"", False)):
        client, serial = _client(monkeypatch, reply)
        assert getattr(client, method)(*args) is expected
        assert serial.writes == [packet]
