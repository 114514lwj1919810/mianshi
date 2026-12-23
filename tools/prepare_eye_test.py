"""Generate a self-contained minimal Keil target from local MCU dependencies."""
from pathlib import Path
import shutil
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[1]
DEST=ROOT/'eye-input-test'
native=['rcu','gpio','usart','misc','fwdgt','syscfg','exti']
for sub in ['Drivers/CMSIS','Drivers/GD32F4xx_standard_peripheral/Include']:
    shutil.copytree(ROOT/'v1'/sub,DEST/sub,dirs_exist_ok=True)
(DEST/'User').mkdir(exist_ok=True)
shutil.copy2(ROOT/'v1/User/gd32f4xx_libopt.h',DEST/'User/gd32f4xx_libopt.h')
sources=['main.c']
for name in native:
    sub=f'Drivers/GD32F4xx_standard_peripheral/Source/gd32f4xx_{name}.c'
    (DEST/sub).parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(ROOT/'v1'/sub,DEST/sub);sources.append(sub)
sources += ['Drivers/CMSIS/GD/GD32F4xx/Source/system_gd32f4xx.c',
            'Drivers/CMSIS/GD/GD32F4xx/Source/ARM/startup_gd32f407_427.s']
t=ET.parse(ROOT/'v1/Projects/MDK-ARM/boom_gd32f407.uvprojx')
target=t.find('./Targets/Target');target.find('TargetName').text='Eye_Input_Test'
common=target.find('TargetOption/TargetCommonOption')
for name,value in [('OutputDirectory','Output\\'),('OutputName','eye_input_test'),('ListingPath','Output\\')]:
    common.find(name).text=value
common.find('AfterMake/UserProg1Name').text=r'C:\Keil_v5\ARM\ARMCC\Bin\fromelf.exe --bin --output Output\eye_input_test.bin Output\eye_input_test.axf'
controls=target.find('TargetOption/TargetArmAds/Cads/VariousControls')
controls.find('Define').text='USE_STDPERIPH_DRIVER,GD32F407'
controls.find('IncludePath').text=';'.join(['User','Drivers/CMSIS','Drivers/CMSIS/GD/GD32F4xx/Include','Drivers/GD32F4xx_standard_peripheral/Include'])
groups=target.find('Groups');groups.clear();group=ET.SubElement(groups,'Group')
ET.SubElement(group,'GroupName').text='Minimal input and UART'
files=ET.SubElement(group,'Files')
for src in sources:
    f=ET.SubElement(files,'File');ET.SubElement(f,'FileName').text=Path(src).name
    ET.SubElement(f,'FileType').text='2' if src.endswith('.s') else '1'
    ET.SubElement(f,'FilePath').text=src.replace('/','\\')
ET.indent(t,space='  ');t.write(DEST/'eye_input_test.uvprojx',encoding='utf-8',xml_declaration=True)
(DEST/'Output').mkdir(exist_ok=True)
print('Generated independent project with',len(sources),'build units')
