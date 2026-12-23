"""Prepare a public-source snapshot; never copy production credentials."""
from pathlib import Path
import csv
import hashlib
import json
import re
import shutil
import stat
import xml.etree.ElementTree as ET

root=Path(__file__).resolve().parents[1]
dest=root/'.upload-boomgamer'
assert (dest/'.git').is_dir()
roots=['finall-boom','v1','screen-test','tjc','电脑抽奖','tools',
       'display-lamp-test','eye-input-test','lamp-3x3-test','long-eye-lamp-test']
skip_parts={'历史版本','Backups','__pycache__','.git','.codex','tmp','Listings','Objects','RTE_Components.h.bak'}
skip_suffix={'.o','.obj','.d','.dep','.crf','.lnp','.axf','.map','.htm','.bak','.pyc','.pyo','.pem','.key'}
copied=[]
def copy(src,rel):
    out=dest/rel;out.parent.mkdir(parents=True,exist_ok=True)
    if out.exists():out.chmod(out.stat().st_mode|stat.S_IWRITE)
    shutil.copy2(src,out);copied.append(rel.as_posix())
def allowed(rel):
    if any(p in skip_parts for p in rel.parts):return False
    if '产品表' in rel.parts:return False
    if rel.parts[:2]==('finall-boom','Release') and (len(rel.parts)<3 or rel.parts[2]!='最终固件'):return False
    if rel.suffix.lower() in skip_suffix or '.uvguix.' in rel.name:return False
    if rel.name.startswith('~$'):return False
    if rel.suffix.lower() in ('.enc','.sec'):return False
    if rel.name.upper() in ('DEVICE_IDENTITY.BIN','DEVICE_IDENTITY.HEX','IDENTITY.BIN','IDENTITY.HEX'):return False
    if rel.suffix.lower()=='.zip':return False
    if 'Output' in rel.parts and rel.suffix.lower() not in ('.hex','.bin','.log'):return False
    return True
for directory in roots:
    for src in (root/directory).rglob('*'):
        rel=src.relative_to(root)
        if src.is_file() and allowed(rel):copy(src,rel)
for directory in (root/'打包').iterdir():
    if directory.is_dir():
        for src in directory.rglob('*'):
            rel=src.relative_to(root)
            if src.is_file() and allowed(rel):copy(src,rel)
for src in root.glob('*.docx'):copy(src,src.relative_to(root))

# Keep public format definitions and empty registration/history templates only.
registry=root/'finall-boom/产品表'
for name in ('devices.csv','universal_package_history.csv'):
    with (registry/name).open(encoding='utf-8-sig',newline='') as f:fields=next(csv.reader(f))
    out=dest/'finall-boom/产品表'/name;out.parent.mkdir(parents=True,exist_ok=True)
    with out.open('w',encoding='utf-8-sig',newline='') as f:csv.writer(f).writerow(fields)
for name in ('product_models.csv','产品表说明.md'):
    copy(registry/name,Path('finall-boom/产品表')/name)
public=registry/'签名密钥/manufacturer_ed25519_public.bin'
copy(public,Path('finall-boom/产品表/签名密钥/manufacturer_ed25519_public.bin'))

# User-provided hardware sources accompany the board projects.
hardware=[Path(r'E:\game-pro\一代\元气小丑6.eprj2')]
wechat=Path(r'E:\WeChat\xwechat_files\wxid_78gscncqv52m22_a581\msg\file\2026-12')
hardware += [wechat/n for n in ('单钩开关.eprj2','彩灯板新.eprj2','数码板4094-9位.eprj2','带钩灯板新.eprj2')]
for src in hardware:
    if src.is_file():copy(src,Path('硬件工程')/src.name)
desktop=Path(r'C:\Users\TwT\Desktop')
for name in ('爆破玩家硬件接口说明书.docx','烟花庆典主板接口说明书.pdf','烟花庆典使用说明书.pdf'):
    src=desktop/name
    if src.is_file():copy(src,Path('说明书')/name)

readme='''# 爆破玩家工程

`boomgamer` 分支收录游戏、Bootloader、各板独立测试、屏幕界面和电脑屏幕调试工具。

| 目录 | 内容 |
|---|---|
| `finall-boom/game` | 最终新板带屏游戏源码，后续迭代以此为准 |
| `finall-boom/bootloader` | DEV/PROD Bootloader源码及Keil工程 |
| `finall-boom/Release/最终固件` | 已编译的直烧、FUAH/NO_FUAH A/B及Boot固件 |
| `finall-boom/screen-test` | 最终配套15图HMI、TFT和屏幕显示代码 |
| `v1` | 原游戏基准工程 |
| `screen-test`、`tjc` | 屏幕调试、早期界面和说明 |
| `电脑抽奖/电脑抽奖` | Python电脑抽奖与串口屏调试工具，含启动脚本、依赖清单 |
| `eye-input-test` | IN15/IN16输入诊断 |
| `lamp-3x3-test` | 九宫格灯板独立测试 |
| `display-lamp-test` | 九位数码板＋九宫格灯板级联测试 |
| `long-eye-lamp-test` | 长光眼灯板独立测试 |
| `打包` | 两路奖励光眼和屏幕随机抽奖测试的完整工程目录 |
| `硬件工程`、`说明书` | 所用板卡工程和接线说明 |
| `tools` | 工程生成、文档和打包脚本 |

## 使用

用Keil ARM Compiler 5打开对应 `.uvprojx`。最终直烧工程为
`finall-boom/game/Projects/MDK-ARM/boom_gd32f407.uvprojx`。
全部最终固件可通过 `finall-boom/05_编译全部最终固件.cmd` 编译。

屏幕使用淘晶驰USART HMI编辑 `.HMI`，下载 `.tft` 到屏幕；运行512000、8N1。
编辑器安装包不在原工程目录中，本分支包含现有Python屏幕工具及HMI/TFT。
电脑调试工具运行前安装其 `requirements.txt` 中的依赖。

正式光眼IN18～IN26对应1～9，幸运光眼IN15/IN16；上下灯板和数码板接线见说明书。
直烧文件从0x08000000启动；已有Bootloader的设备应使用配套A/B升级流程。

## 生产资料

此分支不包含厂家私钥、设备密钥、真实设备登记、身份文件、实机初始化卡或加密升级卡。
产品表仅提供空模板。现有Boot公钥及格式保留，以保证源码可核对；生产签名必须由原授权方使用本地保管的密钥执行。
不要删除公钥后直接换钥给已出货机器升级。

历史备份、IDE个人状态和编译中间文件未收录。主板与屏幕工程的原相对目录关系保留。
'''
(dest/'README.md').write_text(readme,encoding='utf-8')
(dest/'.gitignore').write_text('''__pycache__/
*.pyc
*.o
*.obj
*.crf
*.dep
*.d
*.axf
*.map
*.lnp
*.uvguix.*
*.bak
~$*
*.pem
*.key
*.ENC
*.SEC
**/身份文件/
**/Release/新板初始化/
**/Release/通用升级包/
**/manufacturer_ed25519_private*
''',encoding='utf-8')
projects=list(dest.rglob('*.uvprojx'))
for project in projects:
    for node in ET.parse(project).iter('FilePath'):
        p=(project.parent/node.text.replace('\\','/')).resolve()
        assert p.is_relative_to(dest) and p.is_file(),(str(project),str(p))
for p in dest.rglob('*'):
    if not p.is_file() or '.git' in p.relative_to(dest).parts:continue
    assert p.stat().st_size<100*1024*1024,p
    if p.suffix.lower() in ('.py','.h','.c','.txt','.md','.ps1','.json','.csv'):
        data=p.read_bytes()
        assert not re.search(rb'-----BEGIN (?:RSA )?PRIVATE KEY-----\r?\n',data),p
records=[{'file':p.relative_to(dest).as_posix(),'size':p.stat().st_size,
          'sha256':hashlib.sha256(p.read_bytes()).hexdigest()}
         for p in dest.rglob('*') if p.is_file() and '.git' not in p.relative_to(dest).parts]
(dest/'上传文件清单.json').write_text(json.dumps({'projects':len(projects),'files':records},ensure_ascii=False,indent=2),encoding='utf-8')
print('Files:',len(records),'Keil projects:',len(projects),'MiB:',round(sum(x['size'] for x in records)/1048576,1))
print('PASS: project references local, no private-key PEM content, production credentials excluded.')
