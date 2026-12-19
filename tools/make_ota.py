"""Tạo file firmware Node B để tải lên CoreIOT (REQ-B5, REQ-B6).

    python tools/make_ota.py            -> coreiot/ota/tank-bridge_<phiên bản>.bin (phiên bản: FW_VERSION trong platformio.ini)
    python tools/make_ota.py --crash    -> bản cố tình hỏng (1.0.3) để thử quay lui

Script build, quét file .bin tìm Wi-Fi/mật khẩu/token trong secrets.h; thấy thì dừng, không xuất file.
"""
import argparse
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NODE_B = ROOT / "firmware" / "node_b"
PIO = Path.home() / ".platformio" / "penv" / "Scripts" / "pio.exe"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--crash", action="store_true", help="build bản cố tình hỏng")
    env = "node_b_ota_crash" if ap.parse_args().crash else "node_b_ota"

    ini = (NODE_B / "platformio.ini").read_text(encoding="utf8")
    section = ini.split(f"[env:{env}]", 1)[1].split("[env:", 1)[0]
    version = re.search(r'FW_VERSION="([^"]+)"', section).group(1)

    subprocess.run([str(PIO), "run", "-s", "-e", env], cwd=NODE_B, check=True)
    binary = NODE_B / ".pio" / "build" / env / "firmware.bin"
    data = binary.read_bytes()

    secrets = re.findall(r'#define\s+(\w+)\s+"([^"]+)"', (NODE_B / "src" / "secrets.h").read_text(encoding="utf8"))
    leaked = [name for name, value in secrets if value.encode() in data]
    if leaked:
        print("DỪNG: file .bin chứa", ", ".join(leaked))
        return 1
    if version.encode() not in data:
        print("DỪNG: không thấy chuỗi phiên bản", version)
        return 1

    out = ROOT / "coreiot" / "ota" / f"tank-bridge_{version}.bin"
    out.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(binary, out)
    print(f"{out.relative_to(ROOT)}  {len(data)} byte  SHA256 {hashlib.sha256(data).hexdigest()}")
    print(f"Không chứa: {', '.join(name for name, _ in secrets)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
