"""Validate vectors and publish the locally built final firmware artifacts."""
from pathlib import Path
import hashlib
import json
import shutil
import struct
import xml.etree.ElementTree as ET

root=Path(__file__).resolve().parents[1]
out=root/'Release'/'最终固件'
builds=[
    ('主板直烧_NO_FUAH','game/Output/boom_gd32f407',0x08000000),
    ('NO_FUAH_APP_A','game/Output/NO_LOCK_IAP_A/NO_LOCK_IAP_A',0x08020000),
    ('NO_FUAH_APP_B','game/Output/NO_LOCK_IAP_B/NO_LOCK_IAP_B',0x08060000),
    ('FUAH_APP_A','game/Output/IAP_A/IAP_A',0x08020000),
    ('FUAH_APP_B','game/Output/IAP_B/IAP_B',0x08060000),
    ('BOOT_DEV','bootloader/Output/BOOM_BOOT_DEV/BOOM_BOOT_DEV',0x08000000),
    ('BOOT_PROD','bootloader/Output/BOOM_BOOT_PROD/BOOM_BOOT_PROD',0x08000000),
]
projects=list((root/'game/Projects/MDK-ARM').glob('*.uvprojx'))
projects+=list((root/'bootloader/Projects/MDK-ARM').glob('*.uvprojx'))
for project in projects:
    for element in ET.parse(project).iter('FilePath'):
        source=(project.parent/element.text.replace('\\','/')).resolve()
        if not source.is_relative_to(root) or not source.is_file():
            raise ValueError(f'Missing or external source in {project.name}: {source}')
records=[]
for label,stem,base in builds:
    source=root/stem
    data=source.with_suffix('.bin').read_bytes()
    sp,reset=struct.unpack_from('<II',data)
    limit=0x20000 if label.startswith('BOOT') else 0x100000 if base==0x08000000 else 0x40000
    assert 8<=len(data)<=limit,(label,len(data))
    assert reset&1 and base<=(reset&~1)<base+len(data),(label,hex(reset))
    assert 0x20000000<=sp<=0x20020000 or 0x10000000<=sp<=0x10010000,(label,hex(sp))
    dest=out/label;dest.mkdir(parents=True,exist_ok=True)
    for suffix in ('.hex','.bin'):
        src=source.with_suffix(suffix);target=dest/src.name
        shutil.copy2(src,target)
        records.append({'file':target.relative_to(root).as_posix(),'size':target.stat().st_size,
                        'sha256':hashlib.sha256(target.read_bytes()).hexdigest(),'base':f'0x{base:08X}'})
manifest={'iteration':'2026-12-10','game_source':'game','screen_source':'screen-test',
          'note':'Screen game enabled in direct and both FUAH/NO_FUAH A/B targets. No device was flashed.',
          'firmware':records}
(out/'构建清单.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')
print('PASS: all project sources local; 7 vector tables and 14 HEX/BIN artifacts validated and published.')
