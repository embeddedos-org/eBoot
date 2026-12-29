# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""`uart_recovery.py upload` must look at the image before it erases the slot.

The slot was erased first and the file read afterwards, so a mistyped path, an
empty file or an image larger than the slot cost the device its old firmware.
"""

import struct
import sys

import pytest

from .test_uart_recovery import FakeSerial, load_uart_recovery_module

ACK, NACK = b"\xAA", b"\x55"
CMD_INFO, CMD_ERASE, CMD_WRITE, CMD_VERIFY = 0x02, 0x03, 0x04, 0x05


class Device(FakeSerial):
    """Answers command packets; every command is accepted."""

    def __init__(self, slot_a_size=1024, slot_b_size=1024, info=True):
        super().__init__()
        self.sizes, self.info = (slot_a_size, slot_b_size), info
        self.commands = []
        self.expect_data = False

    def write(self, data):
        super().write(data)
        if self.expect_data:
            self.expect_data = False
        else:
            self.commands.append(data[0])
            self.expect_data = data[0] == CMD_WRITE
            if data[0] == CMD_INFO:
                if self.info:
                    a, b = self.sizes
                    self.incoming += ACK + struct.pack("<IIIIIB", 1 << 20, 0, a, a, b, 3)
                return len(data)
        self.incoming += ACK
        return len(data)


def _upload(monkeypatch, device, image, slot="A"):
    module = load_uart_recovery_module(monkeypatch, device)
    monkeypatch.setattr(module.RecoveryClient, "authenticate", lambda self, secret: True)
    monkeypatch.setattr(sys, "argv", ["uart_recovery.py", "--port", "p", "--secret-hex",
                                      "00" * 32, "upload", "-s", slot, "-i", str(image)])
    with pytest.raises(SystemExit) as stop:
        module.main()
    return stop.value.code


def test_missing_image_is_refused_before_the_device_is_contacted(
        monkeypatch, tmp_path, capsys):
    device = Device()
    assert _upload(monkeypatch, device, tmp_path / "nofile.eimg") == 1
    assert device.writes == []
    assert "cannot read image" in capsys.readouterr().err


def test_empty_image_is_refused_before_the_device_is_contacted(
        monkeypatch, tmp_path, capsys):
    image = tmp_path / "empty.eimg"
    image.write_bytes(b"")
    device = Device()
    assert _upload(monkeypatch, device, image) == 1
    assert device.writes == []
    assert "image is empty" in capsys.readouterr().err


@pytest.mark.parametrize("slot, sizes", [("A", (1024, 4096)), ("B", (4096, 1024))])
def test_image_larger_than_the_slot_is_refused_before_the_erase(
        monkeypatch, tmp_path, capsys, slot, sizes):
    image = tmp_path / "big.eimg"
    image.write_bytes(b"\xA5" * 1025)
    device = Device(*sizes)
    assert _upload(monkeypatch, device, image, slot) == 1
    assert device.commands == [CMD_INFO]
    assert f"slot {slot} holds 1024" in capsys.readouterr().out


@pytest.mark.parametrize("info", [True, False])
def test_image_that_fits_is_uploaded(monkeypatch, tmp_path, info):
    # info=False: a device that does not answer INFO can still be updated.
    image = tmp_path / "fw.eimg"
    image.write_bytes(b"\xA5" * 1024)
    device = Device(info=info)
    assert _upload(monkeypatch, device, image) == 0
    assert device.commands == [CMD_INFO, CMD_ERASE] + [CMD_WRITE] * 4 + [CMD_VERIFY]


# The packets of the upload itself. A WRITE is answered twice: once when the
# device is ready for the data, and once when the data is in flash.
IMAGE = bytes(i % 251 for i in range(600))


def _write_packet(slot, length, offset):
    return struct.pack("<BBHI", CMD_WRITE, slot, length, offset)


def _upload_with_replies(monkeypatch, replies, slot=0):
    serial = FakeSerial(replies)
    module = load_uart_recovery_module(monkeypatch, serial)
    return module.RecoveryClient("p").upload(slot, IMAGE), serial.writes


def test_upload_sends_the_image_in_256_byte_chunks(monkeypatch):
    uploaded, writes = _upload_with_replies(monkeypatch, ACK * 6, slot=1)
    assert uploaded is True
    assert writes == [
        _write_packet(1, 256, 0), IMAGE[:256],
        _write_packet(1, 256, 256), IMAGE[256:512],
        _write_packet(1, 88, 512), IMAGE[512:],
    ]


@pytest.mark.parametrize("not_ready", [NACK, b""], ids=["nack", "timeout"])
def test_upload_sends_no_data_to_a_device_that_is_not_ready(
        monkeypatch, capsys, not_ready):
    uploaded, writes = _upload_with_replies(monkeypatch, ACK * 2 + not_ready)
    assert uploaded is False
    # The first chunk went through; the second stops at its packet.
    assert writes[2:] == [_write_packet(0, 256, 256)]
    assert "not ready at offset 256" in capsys.readouterr().out


def test_upload_stops_when_the_device_refuses_the_write(monkeypatch, capsys):
    uploaded, writes = _upload_with_replies(monkeypatch, ACK + NACK)
    assert uploaded is False
    assert len(writes) == 2
    assert "Write failed at offset 0" in capsys.readouterr().out
