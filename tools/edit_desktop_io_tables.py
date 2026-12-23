from pathlib import Path
from docx import Document
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Pt
import shutil

root=Path(__file__).resolve().parents[1]
src=Path(r'C:\Users\TwT\Desktop\爆破玩家硬件接口说明书.docx')
work=root/'tmp/hardware-manual/io-edit';work.mkdir(parents=True,exist_ok=True)
shutil.copy2(src,work/'修改前.docx')
d=Document(src)
old=d.tables[0]
def make_table(headers,rows):
    t=d.add_table(rows=1,cols=4);t.autofit=False
    from docx.shared import Inches
    widths=[.7,2.55,.7,2.55]
    for i,w in enumerate(widths):t.columns[i].width=Inches(w)
    for n,values in enumerate([headers]+rows):
        row=t.rows[0] if n==0 else t.add_row()
        pr=row._tr.get_or_add_trPr();pr.append(OxmlElement('w:cantSplit'))
        if n==0:pr.append(OxmlElement('w:tblHeader'))
        for i,v in enumerate(values):
            c=row.cells[i];c.width=Inches(widths[i]);c.text=v
            for p in c.paragraphs:
                p.paragraph_format.space_before=Pt(0);p.paragraph_format.space_after=Pt(0);p.paragraph_format.line_spacing=1.0
                for r in p.runs:r.font.size=Pt(11);r.bold=n==0
            pr=c._tc.get_or_add_tcPr();b=OxmlElement('w:tcBorders')
            for side in ('top','left','bottom','right'):
                e=OxmlElement('w:'+side);e.set(qn('w:val'),'single');e.set(qn('w:sz'),'4');e.set(qn('w:color'),'D9D9D9');b.append(e)
            pr.append(b)
            if n==0:
                s=OxmlElement('w:shd');s.set(qn('w:fill'),'EAEAEA');pr.append(s)
    return t
inputs=['兑换／退奖按键','出票按键','开始按键','投币信号','设置键','查账键','上键','下键','左键','右键',
 '内置硬币机构计数光眼','奖励吐币计数光眼','彩票器OUT计数信号','防摇开关','幸运光眼A（D1）','幸运光眼B（D2）',
 '清场电磁铁检测光眼']+['通道%d落球光眼'%i for i in range(1,10)]
rows=[]
for i in range(0,26,2):rows.append(('IN%d'%(i+1),inputs[i],'IN%d'%(i+2),inputs[i+1]))
rows.append(('5V','5V电源','IN28','清零键'));rows.append(('GND','电源地','GND','电源地'))
outputs=[('H1','投币计数器'),('H2','出票计数器'),('H3','出币计数器'),('H4','刮币电机控制'),
 ('H5','吐内置硬币机构控制'),('H6','奖励吐币机构控制'),('H7','彩票器IN／出卡控制'),
 ('H8','兑换按键灯'),('H9','出票按键灯'),('H10','开始按键灯'),('H11','抽奖指示灯'),('H13','送灯指示灯'),
 ('H15','下方长光眼灯板C'),('H16','下方长光眼灯板L'),('H17','下方长光眼灯板DI'),
 ('H18','上方数码板C'),('H19','上方数码板L'),('H20','上方数码板DI'),('A2','清场电磁铁')]
outrows=[]
for i in range(0,len(outputs),2):outrows.append((*outputs[i],*(outputs[i+1] if i+1<len(outputs) else ('',''))))
inp=make_table(['输入','功能','输入','功能'],rows)
out=make_table(['输出','功能','输出','功能'],outrows)
old._tbl.addprevious(inp._tbl);old._tbl.addprevious(out._tbl);old._tbl.getparent().remove(old._tbl)
# Terminology follows the original joker mechanism; no software behavior changes.
for p in d.paragraphs:
    if p.text=='一、主板用到的输入和输出':
        p.runs[0].text='一、主板输入与输出接口'
        for r in p.runs[1:]:r.text=''
    if p.text=='屏幕接12V。RX接TX、TX接RX':
        # The screen table already gives all three connections. Avoid an
        # orphaned repeated sentence immediately before the existing break.
        p._p.getparent().remove(p._p)
for t in d.tables:
    for row in t.rows:
        for c in row.cells:
            for p in c.paragraphs:
                if '发球' in p.text:
                    for r in p.runs:r.text=r.text.replace('发球','吐内置硬币')
alltext='\n'.join(p.text for p in d.paragraphs)+'\n'+'\n'.join(c.text for t in d.tables for r in t.rows for c in r.cells)
assert '反转' not in alltext and '正转' not in alltext and '分开接' not in alltext
dest=work/'接口表修订.docx';d.save(dest);print(dest)
