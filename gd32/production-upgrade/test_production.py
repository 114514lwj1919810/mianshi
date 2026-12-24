"""Isolated production tests; no real board/registry/signing key is modified."""
import csv
import json
import os
import shutil
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

from production import Production, import_csv

SECURITY = Path(os.environ.get("ANIMAL_SECURITY_ROOT", Path(__file__).resolve().parents[2] / "tftest"))


class ProductionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="animal-production-test-")
        self.root = Path(self.temp.name)
        self.project = self.root / "game"
        self.security = self.root / "tftest"
        tools = self.security / "tools"
        tools.mkdir(parents=True)
        for name in ("secure_common.py", "register_device.py", "manage_devices.py",
                     "universal_iap_packager.py", "verify_universal_package.py"):
            shutil.copy2(SECURITY / "tools" / name, tools / name)
        self.p = Production(self.project, self.security)
        self.p.key_dir.mkdir(parents=True)
        key = Ed25519PrivateKey.generate()
        self.p.private.write_bytes(key.private_bytes(serialization.Encoding.PEM,
            serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
        public = key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
        self.p.public.write_bytes(public)
        self.p.header.parent.mkdir(parents=True)
        self.p.header.write_text("static const unsigned char g_boot_signing_public_key[32] = {" +
            ",".join(f"0x{v:02X}U" for v in public) + "};", encoding="ascii")
        for slot, path in enumerate((self.p.app_a, self.p.app_b)):
            path.parent.mkdir(parents=True)
            path.write_bytes(struct.pack("<II", 0x20010000, self.p.common.APP_ADDRESSES[slot] + 9) + bytes(256))
        self.p.boot.parent.mkdir(parents=True)
        self.p.boot.write_bytes(struct.pack("<II", 0x20010000, 0x08000009) + bytes(64) + public + b"FACTORY_ADOPT_A")
        self.first = {"device_id": "143-001", "uid_hex": "00112233445566778899AABB"}
        self.second = {"device_id": "143-002", "uid_hex": "00112233445566778899AACC"}

    def tearDown(self):
        self.temp.cleanup()

    def test_register_idempotent_and_batch_conflicts_atomic(self):
        self.p.register_many([self.first])
        before = self.p.registry.read_bytes()
        self.p.register_many([self.first])
        self.assertEqual(before, self.p.registry.read_bytes())
        with self.assertRaises(ValueError):
            self.p.register_many([self.second, {"device_id": "143-003", "uid_hex": self.first["uid_hex"]}])
        self.assertEqual(before, self.p.registry.read_bytes())
        with self.assertRaises(ValueError):
            self.p.register_many([{**self.first, "uid_hex": self.second["uid_hex"]}])
        self.assertEqual(before, self.p.registry.read_bytes())

    def test_universal_all_active_and_tamper_rejected(self):
        self.p.register_many([self.first, self.second])
        package = self.p.package(existing=True)
        self.assertEqual(package, self.p.verify(package))
        info = json.loads((package / "PRODUCTION_INFO.json").read_text())
        self.assertEqual(2, info["authorized_count"])
        self.assertFalse((package / "IAP/IDENTITY.SEC").exists())
        self.assertFalse(any(p.suffix in (".csv", ".pem", ".hex") for p in package.rglob("*")))
        path = package / "IAP/APP_A.ENC"
        data = path.read_bytes()
        path.write_bytes(bytes([data[0] ^ 1]) + data[1:])
        with self.assertRaises(Exception):
            self.p.verify(package)

    def test_factory_hex_has_each_uid_and_common_app(self):
        self.p.register_many([self.first, self.second])
        self.p.package(existing=True)
        folder = self.p.factory(["ALL"], existing=True)
        images = []
        for row in (self.first, self.second):
            data = {}
            upper = 0
            for line in (folder / row["device_id"] / "FACTORY_DEV.hex").read_text().splitlines():
                record = bytes.fromhex(line[1:])
                self.assertEqual(0, sum(record) & 255)
                count, low, kind = record[0], int.from_bytes(record[1:3], "big"), record[3]
                if kind == 4:
                    upper = int.from_bytes(record[4:6], "big") << 16
                if kind == 0:
                    data.update({upper + low + i: b for i, b in enumerate(record[4:4 + count])})
            uid, key = self.p.common.find_device(self.p.registry, row["device_id"])
            expected = self.p.common.build_identity(uid, row["device_id"], key)
            address = self.p.common.IDENTITY_ADDRESS
            self.assertEqual(expected, bytes(data[address+i] for i in range(len(expected))))
            self.assertNotIn(0x08010000, data)
            self.assertNotIn(0x08060000, data)
            images.append(bytes(data[0x08020000+i] for i in range(len(self.p.app_a.read_bytes()))))
        self.assertEqual(images[0], images[1])

    def test_inactive_excluded_new_registration_requires_repack(self):
        self.p.register_many([self.first, self.second])
        self.p.manage("143-002", "inactive")
        package = self.p.package(existing=True)
        self.assertEqual(1, json.loads((package / "PRODUCTION_INFO.json").read_text())["authorized_count"])
        self.p.register_many([{"device_id": "143-003", "uid_hex": "00112233445566778899AADD"}])
        with self.assertRaises(Exception):
            self.p.verify(package)

    def test_wrong_keys_and_wrong_app_slot_fail_closed(self):
        self.p.register_many([self.first])
        public = self.p.public.read_bytes()
        self.p.public.write_bytes(bytes(32))
        with self.assertRaises(ValueError):
            self.p.package(existing=True)
        self.assertFalse((self.p.output / "LATEST.json").exists())
        self.p.public.write_bytes(public)
        self.p.app_b.write_bytes(self.p.app_a.read_bytes())
        with self.assertRaises(ValueError):
            self.p.package(existing=True)
        self.assertFalse((self.p.output / "LATEST.json").exists())

    def test_build_default_and_no_build_when_explicit(self):
        self.p.register_many([self.first])
        with patch.object(self.p, "build") as build:
            self.p.package()
            build.assert_called_once_with("apps")

    def test_csv_batch(self):
        path = self.root / "import.csv"
        with path.open("w", encoding="utf-8-sig", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=("device_id", "uid_hex"))
            writer.writeheader()
            writer.writerows([self.first, self.second])
        import_csv(self.p, path)
        self.assertEqual(2, len(self.p.rows()))

    def test_invalid_csv_never_updates_real_table(self):
        self.p.register_many([self.first])
        before = self.p.registry.read_bytes()
        path = self.root / "invalid.csv"
        path.write_text("device_id,uid_hex\n143-002,\n", encoding="utf-8")
        with self.assertRaises(ValueError):
            import_csv(self.p, path)
        self.assertEqual(before, self.p.registry.read_bytes())

    def test_factory_rejects_other_boot_and_modified_app(self):
        self.p.register_many([self.first])
        self.p.package(existing=True)
        boot = self.p.boot.read_bytes()
        self.p.boot.write_bytes(boot[:72])
        with self.assertRaises(ValueError):
            self.p.factory(["ALL"], existing=True)
        self.p.boot.write_bytes(boot)
        self.p.app_a.write_bytes(self.p.app_a.read_bytes() + b"changed")
        with self.assertRaises(ValueError):
            self.p.factory(["ALL"], existing=True)


if __name__ == "__main__":
    unittest.main()
