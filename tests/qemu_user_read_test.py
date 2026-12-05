#!/usr/bin/env python3
"""Inject one PS/2 key while a ring-3 task polls the non-blocking read syscall."""

import argparse
import json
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
        time.sleep(0.005)
    raise RuntimeError("Timed out waiting for serial marker: " + marker)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qmp", required=True)
    parser.add_argument("--log", required=True)
    parser.add_argument("--timeout", type=float, default=20.0)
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
            time.sleep(0.02)

    with connection:
        greeting = read_message(connection)
        if "QMP" not in greeting:
            raise RuntimeError("QMP greeting was not received")
        command(connection, "qmp_capabilities", sequence=1)

        # The guest prints this immediately before polling read(stdin, ...).
        wait_for_log(args.log, "NOVA USER READ BYTE: ", args.timeout)
        command(
            connection,
            "send-key",
            {
                "keys": [{"type": "qcode", "data": "x"}],
                "hold-time": 60,
            },
            sequence=2,
        )

    # A successful syscall copies the key into the user buffer and write(1,...)
    # echoes it back to the serial console after the prompt.
    contents = wait_for_log(args.log, "NOVA USER READ BYTE: x", args.timeout)
    if "Process manager: CPL3 exit/read/write" not in contents:
        # The process-manager boot message is later in the same serial stream;
        # give the guest a short opportunity to finish cleanup and print it.
        contents = wait_for_log(
            args.log,
            "Process manager: CPL3 exit/read/write",
            args.timeout,
        )
    print("QEMU ring-3 stdin read syscall passed: keyboard 'x' reached the managed user buffer and was echoed.")


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("QEMU user read syscall test failed: {}".format(error), file=sys.stderr)
        sys.exit(1)
