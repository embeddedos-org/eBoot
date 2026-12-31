# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""uart_recovery.py main(): opening the serial port, and closing it again."""

import sys

import pytest

from .test_uart_recovery import FakeSerial, load_uart_recovery_module


def _main(monkeypatch, module, *args):
    monkeypatch.delenv("EBOOT_RECOVERY_SECRET_HEX", raising=False)
    monkeypatch.setattr(sys, "argv", ["uart_recovery.py", "--port", "dummy-port", *args])
    with pytest.raises(SystemExit) as stop:
        module.main()
    return stop.value.code


def test_port_that_cannot_be_opened_is_a_clean_error(monkeypatch, capsys):
    module = load_uart_recovery_module(monkeypatch, FakeSerial())

    class SerialException(IOError):     # as pyserial defines it
        pass

    def refuse(*args, **kwargs):
        raise SerialException("No such file or directory")

    monkeypatch.setattr(module.serial, "Serial", refuse)
    assert _main(monkeypatch, module, "ping") == 1
    assert "Error: cannot open dummy-port: No such file" in capsys.readouterr().err


def test_port_is_closed_when_authentication_fails(monkeypatch):
    device = FakeSerial()               # never answers the AUTH packet
    module = load_uart_recovery_module(monkeypatch, device)
    assert _main(monkeypatch, module, "--secret-hex", "00" * 32, "verify", "-s", "A") == 1
    assert device.closed


def test_port_is_closed_when_the_secret_is_missing(monkeypatch, capsys):
    device = FakeSerial()
    module = load_uart_recovery_module(monkeypatch, device)
    assert _main(monkeypatch, module, "verify", "-s", "A") == 1
    assert device.closed
    assert "requires --secret-hex" in capsys.readouterr().err
