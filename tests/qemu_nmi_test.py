#!/usr/bin/env python3
"""Inject a QEMU NMI after runtime TSS handoff and verify the IST2 handler."""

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


def command(sock, name, sequence=1):
    payload = {"execute": name, "id": sequence}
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
            time.sleep(0.1)

    with connection:
        greeting = read_message(connection)
        if "QMP" not in greeting:
            raise RuntimeError("QMP greeting was not received")
        command(connection, "qmp_capabilities", sequence=1)

        wait_for_log(
            args.log,
            "Exception stacks: dynamic guarded IST1/IST2/IST3 installed and read-back verified.",
            args.timeout,
        )
        command(connection, "inject-nmi", sequence=2)

    contents = wait_for_log(
        args.log,
        "Non-maskable interrupt: dedicated IST2 stack was selected.",
        args.timeout,
    )
    if "NOVA FATAL: CPU exception vector=0x0000000000000002" not in contents:
        raise RuntimeError("NMI diagnostic did not include exception vector 2")

    print("QEMU NMI injection test passed: active TSS IST2 stack handled the NMI.")
    

if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("QEMU NMI test failed: {}".format(error), file=sys.stderr)
        sys.exit(1)
