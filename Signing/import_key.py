from pathlib import Path
import re, getpass
from cryptography.hazmat.primitives import serialization as s
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

def load(data, password, pub):
    key = s.load_pem_private_key(data, password)
    if not isinstance(key, Ed25519PrivateKey) or key.public_key().public_bytes_raw() != pub:
        raise ValueError("密钥不匹配")
    return key

def install(folder, header, target, password):
    pub = (folder / "manufacturer_ed25519_public.bin").read_bytes()
    expected = bytes(int(x,16) for x in re.findall(rb"0x([0-9a-fA-F]{2})", header.read_bytes()))
    if len(pub)!=32 or pub != expected:
        raise ValueError("启动程序的公钥不匹配")
    key = load((folder / "signing.encrypted.pem").read_bytes(), password, pub)
    private = target / "manufacturer_ed25519_private.pem"
    public = target / "manufacturer_ed25519_public.bin"
    if private.exists():
        load(private.read_bytes(), None, pub)
    if public.exists() and public.read_bytes()!=pub:
        raise ValueError("本地公钥冲突")
    target.mkdir(parents=True,exist_ok=True)
    for path,data in [(public,pub),(private,key.private_bytes(s.Encoding.PEM,s.PrivateFormat.PKCS8,s.NoEncryption()))]:
        if not path.exists():
            with path.open("xb") as f:
                f.write(data)
    load(private.read_bytes(),None,pub)

if __name__ == "__main__":
    folder = Path(__file__).resolve().parent
    root = folder.parent
    project = "finall-joker"
    print("正在导入 反段码小丑 签名密钥。仅限授权制包电脑。")
    if project=="runhorse":
        work = Path(input("输入生产工作目录，回车使用 C:/AnimalRaceProduction ").strip().strip('"') or "C:/AnimalRaceProduction")
        base = work / "tftest"
        header = work / "game/Bootloader/Boot/Inc/boot_signing_public_key.h"
        if not (base/"tools/key_management.py").is_file():
            raise SystemExit("请先按照从空板到整机验收第2节准备工作目录。")
    else:
        base = root / project
        header = base / "bootloader/Boot/Inc/boot_signing_public_key.h"
    target = base/"产品表/签名密钥"
    try:
        if not header.is_file():
            raise SystemExit("未找到 "+str(header))
        install(folder,header,target,getpass.getpass("输入负责人提供的解锁密码，输入时不显示字符 ").encode())
    except ValueError:
        raise SystemExit("密码错误、文件损坏或公私钥不一致。已停止，请联系负责人，禁止重新生成密钥。")
    except OSError as exc:
        raise SystemExit("读写失败，请检查目录和权限 "+str(exc))
    print("密钥导入并校验成功。仅在本机使用，禁止外发。",target)
    print("已有设备请核对原 devices.csv 和发布历史。密钥校验通过不代表设备已授权。")
