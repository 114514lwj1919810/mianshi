"""One-time seed of the self-contained final game from the v1 baseline."""
from pathlib import Path
import shutil
import xml.etree.ElementTree as ET

root=Path(__file__).resolve().parents[1]
final=root/'finall-boom'
game=final/'game'
if game.exists():
    raise SystemExit('Final game already exists; edit it directly, do not overwrite iteration work.')
ignore=shutil.ignore_patterns('Output','Listings','Objects','__pycache__','*.uvguix.*','*.bak','*.o','*.crf','*.d','*.dep')
shutil.copytree(root/'v1',game,ignore=ignore)
screen=final/'screen-test';screen.mkdir(exist_ok=True)
for name in ('frame_app.c','scroll_motion.c','scroll_motion.h','抽奖画面_15图.HMI','抽奖画面_15图.tft'):
    shutil.copy2(root/'screen-test'/name,screen/name)
backup=final/'历史版本'/'20261210_调整新板前'
for name in ('制包工具/build_apps.ps1','制包工具/universal_iap_packager.py','Tests/run_tests.py','使用说明.md','验证记录.md'):
    target=backup/name;target.parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(final/name,target)
for source in (final/'bootloader/Output').rglob('*'):
    if source.is_file() and source.suffix.lower() in ('.hex','.bin'):
        target=backup/'bootloader-Output'/source.relative_to(final/'bootloader/Output')
        target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(source,target)

for name in ('boom_gd32f407.uvprojx','boom_gd32f407_iap.uvprojx','boom_gd32f407_no_lock_iap.uvprojx'):
    project=game/'Projects/MDK-ARM'/name;t=ET.parse(project)
    for target in t.findall('./Targets/Target'):
        defines=target.find('TargetOption/TargetArmAds/Cads/VariousControls/Define')
        defines.text=defines.text+',BOOM_SCREEN_GAME=1'
        files={f.findtext('FileName') for f in target.findall('./Groups/Group/Files/File')}
        group=ET.SubElement(target.find('Groups'),'Group');ET.SubElement(group,'GroupName').text='Boom screen game'
        fs=ET.SubElement(group,'Files')
        for filename,path in (('frame_app.c',r'..\..\..\screen-test\frame_app.c'),('scroll_motion.c',r'..\..\..\screen-test\scroll_motion.c'),('boom_award.c',r'..\..\Service\Src\boom_award.c')):
            if filename in files:continue
            f=ET.SubElement(fs,'File');ET.SubElement(f,'FileName').text=filename
            ET.SubElement(f,'FileType').text='1';ET.SubElement(f,'FilePath').text=path
    ET.indent(t,space='  ');t.write(project,encoding='utf-8',xml_declaration=True)
print('Created finall-boom/game + local screen sources; all main/IAP targets enable screen game.')
