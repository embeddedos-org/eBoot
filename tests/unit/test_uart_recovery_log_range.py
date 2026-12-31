# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""`uart_recovery.py log` takes the whole ring and refuses numbers outside it.

--start and --count went straight into a uint16/uint32 struct.pack, so an
out-of-range number ended in a struct.error traceback. The device puts at most
RCVR_LOG_MAX_ENTRIES (8) entries in one reply, so --count 20 printed 8.
"""

import re
import struct
from pathlib import Path

import pytest

from tests.unit.test_uart_recovery import FakeSerial, load_uart_recovery_module

REPO = Path(__file__).resolve().parents[2]


class FakeDevice(FakeSerial):
    """Answers LOG packets the way core/recovery.c does."""

    def __init__(self, entries):
        super().__init__()
        self.entries = entries

    def write(self, data):
        _cmd, _slot, count, start = struct.unpack("<BBHI", data)
        page = self.entries[start:start + min(count or 8, 8)]
        self.incoming += b"\xAA" + struct.pack("<H", len(page))
        for timestamp in page:
            self.incoming += struct.pack("<IIII", timestamp, 0x01, 0, 0)
        return super().write(data)


def _requests(device):
    """(offset, count) of every LOG packet sent."""
    return [struct.unpack("<BBHI", w)[:1:-1] for w in device.writes]


def _read(monkeypatch, capsys, entries, start, count):
    device = FakeDevice(entries)
    module = load_uart_recovery_module(monkeypatch, device)
    assert module.RecoveryClient("dummy-port").read_boot_log(start, count) is True
    return device, capsys.readouterr().out


def test_a_count_above_one_reply_is_read_in_pages(monkeypatch, capsys):
    device, out = _read(monkeypatch, capsys, list(range(100, 132)), 0, 20)
    assert _requests(device) == [(0, 8), (8, 8), (16, 4)]
    assert re.findall(r"^\[(\d+)\] t= *(\d+)", out, re.M) == [
        (f"{i:02d}", str(100 + i)) for i in range(20)]


def test_reading_stops_at_the_last_entry(monkeypatch, capsys):
    device, out = _read(monkeypatch, capsys, list(range(10)), 0, 32)
    assert _requests(device) == [(0, 8), (8, 8)]
    assert out.count("BOOT_START") == 10
    assert "No log entries" not in out


def test_an_empty_log_is_reported(monkeypatch, capsys):
    device, out = _read(monkeypatch, capsys, [], 0, 32)
    assert _requests(device) == [(0, 8)]
    assert "No log entries returned" in out


@pytest.mark.parametrize("option,value", [
    ("--count", "70000"), ("--count", "33"), ("--count", "0"), ("--count", "-1"),
    ("--start", "-1"), ("--start", "32"),
])
def test_out_of_range_numbers_are_usage_errors(monkeypatch, capsys, option, value):
    device = FakeDevice([])
    module = load_uart_recovery_module(monkeypatch, device)
    monkeypatch.setattr("sys.argv", ["uart_recovery.py", "--port", "x",
                                     "--secret-hex", "00" * 32,
                                     "log", f"{option}={value}"])
    with pytest.raises(SystemExit) as exit_info:
        module.main()
    assert exit_info.value.code == 2
    assert f"argument {option}" in capsys.readouterr().err
    assert device.writes == []


def test_limits_match_the_firmware(monkeypatch):
    module = load_uart_recovery_module(monkeypatch, FakeSerial())
    types_h = (REPO / "include" / "eos_types.h").read_text(encoding="utf-8")
    recovery_c = (REPO / "core" / "recovery.c").read_text(encoding="utf-8")
    ring = re.search(r"#define EOS_BOOT_LOG_MAX\s+(\d+)", types_h)
    reply = re.search(r"#define RCVR_LOG_MAX_ENTRIES\s+(\d+)", recovery_c)
    assert module.BOOT_LOG_MAX == int(ring.group(1))
    assert module.BOOT_LOG_REPLY_MAX == int(reply.group(1))
