from pathlib import Path
from docx import Document
from docx.shared import Inches, Pt, RGBColor
from docx.oxml import OxmlElement
from docx.oxml.ns import qn

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'finall-boom'/'爆破玩家硬件接口说明书.docx'
doc=Document();sec=doc.sections[0]
sec.page_width=Inches(8.5);sec.page_height=Inches(11)
sec.top_margin=sec.bottom_margin=sec.left_margin=sec.right_margin=Inches(1)
for name,size in [('Normal',12),('Title',18),('Heading 1',14)]:
    st=doc.styles[name];st.font.name='Times New Roman';st.font.size=Pt(size)
    st.font.color.rgb=RGBColor(0,0,0)
    fonts=st.element.get_or_add_rPr().get_or_add_rFonts()
    fonts.set(qn('w:eastAsia'),'宋体');fonts.set(qn('w:ascii'),'Times New Roman');fonts.set(qn('w:hAnsi'),'Times New Roman')
    for attr in ('asciiTheme','hAnsiTheme','eastAsiaTheme','cstheme'):
        fonts.attrib.pop(qn('w:'+attr),None)
    st.paragraph_format.space_after=Pt(4)
    st.paragraph_format.line_spacing=1.05
    if name=='Heading 1':st.paragraph_format.space_before=Pt(8)
for border in doc.styles['Title'].element.xpath('./w:pPr/w:pBdr/w:bottom'):border.set(qn('w:val'),'nil')

def p(text):doc.add_paragraph(text)
def h(text):doc.add_heading(text,1)
def table(headers,rows,widths):
    t=doc.add_table(rows=1,cols=len(headers));t.autofit=False
    for i,w in enumerate(widths):t.columns[i].width=Inches(w)
    for n,values in enumerate([headers]+rows):
        row=t.rows[0] if n==0 else t.add_row()
        pr=row._tr.get_or_add_trPr();pr.append(OxmlElement('w:cantSplit'))
        if n==0:pr.append(OxmlElement('w:tblHeader'))
        for i,value in enumerate(values):
            c=row.cells[i];c.width=Inches(widths[i]);c.text=value
            for para in c.paragraphs:
                para.paragraph_format.space_after=Pt(0);para.paragraph_format.space_before=Pt(0)
                para.paragraph_format.line_spacing=1.0
                for run in para.runs:run.font.size=Pt(11);run.bold=n==0
            cp=c._tc.get_or_add_tcPr();b=OxmlElement('w:tcBorders')
            for side in ('top','left','bottom','right'):
                el=OxmlElement('w:'+side);el.set(qn('w:val'),'single');el.set(qn('w:sz'),'4');el.set(qn('w:color'),'D9D9D9');b.append(el)
            cp.append(b);mar=OxmlElement('w:tcMar')
            for side in ('top','left','bottom','right'):
                el=OxmlElement('w:'+side);el.set(qn('w:w'),'40');el.set(qn('w:type'),'dxa');mar.append(el)
            cp.append(mar)
            if n==0:
                shade=OxmlElement('w:shd');shade.set(qn('w:fill'),'EAEAEA');cp.append(shade)

doc.add_paragraph('爆破玩家硬件接口说明书',style='Title')
p('适用：finall-boom最终新板版。接线时先断电，按端子标记接线，所有GND接在一起。')
h('一、主板用到的输入和输出')
inputs=[('IN1','兑换／退奖键'),('IN2','出票键'),('IN3','开始键'),('IN4','投币信号'),
        ('IN5、IN6','设置键、查账键'),('IN7、IN8','上键、下键'),('IN9、IN10','左键、右键'),
        ('IN11','发球机构计数光眼'),('IN12','吐币计数光眼'),('IN13','出票计数光眼'),
        ('IN14','防摇开关'),('IN15、IN16','两个幸运光眼'),('IN17','清场电磁铁检测'),
        ('IN18～IN26','下方1～9落球光眼'),('IN28','清零键')]
outputs=[('H1～H3','投币／出票／出币计数器'),('H4','刮币电机'),('H5、H12','发球机构正转、反转'),
         ('H6、H14','吐币机构正转、反转'),('H7','出票／出卡机构'),('H8、H9','兑换键灯、出票键灯'),
         ('H10、H11','开始键灯、抽奖指示灯'),('H13','送灯指示灯'),('H15～H17','下方长光眼板灯控制'),
         ('H18～H20','上方数码板＋人物灯板'),('A2','清场电磁铁')]
rows=[]
for i in range(max(len(inputs),len(outputs))):
    rows.append((*inputs[i],*(outputs[i] if i<len(outputs) else ('',''))))
table(['主板输入','用途','主板输出','用途'],rows,[.85,2.1,.9,2.65])
p('按键一端接对应IN，另一端接GND。IN18～IN26按顺序接长板I1～I9，不能改接IN1～IN9。')
h('二、屏幕连接')
table(['主板／电源','屏幕'],[('12V正极','电源正极 VCC'),('GND','电源负极 GND'),
      ('串口1 TX1','RX'),('串口1 RX1','TX')],[3.25,3.25])
p('屏幕接12V。RX接TX、TX接RX；串口跳线选主板MCU方向。屏幕运行波特率512000，8N1。')

doc.add_page_break()
h('三、两个单独幸运光眼的连接')
p('这两块单钩光眼板用5V供电。四针座CN3：1脚5V、2脚GND、3脚D1（本板信号）、4脚D2（转接信号）。')
table(['光眼板端子','第一块光眼','第二块光眼'],[
    ('CN3-1：5V','接5V正极','接5V正极'),('CN3-2：GND','接GND','接GND'),
    ('CN3-3：D1','接主板IN15','接主板IN16'),('CN3-4：D2','留空','留空')],[2.4,2.05,2.05])
p('若用两块串接的线束：第一块三针座CN1的3脚5V、2脚GND、1脚D2，依次接第二块CN3的1脚5V、2脚GND、3脚D1。第一块CN3的D1接IN15、D2接IN16，5V和GND接电源。两路信号仍分别回主板。')
h('四、下方长光眼灯板')
p('长板从左到右1～9：I1→IN18、I2→IN19，依次到I9→IN26。光眼排座标注的12V、GND接同一电源。')
table(['主板／电源','长板五针输入座U1'],[
    ('H15、H16、H17','分别接4脚C、3脚L、1脚DI'),('12V正极、GND','分别接5脚VCC、2脚GND')],[3.25,3.25])
p('长板DO留空。这条灯控制线与上方数码板分开。')
h('五、上方数码板与人物跑灯板')
p('接板顺序：主板 → 九位数码板 → 3×3人物跑灯板。')
table(['从哪里接出','接到哪里'],[
    ('主板H18','数码板C，同时接人物灯板C'),('主板H19','数码板L，同时接人物灯板L'),
    ('主板H20','数码板DI'),('数码板DO','人物灯板DI'),
    ('12V正极、GND','两块板各自的VCC／12V、GND')],[2.2,4.3])
p('C、L两块板共用；DI经过前板DO往后接，不能把两块DI并在H20。末端人物灯板DO留空。')
p('数码板五针CN2、人物灯板五针U1均为：1脚DI、2脚GND、3脚L、4脚C、5脚电源。数码板六针CN1：1脚12V、2脚C、3脚L、4脚GND、5脚DI、6脚DO。脚号以PCB的1脚标记为准。')
p('数码板：上排123位显示大奖池，中排456位显示局数，下排789位显示当前得奖值。人物灯按123／456／789排列，下方哪个落球光眼触发，上方对应位置就亮。')

footer=sec.footer.paragraphs[0]
footer.alignment=2
field=OxmlElement('w:fldSimple');field.set(qn('w:instr'),'PAGE');footer._p.append(field)
OUT.parent.mkdir(exist_ok=True);doc.save(OUT);print(OUT)
