"""Package current application sources, matching HMI, hardware and sample PDFs."""
from pathlib import Path
import hashlib
import json
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / '打包/爆破玩家_主工程硬件及说明书_20261201.zip'
PREFIX = '爆破玩家_主工程硬件及说明书'
items = {}
skip_dirs = {'Output', 'Objects', 'Listings', '__pycache__', '.codex-temp', '.git'}
skip_suffixes = {'.pyc', '.o', '.obj', '.crf', '.d', '.dep', '.bak', '.uvoptx', '.scvd'}

def add(path, dest=None):
    path = Path(path)
    assert path.is_file(), f'Missing: {path}'
    name = dest or path.relative_to(ROOT).as_posix()
    assert name not in items or items[name] == path
    items[name] = path

for path in (ROOT / 'v1').rglob('*'):
    if not path.is_file():
        continue
    rel = path.relative_to(ROOT / 'v1')
    if any(p in skip_dirs for p in rel.parts):
        continue
    if path.suffix.lower() in skip_suffixes or '.uvguix.' in path.name:
        continue
    if path.suffix.lower() in ('.pem', '.key'):
        continue
    add(path)

for name in ('抽奖画面_15图.HMI', '抽奖画面_15图.tft', 'frame_app.c',
             'scroll_motion.c', 'scroll_motion.h', 'make_number_cards.py',
             '带屏出奖版本说明.txt'):
    add(ROOT / 'screen-test' / name)
for path in (ROOT / 'screen-test/number-cards').rglob('*'):
    if path.is_file():
        add(path)
for name in ('boom_gd32f407.hex', 'boom_gd32f407.bin', 'boom_gd32f407.axf',
             'build_award_20261126.log'):
    add(ROOT / 'screen-test/Output' / name)
add(ROOT / '爆破玩家带屏版出奖设置查账说明书.docx')
add(r'E:\game-pro\一代\元气小丑6.eprj2', '硬件工程/元气小丑6.eprj2')
add(r'C:\Users\TwT\Desktop\烟花庆典使用说明书.pdf', '示例说明书/烟花庆典使用说明书.pdf')
add(r'C:\Users\TwT\Desktop\烟花庆典主板接口说明书.pdf', '示例说明书/烟花庆典主板接口说明书.pdf')

references = {}
for project in sorted((ROOT / 'v1/Projects/MDK-ARM').glob('*.uvprojx')):
    references[project.name] = []
    for element in ET.parse(project).iter('FilePath'):
        src = (project.parent / element.text.replace('\\', '/')).resolve()
        assert src.is_relative_to(ROOT), f'External reference: {src}'
        name = src.relative_to(ROOT).as_posix()
        assert name in items, f'Not included: {project.name}: {name}'
        references[project.name].append(name)

readme = '''爆破玩家 主工程 硬件工程及说明书
打包日期：2026年12月1日

当前带屏主工程入口：v1\\Projects\\MDK-ARM\\boom_screen_test.uvprojx
此工程已接入幸运转盘出奖、设置及C01至C94查账；不再只是按键选图测试。
GD32F407ZG，Keil ARM Compiler 5，GigaDevice.GD32F4xx_DFP 3.5.0。
保留了v1完整源码、驱动、测试、BootSupport及四个Keil工程。
其他三个工程为原无屏/原A/B工程，未启用本次带屏玩法，不能混淆。

屏幕源工程：screen-test\\抽奖画面_15图.HMI
屏幕下载文件：screen-test\\抽奖画面_15图.tft
GD带屏直烧文件：screen-test\\Output\\boom_gd32f407.hex 或 .bin
带屏固件编译于2026年11月26日，记录为0错误、0警告，本次打包没有修改代码。
带屏HEX从0x08000000启动，不能用它覆盖需要保留Bootloader的主板。
本包不含带屏A/B升级卡、生产签名私钥和机台授权表。

硬件工程：硬件工程\\元气小丑6.eprj2
这是指定硬件文件的原样副本，没有更改原理图或PCB。

爆破玩家当前说明书：根目录《爆破玩家带屏版出奖设置查账说明书.docx》。
两份示例说明书在“示例说明书”目录：
  烟花庆典使用说明书.pdf
  烟花庆典主板接口说明书.pdf
示例是参考资料；爆破玩家当前规则以其自身说明书及带屏源码为准。

解压整个压缩包，保留v1与screen-test目录的相邻关系，再打开工程。
Keil工程中fromelf工具默认位置为C:\\Keil_v5\\ARM\\ARMCC\\Bin\\fromelf.exe，
另一台电脑若安装位置不同，请修改After Build中的工具位置。
屏幕运行波特率512000，8N1；PA9/TX1接屏幕RX，PA10/RX1接屏幕TX，GND共地。

文件清单.json记录各文件长度、SHA256及Keil源文件引用。
'''

OUT.parent.mkdir(exist_ok=True)
assert not OUT.exists(), f'Existing package will not be overwritten: {OUT}'
manifest = {'snapshot_date': '2026-12-01', 'keil_references': references, 'files': []}
with zipfile.ZipFile(OUT, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    for name, src in sorted(items.items()):
        data = src.read_bytes()
        manifest['files'].append({'path': name, 'bytes': len(data),
                                  'sha256': hashlib.sha256(data).hexdigest()})
        z.writestr(f'{PREFIX}/{name}', data)
    z.writestr(f'{PREFIX}/先看这里.txt', readme.encode('utf-8-sig'))
    z.writestr(f'{PREFIX}/文件清单.json', json.dumps(manifest, ensure_ascii=False, indent=2).encode('utf-8'))

with zipfile.ZipFile(OUT) as z:
    assert z.testzip() is None
    for item in manifest['files']:
        assert hashlib.sha256(z.read(f"{PREFIX}/{item['path']}")).hexdigest() == item['sha256']
        assert hashlib.sha256(items[item['path']].read_bytes()).hexdigest() == item['sha256']
print(json.dumps({'archive': str(OUT), 'size_bytes': OUT.stat().st_size,
                  'files': len(items) + 2, 'verified_projects': list(references)}, ensure_ascii=False))
