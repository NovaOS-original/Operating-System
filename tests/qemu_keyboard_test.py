#!/usr/bin/env python3
"""Type the 'keyboard' shell command through QEMU QMP and verify PS/2 IRQs."""

import argparse
import json
import os
import re
import socket
import sys
import time


def read_message(sock):
    data = bytearray()
    while not data.endswith(b"\n"):
        chunk = sock.recv(1)
        if not chunk:
            raise RuntimeError("QMP closed the connection")
        data.extend(chunk)
    return json.loads(data.decode("utf-8"))


def command(sock, name, arguments=None, sequence=1):
    payload = {"execute": name, "id": sequence}
    if arguments is not None:
        payload["arguments"] = arguments
    sock.sendall((json.dumps(payload) + "\r\n").encode("utf-8"))
    while True:
        message = read_message(sock)
        if message.get("id") == sequence:
            if "error" in message:
                raise RuntimeError("QMP command failed: " + str(message["error"]))
            return message.get("return")


def wait_for_log(path, marker, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as handle:
                contents = handle.read()
        except FileNotFoundError:
            contents = ""
        if marker in contents:
            return contents
        time.sleep(0.1)
    raise RuntimeError("Timed out waiting for serial marker: " + marker)


def send_key(sock, qcode, sequence):
    command(
        sock,
        "send-key",
        {
            "keys": [{"type": "qcode", "data": qcode}],
            "hold-time": 60,
        },
        sequence,
    )
    time.sleep(0.07)


def wait_for_keyboard_stats(path, timeout):
    """Wait until the entire multi-field serial status line has arrived.

    The serial log may be read between successive console_write calls. Waiting
    only for the prefix can observe a truncated line and make the regex fail
    even though the shell command is still printing its response.
    """
    pattern = re.compile(
        r"PS/2 keyboard: controller ready; IRQ1 enabled; IRQs received "
        r"([0-9]+); queue overflows ([0-9]+); spurious IRQs ([0-9]+);"
    )
    deadline = time.monotonic() + timeout
    contents = ""
    while time.monotonic() < deadline:
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as handle:
                contents = handle.read()
        except FileNotFoundError:
            contents = ""
        matches = pattern.findall(contents)
        if matches:
            return contents, matches[-1]
        time.sleep(0.05)
    tail = contents[-400:].replace("\\r", "\\\\r").replace("\\n", "\\\\n")
    raise RuntimeError(
        "Complete keyboard status line did not arrive; serial log tail: " + tail
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qmp", required=True)
    parser.add_argument("--log", required=True)
    parser.add_argument("--timeout", type=float, default=18.0)
    args = parser.parse_args()

    deadline = time.monotonic() + args.timeout
    connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    connection.settimeout(3.0)

    while True:
        try:
            connection.connect(args.qmp)
            break
        except (FileNotFoundError, ConnectionRefusedError):
            if time.monotonic() >= deadline:
                raise RuntimeError("QMP socket did not become ready")
            time.sleep(0.1)

    with connection:
        greeting = read_message(connection)
        if "QMP" not in greeting:
            raise RuntimeError("QMP greeting was not received")
        command(connection, "qmp_capabilities", sequence=1)

        wait_for_log(
            args.log,
            "PS/2 keyboard: IRQ1 routed through IOAPIC GSI",
            args.timeout,
        )
        # The kernel runs a bounded ring-3 stdin poll before starting the
        # interactive shell. Wait for the prompt so this shell test does not
        # accidentally feed its first character to that earlier user task.
        wait_for_log(args.log, "NOVA> ", args.timeout)

        sequence = 2
        for character in "keyboard":
            send_key(connection, character, sequence)
            sequence += 1
        send_key(connection, "ret", sequence)

    _contents, stats = wait_for_keyboard_stats(args.log, args.timeout)
    irq_count, overflow_count, _spurious_count = map(int, stats)
    if irq_count < 8:
        raise RuntimeError("Too few keyboard IRQs reached the guest: " + str(irq_count))
    if overflow_count != 0:
        raise RuntimeError("Keyboard scancode ring buffer overflowed: " + str(overflow_count))

    print("QEMU PS/2 keyboard IRQ test passed: {} IRQs, no queue overflows.".format(irq_count))


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("QEMU keyboard test failed: {}".format(error), file=sys.stderr)
        sys.exit(1)
