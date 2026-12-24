"""Operator workflow for the existing AnimalRace secure-IAP tools."""
from __future__ import annotations

import argparse
import contextlib
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from datetime import datetime


def stamp() -> str:
    return datetime.now().strftime("%Y%m%d_%H%M%S_%f")


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def write_json(path: Path, value: dict) -> None:
    temporary = path.with_suffix(".tmp")
    temporary.write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding="utf-8")
    temporary.replace(path)


class Production:
    def __init__(self, project: Path, security: Path, output: Path | None = None):
        self.project = project.resolve()
        self.security = security.resolve()
        self.tools = self.security / "tools"
        self.products = self.security / "产品表"
        self.registry = self.products / "devices.csv"
        self.output = (output or self.project / "生产输出").resolve()
        self.key_dir = self.products / "签名密钥"
        self.private = self.key_dir / "manufacturer_ed25519_private.pem"
        self.public = self.key_dir / "manufacturer_ed25519_public.bin"
        self.header = self.project / "Bootloader/Boot/Inc/boot_signing_public_key.h"
        self.app_a = self.project / "Application/MDK-ARM/output/ANIMAL_IAP_A/ANIMAL_IAP_A.bin"
        self.app_b = self.project / "Application/MDK-ARM/output/ANIMAL_IAP_B/ANIMAL_IAP_B.bin"
        self.boot = self.project / "Bootloader/Output/GD_BOOT_DEV/GD_BOOT_DEV.bin"
        sys.path.insert(0, str(self.tools))
        import secure_common
        self.common = secure_common

    @contextlib.contextmanager
    def lock(self):
        # Keep all menu/CLI registry changes and packaging mutually exclusive.
        import msvcrt
        self.products.mkdir(parents=True, exist_ok=True)
        with (self.products / ".production.lock").open("a+b") as handle:
            if handle.tell() == 0:
                handle.write(b" ")
                handle.flush()
            handle.seek(0)
            try:
                msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError as error:
                raise ValueError("另一个生产工具正在操作，请稍后重试。") from error
            try:
                yield
            finally:
                handle.seek(0)
                msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)

    def run(self, name: str, *arguments: str, quiet: bool = False) -> None:
        subprocess.run([sys.executable, str(self.tools / name), *map(str, arguments)], check=True,
                       stdout=subprocess.DEVNULL if quiet else None)

    def build(self, kind: str) -> None:
        script = Path(__file__).with_name("build.ps1")
        subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                        "-File", str(script), "-Kind", kind,
                        "-ProjectRoot", str(self.project)], check=True)

    def rows(self) -> list[dict]:
        return self.common.read_registry(self.registry) if self.registry.exists() else []

    def backup_registry(self) -> None:
        if self.registry.exists():
            folder = self.products / "生产备份"
            folder.mkdir(exist_ok=True)
            (folder / f"devices_{stamp()}.csv").write_bytes(self.registry.read_bytes())

    def keys_valid(self) -> None:
        from cryptography.hazmat.primitives import serialization
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
        key = serialization.load_pem_private_key(self.private.read_bytes(), password=None)
        if not isinstance(key, Ed25519PrivateKey):
            raise ValueError("厂家签名密钥不是 Ed25519。")
        public = key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
        header = self.header.read_text(encoding="ascii")
        match = re.search(r"g_boot_signing_public_key\s*\[32\]\s*=\s*\{([^}]+)\}", header)
        embedded = bytes(int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})\b", match[1].replace("U", ""))) if match else b""
        if public != self.public.read_bytes() or public != embedded:
            raise ValueError("私钥、公钥与当前跑马 Bootloader 公钥不一致；禁止制包，不会自动换密钥。")

    def register_many(self, incoming: list[dict]) -> None:
        with self.lock():
            identities = self.products / "身份文件"
            if not self.registry.exists() and identities.exists() and any(identities.iterdir()):
                raise ValueError("产品表丢失但已有身份文件；请恢复备份，禁止当作新厂重新登记。")
            known = self.rows()
            by_id = {r["device_id"]: r for r in known}
            by_uid = {self.common.parse_uid(r["uid_hex"]): r["device_id"] for r in known}
            pending = []
            for row in incoming:
                device_id = (row.get("device_id") or "").strip()
                self.common.label_bytes(device_id)
                uid = self.common.parse_uid((row.get("uid_hex") or "").strip())
                if device_id in by_id:
                    if self.common.parse_uid(by_id[device_id]["uid_hex"]) != uid:
                        raise ValueError(f"设备号 {device_id} 已绑定另一 UID，拒绝覆盖。")
                    print(f"{device_id} 已登记，保留原密钥及启用/停用状态。")
                    continue
                if uid in by_uid:
                    raise ValueError(f"该 UID 已绑定 {by_uid[uid]}，拒绝重复登记。")
                record = {"device_id": device_id, "uid_hex": uid.hex().upper(), "notes": row.get("notes") or ""}
                pending.append(record)
                by_id[device_id] = record
                by_uid[uid] = device_id
            if not pending:
                return
            self.backup_registry()
            # Register against a private staging table; publish only after the whole batch succeeds.
            with tempfile.TemporaryDirectory(prefix="register_", dir=self.products) as work:
                work = Path(work)
                registry = work / "devices.csv"
                if self.registry.exists():
                    registry.write_bytes(self.registry.read_bytes())
                else:
                    registry.write_text("device_id,uid_hex,device_key_hex,status,notes,created_at\n", encoding="utf-8-sig")
                for row in pending:
                    self.run("register_device.py", "--registry", registry, "--id", row["device_id"],
                             "--uid", row["uid_hex"], "--notes", row["notes"], quiet=True)
                identities = self.products / "身份文件"
                identities.mkdir(exist_ok=True)
                for row in pending:
                    destination = identities / row["device_id"]
                    if destination.exists():
                        raise ValueError(f"身份目录已存在但产品表未登记：{destination}；请先人工核对。")
                for row in pending:
                    (work / "身份文件" / row["device_id"]).replace(identities / row["device_id"])
                registry.replace(self.registry)
            print(f"登记完成：新增 {len(pending)} 台。请重新生成通用包，并离线备份产品表。")
            print(f"产品表：{self.registry}\n身份资料：{self.products / '身份文件'}")

    def manage(self, ids: str | None = None, status: str | None = None) -> None:
        with self.lock():
            if status:
                self.backup_registry()
                self.run("manage_devices.py", "--registry", self.registry, "--set", status, "--ids", ids or "")
                print("启停状态只影响重新生成的升级包，不会撤销已经发出的旧包。")
            else:
                self.run("manage_devices.py", "--registry", self.registry, "--list")

    def latest(self) -> Path:
        return Path(json.loads((self.output / "LATEST.json").read_text(encoding="utf-8"))["package"])

    def verify(self, package: Path | None = None) -> Path:
        package = (package or self.latest()).resolve()
        self.keys_valid()
        if (package / "IAP/IDENTITY.SEC").exists():
            raise ValueError("这不是普通通用升级包：里面有单板首次初始化身份文件。")
        self.run("verify_universal_package.py", "--package", package / "IAP",
                 "--registry", self.registry, "--public-key", self.public)
        hashes = json.loads((package / "SHA256.json").read_text(encoding="utf-8"))
        for relative, expected in hashes.items():
            path = (package / relative).resolve()
            if not path.is_relative_to(package) or sha(path) != expected:
                raise ValueError(f"发布文件校验失败：{relative}")
        return package

    def package(self, existing: bool = False, apk: Path | None = None) -> Path:
        with self.lock():
            self.keys_valid()
            if not existing:
                self.build("apps")
            else:
                print("注意：显式使用现有 BIN，不执行编译；请自行确认它们是本次所需版本。")
            for slot, path in enumerate((self.app_a, self.app_b)):
                self.common.validate_image(path.read_bytes(), slot)
            if apk and (not apk.is_file() or apk.suffix.lower() != ".apk"):
                raise ValueError("指定 APK 文件不存在或扩展名错误。")
            rows = self.common.active_devices(self.registry)
            self.output.mkdir(parents=True, exist_ok=True)
            destination = self.output / ("通用升级包_" + stamp())
            # The same locked registry is used for generation and verification.
            self.run("universal_iap_packager.py", "--app-a", self.app_a, "--app-b", self.app_b,
                     "--registry", self.registry, "--private-key", self.private, "--output", destination)
            self.run("verify_universal_package.py", "--package", destination / "IAP",
                     "--registry", self.registry, "--public-key", self.public)
            if apk:
                (destination / "AnimalRace_GD32_V32.apk").write_bytes(apk.read_bytes())
            info = {"authorized_count": len(rows), "app_a_sha256": sha(self.app_a),
                    "app_b_sha256": sha(self.app_b), "created_at": datetime.now().isoformat(timespec="seconds"),
                    "apk_included": apk is not None, "factory_identity_included": False}
            write_json(destination / "PRODUCTION_INFO.json", info)
            (destination / "README.txt").write_text(
                "AnimalRace universal TF update. Copy IAP to the root of a FAT32 card.\n"
                "For all active devices registered when this package was generated.\n"
                "New devices require their own identity to be programmed first.\n"
                "Never copy devices.csv, private keys or factory identity HEX to the update card.\n"
                "An APK is included only when explicitly supplied; it must match the firmware.\n",
                encoding="ascii")
            write_json(destination / "SHA256.json", {str(p.relative_to(destination)).replace("\\", "/"): sha(p)
                        for p in destination.rglob("*") if p.is_file()})
            write_json(self.output / "LATEST.json", {"package": str(destination)})
            print(f"通用包完成：{destination}\n授权 {len(rows)} 台。一个 IAP 目录供这些已登记且启用的板子共用。")
            return destination

    def factory(self, ids: list[str], existing: bool = False) -> Path:
        if not existing:
            self.keys_valid()
            self.build("boot")
        with self.lock():
            package = self.verify()
            info = json.loads((package / "PRODUCTION_INFO.json").read_text(encoding="utf-8"))
            app = self.app_a.read_bytes()
            if sha(self.app_a) != info["app_a_sha256"]:
                raise ValueError("当前 App-A 与通用包不同，请先重新制包。")
            boot = self.boot.read_bytes()
            if not 8 <= len(boot) <= self.common.IDENTITY_ADDRESS - 0x08000000:
                raise ValueError("Bootloader 长度越过身份区，拒绝合并。")
            import struct
            sp, reset = struct.unpack_from("<II", boot)
            if not 0x20000000 <= sp < 0x20020000 or not (reset & 1) or not 0x08000000 <= (reset & ~1) < 0x08000000 + len(boot):
                raise ValueError("Bootloader 向量无效。")
            if self.public.read_bytes() not in boot or b"FACTORY_ADOPT_A" not in boot:
                raise ValueError("Bootloader 未包含本厂公钥或不支持空板 App-A 接管，请重新编译当前板 Bootloader。")
            rows = self.common.active_devices(self.registry)
            selected = [r["device_id"] for r in rows] if ids == ["ALL"] else ids
            if not selected:
                raise ValueError("请选择设备号或 ALL。")
            materials = [(device_id, self.common.find_device(self.registry, device_id)) for device_id in selected]
            destination = self.output / "首次烧录" / package.name
            for device_id, (uid, key) in materials:
                identity = self.common.build_identity(uid, device_id, key)
                folder = destination / device_id
                folder.mkdir(parents=True, exist_ok=True)
                (folder / "DEVICE_IDENTITY.hex").write_text(self.common.intel_hex([
                    (self.common.IDENTITY_ADDRESS, identity)]), encoding="ascii")
                (folder / "FACTORY_DEV.hex").write_text(self.common.intel_hex([
                    (0x08000000, boot), (self.common.IDENTITY_ADDRESS, identity),
                    (self.common.APP_ADDRESSES[0], app)]), encoding="ascii")
                write_json(folder / "BOARD_INFO.json", {"device_id": device_id, "uid": uid.hex().upper(),
                           "app_a_sha256": sha(self.app_a), "boot_sha256": sha(self.boot),
                           "blank_board_only": True, "metadata_sectors_must_be_erased": True})
            print(f"首次烧录资料：{destination}\n每块板使用自己的 FACTORY_DEV.hex，不可互换。")
            print("合并 HEX 含 Bootloader、单板身份和 App-A；仅供空板首次烧录。两份启动记录区必须为空，启动后由 Bootloader 接管。")
            return destination


def menu(p: Production) -> None:
    while True:
        print("\n动物竞技生产升级工具\n1 编译当前板 Bootloader\n2 登记新板\n3 编译 A/B 并生成全登记设备通用包"
              "\n4 验证最新通用包\n5 批量生成空板首次烧录 HEX\n6 查看/启用/停用设备\n7 CSV 批量登记\n0 退出")
        choice = input("请选择：").strip()
        try:
            if choice == "0":
                return
            if choice == "1":
                p.keys_valid(); p.build("boot")
            elif choice == "2":
                p.register_many([{"device_id": input("产品编号（如143-003）：").strip(),
                                  "uid_hex": input("串口 CHIP_UID（24位十六进制）：").strip()}])
            elif choice == "3":
                apk = input("附带配套 APK 路径（可选，回车不附带）：").strip().strip('"')
                p.package(apk=Path(apk) if apk else None)
            elif choice == "4":
                print(p.verify())
            elif choice == "5":
                entered = input("设备号（逗号分隔），或 ALL 生成全部已启用板：").strip()
                p.factory([s.strip() for s in entered.split(",") if s.strip()])
            elif choice == "6":
                p.manage()
                state = input("启用输入 active，停用输入 inactive，回车返回：").strip()
                if state in ("active", "inactive"):
                    p.manage(input("设备号（英文逗号分隔）：").strip(), state)
            elif choice == "7":
                import_csv(p, Path(input("CSV 路径：").strip().strip('"')))
        except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
            print(f"操作失败：{error}")


def import_csv(p: Production, path: Path) -> None:
    with path.open(encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        if not {"device_id", "uid_hex"}.issubset(reader.fieldnames or []):
            raise ValueError("CSV 必须包含 device_id,uid_hex，可选 notes；不要导入设备密钥。")
        if "device_key_hex" in (reader.fieldnames or []):
            raise ValueError("批量登记只接受设备号和 UID 清单，不接受带设备密钥的产品表。")
        p.register_many(list(reader))


def main() -> None:
    default_project = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description="动物竞技：批量登记、空板烧录资料、一卡多机签名升级包")
    parser.add_argument("action", choices=("menu", "build", "register", "import", "package", "verify", "factory", "manage"), nargs="?", default="menu")
    parser.add_argument("--project-root", type=Path, default=default_project)
    parser.add_argument("--security-root", type=Path)
    parser.add_argument("--output-root", type=Path)
    parser.add_argument("--id")
    parser.add_argument("--uid")
    parser.add_argument("--csv", type=Path)
    parser.add_argument("--apk", type=Path)
    parser.add_argument("--package", type=Path)
    parser.add_argument("--existing-build", action="store_true", help="显式复用现有 BIN，不编译，仅供已核对版本的操作")
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--status", choices=("active", "inactive"))
    args = parser.parse_args()
    p = Production(args.project_root, args.security_root or args.project_root.parent / "tftest", args.output_root)
    if args.action == "menu": menu(p)
    elif args.action == "build": p.keys_valid(); p.build("boot")
    elif args.action == "register":
        if not args.id or not args.uid: parser.error("register 需要 --id 和 --uid")
        p.register_many([{"device_id": args.id, "uid_hex": args.uid}])
    elif args.action == "import":
        if not args.csv: parser.error("import 需要 --csv")
        import_csv(p, args.csv)
    elif args.action == "package": p.package(args.existing_build, args.apk)
    elif args.action == "verify": print(p.verify(args.package))
    elif args.action == "factory":
        if not args.all and not args.id: parser.error("factory 需要 --id 或 --all")
        p.factory(["ALL"] if args.all else args.id.split(","), args.existing_build)
    elif args.action == "manage": p.manage(args.id, args.status)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"错误：{error}", file=sys.stderr)
        raise SystemExit(1)
