from pathlib import Path
import shutil
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
dest = root / 'display-lamp-test'
for sub in ['Drivers', 'User']:
    shutil.copytree(root / 'eye-input-test' / sub, dest / sub, dirs_exist_ok=True)
t = ET.parse(root / 'eye-input-test/eye_input_test.uvprojx')
target = t.find('./Targets/Target')
target.find('TargetName').text = 'Display_Lamp_Test'
c = target.find('TargetOption/TargetCommonOption')
c.find('OutputName').text = 'display_lamp_test'
c.find('AfterMake/UserProg1Name').text = r'C:\Keil_v5\ARM\ARMCC\Bin\fromelf.exe --bin --output Output\display_lamp_test.bin Output\display_lamp_test.axf'
ET.indent(t, space='  ')
t.write(dest / 'display_lamp_test.uvprojx', encoding='utf-8', xml_declaration=True)
(dest / 'Output').mkdir(exist_ok=True)
print(dest / 'display_lamp_test.uvprojx')
