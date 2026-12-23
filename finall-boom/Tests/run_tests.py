"""Exercise the real packager and production Boot crypto without hardware.
All fake devices, cards and release history stay in an OS temporary folder.
"""
from pathlib import Path
import csv
import os
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
TOOLS=ROOT/'制包工具'
sys.path.insert(0,str(TOOLS))
from secure_common import build_identity, read_registry, MANIFEST, MODEL
from verify_universal_package import verify_package

def run(script,*args,ok=True):
    result=subprocess.run([sys.executable,str(TOOLS/script),*map(str,args)],capture_output=True,
                          text=True,encoding='utf-8',env={**os.environ,'PYTHONUTF8':'1'})
    assert (result.returncode==0)==ok,(script,result.stdout,result.stderr)
    return result

def compile_host(work):
    vcvars=Path(r'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat')
    boot=ROOT/'bootloader'
    includes=[ROOT/'Tests',boot/'Boot/Inc',boot/'Shared',boot/'ThirdParty/Monocypher']
    sources=[ROOT/'Tests/test_boot_package.c',boot/'Boot/Src/boot_crypto.c',boot/'Boot/Src/boot_secure.c',
             boot/'ThirdParty/Monocypher/monocypher.c',boot/'ThirdParty/Monocypher/monocypher-ed25519.c']
    args=' '.join(f'/I"{p}"' for p in includes)
    files=' '.join(f'"{p}"' for p in sources)
    exe=work/'boot_test.exe'
    command=f'call "{vcvars}" >nul && cl /nologo /TC /utf-8 /W3 {args} {files} /Fe:"{exe}"'
    result=subprocess.run(command,shell=True,cwd=work,capture_output=True)
    assert result.returncode==0,result.stdout.decode(errors='replace')
    return exe

def main():
    registry_real=ROOT/'产品表/devices.csv'
    original_registry=registry_real.read_bytes()
    history_real=ROOT/'产品表/universal_package_history.csv'
    original_history=history_real.read_bytes() if history_real.exists() else None
    public=ROOT/'产品表/签名密钥/manufacturer_ed25519_public.bin'
    with tempfile.TemporaryDirectory(prefix='boom-iap-') as temp:
        work=Path(temp); registry=work/'devices.csv'; history=work/'history.csv'
        registry.write_text('device_id,uid_hex,device_key_hex,status,notes,created_at\n',encoding='utf-8')
        run('register_device.py','--id','999-001','--uid','00112233445566778899AABB','--registry',registry)
        run('register_device.py','--id','999-002','--uid','112233445566778899AABBCC','--registry',registry)
        run('register_device.py','--id','999-001','--uid','00112233445566778899AABB','--registry',registry,ok=False)
        run('manage_devices.py','--registry',registry,'--set','inactive','--ids','999-002')
        exe=compile_host(work)
        previous=0
        for variant,folder in [('NO_FUAH','NO_LOCK_IAP'),('FUAH','IAP')]:
            output=work/variant
            run('universal_iap_packager.py','--variant',variant,'--registry',registry,'--history',history,'--output',output)
            package=output/'IAP'
            result=verify_package(package,registry,public)
            assert result['count']==1 and result['release']>previous
            previous=result['release']
            row=read_registry(registry)[0]
            (work/'identity.bin').write_bytes(build_identity(bytes.fromhex(row['uid_hex']),row['device_id'],bytes.fromhex(row['device_key_hex'])))
            for slot in ('A','B'):
                source=ROOT/f'game/Output/{folder}_{slot}/{folder}_{slot}.bin'
                shutil.copy2(source,work/f'app_{slot.lower()}.bin')
                assert source.read_bytes()==result['apps'][0 if slot=='A' else 1]
            subprocess.run([str(exe),str(package),str(work)],check=True)
            run('verify_universal_package.py','--variant',variant,'--registry',registry,'--package',package)
            for name in ('APP_A.ENC','APP_B.ENC','UPDATE.SEC','DEVICES.SEC'):
                path=package/name; clean=path.read_bytes(); bad=bytearray(clean);bad[-1]^=1;path.write_bytes(bad)
                run('verify_universal_package.py','--registry',registry,'--package',package,ok=False)
                path.write_bytes(clean)
            run('make_factory_card.py','--id','999-001','--variant',variant,'--registry',registry,'--package',package,'--output',work/f'factory-{variant}')
            factory=work/f'factory-{variant}'
            assert (factory/'IAP/IDENTITY.SEC').read_bytes()==(work/'identity.bin').read_bytes()
            assert (factory/'首次烧录_DEV.hex').exists() and not (factory/'首次烧录_PROD.hex').exists()
            run('make_factory_card.py','--id','999-002','--registry',registry,'--package',package,'--output',work/'inactive',ok=False)
        run('universal_iap_packager.py','--registry',registry,'--app-a',work/'app_b.bin','--app-b',work/'app_a.bin','--history',history,'--output',work/'wrong-slot',ok=False)
        run('manage_devices.py','--registry',registry,'--set','inactive','--ids','999-001')
        run('universal_iap_packager.py','--registry',registry,'--history',history,'--output',work/'empty',ok=False)
        assert registry_real.read_bytes()==original_registry
        assert (history_real.read_bytes() if history_real.exists() else None)==original_history
    print('PASS: both variants, active/inactive, duplicate UID/ID, monotonic releases, tamper rejection, DEV factory cards; production registry/history unchanged')

if __name__=='__main__': main()
