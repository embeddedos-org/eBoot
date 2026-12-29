# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The packets uart_recovery.py sends to erase, write, verify, boot and reset.

core/recovery.c reads an 8-byte little-endian packet: command, slot,
length (uint16), offset (uint32). A WRITE is answered twice, once when the
device is ready for the data and once when the data is in flash.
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


def _packet(command, slot=0, length=0, offset=0):
    return struct.pack("<BBHI", command, slot, length, offset)


@pytest.fixture
def image(tmp_path):
    path = tmp_path / "fw.eimg"
    path.write_bytes(bytes(i % 251 for i in range(600)))
    return path


def test_upload_sends_the_image_in_256_byte_chunks(monkeypatch, image):
    client, serial = _client(monkeypatch, ACK * 6)
    data = image.read_bytes()
    assert client.upload(1, str(image)) is True
    assert serial.writes == [
        _packet(0x04, slot=1, length=256, offset=0), data[:256],
        _packet(0x04, slot=1, length=256, offset=256), data[256:512],
        _packet(0x04, slot=1, length=88, offset=512), data[512:],
    ]


@pytest.mark.parametrize("not_ready", [NACK, b""])
def test_upload_sends_no_data_to_a_device_that_is_not_ready(
        monkeypatch, capsys, image, not_ready):
    client, serial = _client(monkeypatch, ACK + ACK + not_ready)
    assert client.upload(0, str(image)) is False
    # The first chunk went through; the second stops at its packet.
    assert serial.writes[2:] == [_packet(0x04, length=256, offset=256)]
    assert "not ready at offset 256" in capsys.readouterr().out


def test_upload_stops_when_the_device_refuses_the_write(monkeypatch, capsys, image):
    client, serial = _client(monkeypatch, ACK + NACK)
    assert client.upload(0, str(image)) is False
    assert len(serial.writes) == 2
    assert "Write failed at offset 0" in capsys.readouterr().out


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


def test_upload_command_erases_writes_then_verifies(monkeypatch, image):
    # AUTH and its replies are covered by test_uart_recovery.py.
    serial = FakeSerial(ACK * 8)
    module = load_uart_recovery_module(monkeypatch, serial)
    monkeypatch.setattr(module.RecoveryClient, "authenticate", lambda *_: True)
    monkeypatch.setattr("sys.argv", ["uart_recovery.py", "--port", "x",
                                     "--secret-hex", "00" * 32, "upload",
                                     "--slot", "B", "--image", str(image)])
    with pytest.raises(SystemExit) as exit_info:
        module.main()
    assert exit_info.value.code == 0
    commands = [w[0] for w in serial.writes if len(w) == 8]
    assert commands == [0x03, 0x04, 0x04, 0x04, 0x05]
