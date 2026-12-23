from pathlib import Path
from docx import Document
import shutil

root=Path(__file__).resolve().parents[1]
source=Path(r'C:\Users\TwT\Desktop\爆破玩家硬件接口说明书.docx')
work=root/'tmp/hardware-manual/desktop-edit';work.mkdir(parents=True,exist_ok=True)
shutil.copy2(source,work/'原桌面版本.docx')
d=Document(source)
def replace_text(paragraph,text):
    # Keep paragraph and first-run formatting, including the original style.
    if paragraph.runs:
        paragraph.runs[0].text=text
        for run in paragraph.runs[1:]:run.text=''
    else:paragraph.add_run(text)
def cell_text(cell,text):
    replace_text(cell.paragraphs[0],text)
    for p in list(cell.paragraphs)[1:]:p._p.getparent().remove(p._p)
replace_text(d.paragraphs[6],'三、两个幸运光眼的D1/D2串接')
replace_text(d.paragraphs[8],'两块光眼按D1/D2串接：第一块三针座CN1的3脚5V、2脚GND、1脚D2，依次接第二块CN3的1脚5V、2脚GND、3脚D1。第一块CN3的D1接主板IN15、D2接主板IN16，5V和GND接电源。两路信号仍分别回主板。')
values=[['光眼板端子','第一块光眼A','第二块光眼B'],
 ['CN3-1：5V','接5V正极','接A的CN1-3脚5V'],
 ['CN3-2：GND','接主板及电源GND','接A的CN1-2脚GND'],
 ['CN3-3：D1','接主板IN15','接A的CN1-1脚D2'],
 ['CN3-4：D2','接主板IN16','留空']]
for row,values_row in zip(d.tables[2].rows,values):
    for cell,text in zip(row.cells,values_row):cell_text(cell,text)
t=d.tables[5]
removed=0
for row in list(t.rows):
    if '分开接' in ' '.join(c.text for c in row.cells):
        t._tbl.remove(row._tr);removed+=1
assert removed==1
for row in t.rows:
    for cell in row.cells:
        for p in cell.paragraphs:
            if '单独幸运' in p.text:replace_text(p,p.text.replace('单独幸运','幸运'))
text='\n'.join(p.text for p in d.paragraphs)+'\n'+'\n'.join(c.text for t in d.tables for r in t.rows for c in r.cells)
assert '分开接' not in text and '二选一' not in text
output=work/'桌面修订.docx';d.save(output);print(output)
