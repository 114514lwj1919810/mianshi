"""Create a board-specific DEV factory card from an authenticated release."""
from __future__ import annotations

import argparse
import shutil
import struct
from pathlib import Path

from secure_common import APP_ADDRESSES, IDENTITY_ADDRESS, build_identity, find_device, intel_hex
from verify_universal_package import verify_package


def main() -> None:
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description="爆破玩家：生成新板 DEV 初始化卡与合并 HEX")
    parser.add_argument("--id", required=True)
    parser.add_argument("--variant", choices=("FUAH", "NO_FUAH"), default="NO_FUAH")
    parser.add_argument("--registry", type=Path, default=root / "产品表/devices.csv")
    parser.add_argument("--public-key", type=Path,
                        default=root / "产品表/签名密钥/manufacturer_ed25519_public.bin")
    parser.add_argument("--package", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    uid, key = find_device(args.registry, args.id)
    source = args.package or root / "Release/通用升级包" / args.variant / "IAP"
    # Use the actual decrypted release; a newly rebuilt local App might belong
    # to a different version than the already generated card.
    result = verify_package(source, args.registry, args.public_key)
    app_a = result["apps"][0]
    boot = (root / "bootloader/Output/BOOM_BOOT_DEV/BOOM_BOOT_DEV.bin").read_bytes()
    if not 8 <= len(boot) <= 0x20000:
        raise ValueError("DEV Bootloader 长度超出分区")
    sp, reset = struct.unpack_from("<II", boot)
    if not (0x20000000 <= sp <= 0x20020000 and reset & 1 and
            0x08000000 <= (reset & ~1) < 0x08000000 + len(boot)):
        raise ValueError("DEV Bootloader 向量表错误")
    if args.public_key.read_bytes() not in boot:
        raise ValueError("DEV Bootloader 与制包公钥不匹配，请重新编译 Bootloader")
    identity = build_identity(uid, args.id, key)
    out = args.output or root / "Release/新板初始化" / args.id / args.variant
    iap = out / "IAP"
    iap.mkdir(parents=True, exist_ok=True)
    for name in ("APP_A.ENC", "APP_B.ENC", "DEVICES.SEC", "UPDATE.SEC"):
        shutil.copy2(source / name, iap / name)
    (iap / "IDENTITY.SEC").write_bytes(identity)
    (out / "DEVICE_IDENTITY.bin").write_bytes(identity)
    (out / "DEVICE_IDENTITY.hex").write_text(intel_hex([(IDENTITY_ADDRESS, identity)]), encoding="ascii")
    (out / "首次烧录_DEV.hex").write_text(intel_hex([
        (0x08000000, boot), (APP_ADDRESSES[0], app_a), (IDENTITY_ADDRESS, identity)
    ]), encoding="ascii")
    (out / "首次烧录说明.txt").write_text(
        "爆破玩家：此目录只用于所登记 UID 的首次 DEV 初始化。\n"
        "推荐先烧 DEV，再插入本目录的 IAP 卡。合并 HEX 是空板的备用生产入口。\n"
        "PROD 必须在 DEV 完成初始化、自检和实板验收后，仅更新 Bootloader 扇区。\n"
        "不生成首次烧录_PROD.hex，因为空板尚无有效 BootRecord，PROD 会拒绝启动。\n",
        encoding="utf-8-sig")
    print(f"爆破玩家新板资料已生成：{out}")
    print("本目录含该机身份和密钥，仅供内部生产；初始化卡不能用于其他 UID。")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, FileNotFoundError, KeyError) as error:
        raise SystemExit(f"错误：{error}")
