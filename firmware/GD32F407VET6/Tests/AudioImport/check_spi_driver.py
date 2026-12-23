"""Reuse the proven mix-test SPI/NOR model against this board's actual driver."""
import ast
from pathlib import Path
import subprocess
import tempfile

app = Path(__file__).resolve().parents[2]
reference = app.parents[1] / 'PT8211Flash混音工程/PT8211Flash混音工程/tests/check_w25q128.py'
tree = ast.parse(reference.read_text(encoding='utf-8-sig'))
values = {}
for node in tree.body:
    if isinstance(node, ast.Assign):
        for target in node.targets:
            if isinstance(target, ast.Name) and target.id in ('stub', 'harness'):
                values[target.id] = ast.literal_eval(node.value)
stub = values['stub'].replace('#define GPIO_PIN_4 16', '#define GPIO_PIN_3 8\n#define GPIO_PIN_4 16')
harness = values['harness'].replace('#include "DRIVER_SOURCE"', 'void audioStoreService(void) {}\n#include "DRIVER_SOURCE"')
harness = harness.replace('DRIVER_SOURCE', (app / 'Bsp/w25q128.c').as_posix())
with tempfile.TemporaryDirectory(prefix='animal-nor-spi-') as temporary:
    folder = Path(temporary)
    (folder / 'gd32f4xx.h').write_text(stub, encoding='utf-8')
    source = folder / 'check.c'
    source.write_text(harness, encoding='utf-8')
    binary = folder / 'check.exe'
    subprocess.run(['cl.exe', '/nologo', '/std:c11', '/O2', '/utf-8', '/I', str(folder),
                    '/I', str(app / 'Bsp'), '/I', str(app / 'Core'), '/I', str(app / 'Service'),
                    str(source), '/Fo' + str(folder / 'check.obj'), '/Fe' + str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
