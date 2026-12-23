"""Snapshot the current matching HMI and Keil screen-game project."""
from pathlib import Path
import hashlib
import json
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / '打包' / '爆破玩家_屏幕工程与GD测试工程_20261126.zip'
PREFIX = '爆破玩家_屏幕与GD测试工程'
PROJECT = ROOT / 'v1/Projects/MDK-ARM/boom_screen_test.uvprojx'
files = set()
for directory in ('App', 'BSP', 'BootSupport', 'Drivers', 'Service', 'User', 'Tests'):
    for path in (ROOT / 'v1' / directory).rglob('*'):
        if not path.is_file():
            continue
        rel = path.relative_to(ROOT)
        if any(part in ('__pycache__', '.codex-temp', 'Output', 'Listings', 'Objects') for part in rel.parts):
            continue
        if path.suffix.lower() in ('.pyc', '.o', '.obj', '.crf', '.d', '.dep', '.bak'):
            continue
        files.add(path)
files.add(PROJECT)
for path in (PROJECT.parent / 'RTE').rglob('*'):
    if path.is_file():
        files.add(path)
for name in (
    'screen-test/抽奖画面_15图.HMI', 'screen-test/抽奖画面_15图.tft',
    'screen-test/frame_app.c', 'screen-test/scroll_motion.c',
    'screen-test/scroll_motion.h', 'screen-test/make_number_cards.py',
    'screen-test/带屏出奖版本说明.txt',
    'screen-test/Output/boom_gd32f407.hex',
    'screen-test/Output/boom_gd32f407.bin',
    'screen-test/Output/boom_gd32f407.axf',
    'screen-test/Output/build_award_20261126.log',
    '爆破玩家带屏版出奖设置查账说明书.docx',
):
    path = ROOT / name
    assert path.is_file(), f'Missing required file: {path}'
    files.add(path)
files.update(p for p in (ROOT / 'screen-test/number-cards').rglob('*') if p.is_file())

# Every source path explicitly registered by Keil must be present.
project_tree = ET.parse(PROJECT)
references = []
for element in project_tree.iter('FilePath'):
    path = (PROJECT.parent / element.text.replace('\\', '/')).resolve()
    assert path.is_relative_to(ROOT), f'External source: {path}'
    assert path in files, f'Source not packaged: {path}'
    references.append(path.relative_to(ROOT).as_posix())

readme = '''爆破玩家 屏幕工程与GD带屏测试工程
打包日期：2026年11月26日

1. 屏幕界面工程
打开 screen-test\\抽奖画面_15图.HMI。
屏幕下载文件 screen-test\\抽奖画面_15图.tft。
包含九个人物和数字1至6占位图；当前游戏只把数字1、2、3作为3币、5币、10币结果。
人物reel0至reel8及图片ID顺序请保持不变。

2. GD工程
用Keil打开 v1\\Projects\\MDK-ARM\\boom_screen_test.uvprojx。
目标名仍为 Boom_Screen_Button_Test，但当前已经是带屏游戏出奖版本。
包含幸运口触发、最终落点后选奖、补灯、3/5/10币、设置和C01至C94查账。
GD32F407ZG；ARM Compiler 5；GigaDevice.GD32F4xx_DFP 3.5.0。
提取整个压缩包后再打开工程，保留v1与screen-test的相邻关系。
工程的BIN导出命令使用 C:\\Keil_v5\\ARM\\ARMCC\\Bin\\fromelf.exe，
若另一台电脑的Keil安装位置不同，在工程After Build中修改该工具路径。

3. 已编译GD固件
screen-test\\Output\\boom_gd32f407.hex
screen-test\\Output\\boom_gd32f407.bin
screen-test\\Output\\boom_gd32f407.axf
build_award_20261126.log为编译记录，0错误、0警告。
固件为0x08000000直烧版；已安装Bootloader的主板不能直接覆盖此固件。
本包没有带屏A/B升级卡，也不含生产私钥和设备授权表。

4. 接线
主板PA9/TX1接屏幕RX，PA10/RX1接屏幕TX，两端GND共地。
运行波特率512000，8N1，双向接线用于逐帧回应。
上位机连接屏幕下载时按屏幕工具要求操作。

5. 操作说明
参见根目录《爆破玩家带屏版出奖设置查账说明书.docx》及
screen-test\\带屏出奖版本说明.txt。
普通连线奖按退奖键领取；九格全亮领取100币加当前彩金。
转盘3/5/10币独立吐币；重复落点后的转盘禁止补灯。
本包是当前源码和固件快照，仍需接板验证机械、光眼和屏幕效果。

文件清单.json记录每个文件的SHA256和Keil源文件引用，便于传输后核对。
'''

OUTPUT.parent.mkdir(parents=True, exist_ok=True)
if OUTPUT.exists():
    raise FileExistsError(f'Refuse to overwrite package: {OUTPUT}')
manifest = {'project': PROJECT.relative_to(ROOT).as_posix(),
            'keil_source_references': references, 'files': []}
with zipfile.ZipFile(OUTPUT, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    for path in sorted(files):
        rel = path.relative_to(ROOT).as_posix()
        data = path.read_bytes()
        z.writestr(f'{PREFIX}/{rel}', data)
        manifest['files'].append({'path': rel, 'bytes': len(data),
                                  'sha256': hashlib.sha256(data).hexdigest()})
    z.writestr(f'{PREFIX}/先看这里.txt', readme.encode('utf-8-sig'))
    z.writestr(f'{PREFIX}/文件清单.json', json.dumps(manifest, ensure_ascii=False, indent=2).encode('utf-8'))

with zipfile.ZipFile(OUTPUT) as z:
    assert z.testzip() is None
    for item in manifest['files']:
        data = z.read(f"{PREFIX}/{item['path']}")
        assert hashlib.sha256(data).hexdigest() == item['sha256']
    assert len(references) > 80
print(json.dumps({'archive': str(OUTPUT), 'size_bytes': OUTPUT.stat().st_size,
                  'files': len(manifest['files']) + 2,
                  'verified_keil_sources': len(references)}, ensure_ascii=False))
