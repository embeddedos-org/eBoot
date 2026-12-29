# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The device ACKs ERASE and FACTORY only after the flash erase is finished.

uart_recovery.py waited the 5 s it waits for every command, so it reported a
failure while the device was still erasing.
"""

import pytest

from .test_uart_recovery import FakeSerial, load_uart_recovery_module


class SlowDevice(FakeSerial):
    """Answers `reply` after `delay` seconds, honouring the port timeout."""

    def __init__(self, reply, delay):
        super().__init__(reply)
        self.delay = delay

    def read(self, size):
        if self.timeout < self.delay:
            self.delay -= self.timeout
            return b""
        self.delay = 0
        return super().read(size)


COMMANDS = [("erase", (0,)), ("erase", (1,)), ("factory_reset", ())]


def _run(monkeypatch, device, command, args):
    module = load_uart_recovery_module(monkeypatch, device)
    return getattr(module.RecoveryClient("dummy-port"), command)(*args)


@pytest.mark.parametrize("command, args", COMMANDS)
def test_ack_after_a_slow_erase_is_success(monkeypatch, command, args):
    device = SlowDevice(b"\xAA", delay=24)
    assert _run(monkeypatch, device, command, args) is True
    assert device.timeout == 5.0


@pytest.mark.parametrize("command, args", COMMANDS)
def test_nack_is_still_a_failure(monkeypatch, command, args):
    device = SlowDevice(b"\x55", delay=0)
    assert _run(monkeypatch, device, command, args) is False
    assert device.timeout == 5.0


def test_other_commands_keep_the_short_timeout(monkeypatch):
    assert _run(monkeypatch, SlowDevice(b"\xAA", delay=24), "reset", ()) is False
