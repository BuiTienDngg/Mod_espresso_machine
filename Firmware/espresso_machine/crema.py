"""Configure the ESP32 over serial once, then upload over a trusted LAN."""
import argparse
import getpass
import importlib.util
import ipaddress
import os
import re
import secrets
import socket
from pathlib import Path
import subprocess
import time
import zlib

ROOT = Path(__file__).resolve().parent
IMAGE = ROOT / ".pio/build/esp32_wroom/firmware.bin"
KEY_FILE = ROOT / "include/ota_local.h"
HOME_IP = "192.168.55.109"


def local_key():
    if not KEY_FILE.exists():
        raise SystemExit("Missing include/ota_local.h. Restore it or run python crema.py pair before first pairing.")
    match = re.fullmatch(r'#define CREMA_OTA_KEY "([0-9a-f]{32})"', KEY_FILE.read_text().strip())
    if not match:
        raise SystemExit("Invalid include/ota_local.h")
    return match[1]


def pair():
    if KEY_FILE.exists():
        local_key()
        print("Keeping existing local key.")
        return
    with KEY_FILE.open("x", encoding="ascii") as f:
        f.write(f'#define CREMA_OTA_KEY "{secrets.token_hex(16)}"\n')
    print("Local key created. Use ota --legacy once to update an unpaired board.")


def wifi_packet(ssid, password):
    name, key = ssid.encode(), password.encode()
    if not (1 <= len(name) <= 32 and 8 <= len(key) <= 63):
        raise ValueError("Expected 1-32 SSID bytes and 8-63 password bytes")
    body = name + b"\t" + key
    if b"\t" in name or b"\n" in body or b"\0" in body:
        raise ValueError("Unsupported characters")
    return b"\nW%08X:" % zlib.crc32(body) + body + b"\n"


def configure(port):
    import serial
    print("Open OTA on the TFT. Close Serial Monitor.")
    packet = wifi_packet(input("2.4 GHz Wi-Fi SSID: "), getpass.getpass("Wi-Fi password: "))
    with serial.Serial(port, 115200, timeout=0.25, write_timeout=2) as dev:
        dev.reset_input_buffer()
        for _ in range(3):
            dev.write(packet)
            until = time.monotonic() + 3
            while time.monotonic() < until:
                if b"CREMA WIFI SAVED" in dev.readline():
                    print("Settings saved. Check the TFT for an IP address.")
                    return
    raise SystemExit("No confirmation. Check the OTA page, COM port and USB connection.")


def upload(host, legacy, build_only=False):
    password = local_key()
    print("[1/2] Build ESP32-WROOM...", flush=True)
    try:
        subprocess.run(["pio", "run", "-e", "esp32_wroom"], cwd=ROOT, check=True)
    except FileNotFoundError:
        raise SystemExit("Khong tim thay pio. Kiem tra PlatformIO va PATH.")
    except subprocess.CalledProcessError as exc:
        raise SystemExit(f"Build loi ({exc.returncode}). Da dung, chua nap OTA.")
    if not IMAGE.is_file():
        raise SystemExit(f"Khong tim thay firmware: {IMAGE}")
    if password.encode() not in IMAGE.read_bytes():
        raise SystemExit("Image is not paired with this PC. Clean and rebuild.")
    print(f"Firmware: {IMAGE} ({IMAGE.stat().st_size:,} bytes)", flush=True)
    if build_only:
        print("Build OK. Chua nap OTA.")
        return
    packages = Path(os.environ.get("PLATFORMIO_PACKAGES_DIR",
                    Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home()/".platformio"))/"packages"))
    path = packages / "framework-arduinoespressif32/tools/espota.py"
    spec = importlib.util.spec_from_file_location("espota", path)
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    if legacy:
        password = getpass.getpass("Current OTA password on TFT: ").strip().upper()
        if len(password) != 12 or any(c not in "0123456789ABCDEF" for c in password):
            raise SystemExit("Expected 12 hexadecimal characters")
    print(f"[2/2] Bam OTA tren TFT. Dang cho {host}...", flush=True)
    # Keep the TCP connection local to this upload and avoid delayed small writes.
    class UploadSocket(socket.socket):
        def accept(self):
            conn, addr = super().accept()
            if addr[0] != str(host):
                conn.close()
                raise ConnectionError("Unexpected OTA peer")
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            return conn, addr

    class Transport:
        socket = UploadSocket

        def __getattr__(self, name):
            return getattr(socket, name)

    tool.socket = Transport()
    # Call the bundled uploader in-process so the password stays out of argv.
    result = tool.main(["-i", str(host), "-p", "3232", "-P", "3233",
                        "-a", password, "-t", "3", "-r", "-f", str(IMAGE)])
    if result != 0:
        raise SystemExit("OTA failed. Check IP, password and TCP 3233 on the PC.")
    print("OTA complete. Check the TFT after restart.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("wifi").add_argument("port", nargs="?", default="COM11")
    commands.add_parser("pair")
    ota = commands.add_parser("ota")
    ota.add_argument("--build-only", action="store_true", help="Build and check firmware without uploading")
    ota.add_argument("--ip", type=ipaddress.IPv4Address, default=HOME_IP)
    ota.add_argument("--legacy", action="store_true", help="Use the old 12-character TFT password once")
    args = parser.parse_args()
    if args.action == "wifi":
        configure(args.port)
    elif args.action == "pair":
        pair()
    else:
        upload(args.ip, args.legacy, args.build_only)
