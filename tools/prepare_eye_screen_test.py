"""Build an isolated native-GD32 test around the existing screen renderer."""
from pathlib import Path
import shutil
import xml.etree.ElementTree as ET

root=Path(__file__).resolve().parents[1]
dest=root/'打包'/'两路奖励光眼屏幕随机测试_20261210'
dest.mkdir(parents=True,exist_ok=True)
for sub in ('Drivers','User'):
    shutil.copytree(root/'eye-input-test'/sub,dest/sub,dirs_exist_ok=True)
for name in ('scroll_motion.c','scroll_motion.h','抽奖画面_15图.HMI','抽奖画面_15图.tft'):
    shutil.copy2(root/'screen-test'/name,dest/name)

# Keep the proven ACK renderer, without any game/award integration or buttons.
lines=[]; stack=[]; enabled=True
for line in (root/'screen-test/frame_app.c').read_text(encoding='utf-8-sig').splitlines():
    directive=line.strip()
    if directive in ('#ifdef BOOM_SCREEN_GAME','#ifndef BOOM_SCREEN_GAME'):
        take=directive.startswith('#ifndef')
        stack.append((enabled,take));enabled=enabled and take
    elif directive=='#else':
        parent,take=stack[-1];enabled=parent and not take
    elif directive=='#endif':
        enabled=stack.pop()[0]
    elif enabled and not line.startswith('#include'):
        lines.append(line)
source='\n'.join(lines).split('\nvoid App_Init(void)')[0]
start=source.index('typedef struct {')
end=source.index('static ScrollMotion motion;')
source=source[:start]+source[end:]
source=source.replace('static uint32_t lastFrameAt;','')
(dest/'screen_renderer.inc').write_text('/* Derived from screen-test/frame_app.c; do not compile separately. */\n'+source+'\n',encoding='utf-8')
shutil.copy2(root/'tools/eye_screen_main.c',dest/'main.c')
t=ET.parse(root/'eye-input-test/eye_input_test.uvprojx')
target=t.find('./Targets/Target');target.find('TargetName').text='Eye_Screen_Random_Test'
c=target.find('TargetOption/TargetCommonOption');c.find('OutputName').text='eye_screen_random_test'
c.find('AfterMake/UserProg1Name').text=r'C:\Keil_v5\ARM\ARMCC\Bin\fromelf.exe --bin --output Output\eye_screen_random_test.bin Output\eye_screen_random_test.axf'
group=target.find('Groups/Group/Files')
f=ET.SubElement(group,'File')
ET.SubElement(f,'FileName').text='scroll_motion.c';ET.SubElement(f,'FileType').text='1';ET.SubElement(f,'FilePath').text='scroll_motion.c'
ET.indent(t,space='  ');t.write(dest/'eye_screen_random_test.uvprojx',encoding='utf-8',xml_declaration=True)
(dest/'Output').mkdir(exist_ok=True)
print(dest)
