#!/usr/bin/env python3
"""Open FIZR's file transfer page over a connected Android USB device."""

import argparse
import shutil
import subprocess
import webbrowser

DEVICE_PORT = 37355


def command(*args):
    result = subprocess.run(args, text=True, capture_output=True, check=False)
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or result.stdout.strip() or "ADB command failed")
    return result.stdout.strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8767, help="computer loopback port (default 8767)")
    parser.add_argument("--serial", help="ADB serial when more than one USB device is attached")
    parser.add_argument("--no-open", action="store_true", help="print the browser address")
    parser.add_argument("--close", action="store_true", help="remove this computer's forwarding rule")
    args = parser.parse_args()
    if not 1024 <= args.port <= 65535:
        parser.error("--port must be between 1024 and 65535")
    try:
        adb = shutil.which("adb")
        if adb is None:
            raise RuntimeError("Install Android SDK Platform Tools and put adb on PATH.")
        select = [adb, "-s", args.serial] if args.serial else [adb, "-d"]
        serial = command(*select, "get-serialno")
        device = [adb, "-s", serial]
        local = f"tcp:{args.port}"
        remote = f"tcp:{DEVICE_PORT}"
        existing = [line.split() for line in command(adb, "forward", "--list").splitlines()]
        correct = [serial, local, remote]
        if args.close:
            if correct in existing:
                command(*device, "forward", "--remove", local)
            return
        if correct not in existing:
            command(*device, "forward", "--no-rebind", local, remote)
        address = f"http://127.0.0.1:{args.port}/"
        print(address)
        if not args.no_open:
            webbrowser.open(address)
    except (OSError, RuntimeError) as error:
        parser.exit(1, str(error) + "\n")


if __name__ == "__main__":
    main()
