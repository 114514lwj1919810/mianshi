from docx import Document
from docx.enum.table import WD_CELL_VERTICAL_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor


OUTPUT = r"E:\game-pro\GD32\boom-gamer\爆破玩家开发流程-修订版.docx"


def font(run, size=10.5, bold=False):
    run.font.name = "Microsoft YaHei"
    run._element.get_or_add_rPr().rFonts.set(qn("w:eastAsia"), "Microsoft YaHei")
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.color.rgb = RGBColor(0, 0, 0)


def shade(cell, fill):
    tcPr = cell._tc.get_or_add_tcPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:fill"), fill)
    tcPr.append(shd)


def border(cell):
    tcPr = cell._tc.get_or_add_tcPr()
    b = OxmlElement("w:tcBorders")
    for side in ("top", "left", "bottom", "right"):
        e = OxmlElement(f"w:{side}")
        e.set(qn("w:val"), "single")
        e.set(qn("w:color"), "D9D9D9")
        e.set(qn("w:sz"), "5")
        b.append(e)
    tcPr.append(b)


def cell_text(cell, value, header=False):
    cell.text = ""
    cell.vertical_alignment = WD_CELL_VERTICAL_ALIGNMENT.CENTER
    p = cell.paragraphs[0]
    p.paragraph_format.space_after = Pt(0)
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.line_spacing = 1.17
    r = p.add_run(value)
    font(r, 9.4, header)
    border(cell)
    if header:
        shade(cell, "E7EEF4")


def para(doc, text="", bold_prefix=None):
    p = doc.add_paragraph(style="Normal")
    if bold_prefix and text.startswith(bold_prefix):
        font(p.add_run(bold_prefix), 10.5, True)
        font(p.add_run(text[len(bold_prefix):]), 10.5)
    else:
        font(p.add_run(text), 10.5)
    return p


def heading(doc, text):
    p = doc.add_paragraph(style="Heading 1")
    font(p.add_run(text), 13, True)


doc = Document()
sec = doc.sections[0]
sec.page_height, sec.page_width = Cm(29.7), Cm(21.0)
sec.top_margin = Cm(2.1)
sec.bottom_margin = Cm(1.9)
sec.left_margin = Cm(2.35)
sec.right_margin = Cm(2.35)

normal = doc.styles["Normal"]
normal.font.name = "Microsoft YaHei"
normal.font.size = Pt(10.5)
normal.paragraph_format.space_after = Pt(7)
normal.paragraph_format.line_spacing = 1.22

for name in ("Title", "Heading 1"):
    s = doc.styles[name]
    s.font.name = "Microsoft YaHei"
    s.font.color.rgb = RGBColor(0, 0, 0)
    s.paragraph_format.keep_with_next = True
doc.styles["Title"].font.size = Pt(21)
doc.styles["Title"].paragraph_format.space_after = Pt(13)
doc.styles["Heading 1"].paragraph_format.space_before = Pt(13)
doc.styles["Heading 1"].paragraph_format.space_after = Pt(7)

p = doc.add_paragraph(style="Title")
font(p.add_run("爆破玩家开发流程"), 21, True)

para(doc, "这份文档说明新游戏要做成什么样，以及从现有样机到整机可用的工作顺序。九宫格和原有吐币功能已有基础；幸运转盘的奖励种类已确定，具体奖额还没有确定，屏幕也尚未接入。开发将先把游戏规则做稳，再接屏幕动画。")

heading(doc, "玩家怎样玩")
for n, t in enumerate([
    "玩家投币，机器按现有设置增加可玩的局数；不固定为一币五局。",
    "按一次开始键，机器放出一颗球，并扣除一次游戏机会。",
    "球途中若经过两个幸运口中的一个，当场抽一次转盘奖；之后继续下落，最终进入九个落球口中的一个。也可能不经过幸运口。",
    "最终落球口点亮九宫格对应的一张自定义图片。横、竖、斜组成完整一线，就增加本轮可领取的奖励。",
    "玩家按退奖按钮领取连线奖励。若球重复落入已经点亮的位置，本轮失败，未领取的本轮连线奖励清零；已抽中的转盘奖不取消，剩余游戏机会保留。",
], 1):
    para(doc, f"{n}. {t}")

heading(doc, "主游戏奖励")
table = doc.add_table(rows=1, cols=2)
table.autofit = False
table.columns[0].width = Cm(4.2)
table.columns[1].width = Cm(11.9)
cell_text(table.rows[0].cells[0], "点亮结果", True)
cell_text(table.rows[0].cells[1], "本轮可领取奖励", True)
for i, (a, b) in enumerate([
    ("1、2、3 条线", "依次为 5、10、15 个游戏币"),
    ("4、5、6 条线", "依次为 35、70、100 个游戏币"),
    ("九格全部点亮", "领取当前显示的彩金，不再叠加普通连线奖"),
]):
    row = table.add_row()
    cell_text(row.cells[0], a)
    cell_text(row.cells[1], b)
    if i % 2:
        for c in row.cells:
            shade(c, "F7FAFC")
para(doc, "连线奖励按当前总线数更新。例如从一线变成两线，奖励由 5 币变成 10 币，不把两次奖励相加。九张图片由项目方提供；图片题材不使用参考机的西游人物。")

heading(doc, "幸运转盘怎样加入游戏")
para(doc, "球经过任一幸运口时，机器立即抽一次转盘奖，不等球落入九宫格。随后球继续下落，由最终落球口决定对应图片是否点亮。转盘和落球是两件独立的事：即使最终重复落到已亮的位置、本轮游戏失败，已抽中的转盘奖仍然有效。一颗球最多抽一次转盘奖。")
para(doc, "转盘计划有五类结果：补亮一格、增加游戏币、增加彩票、增加可玩局数、未中奖。中奖结果由机器在经过幸运口时决定，屏幕以后只负责显示转动过程并停在对应画面。若抽中补亮一格，当场点亮并重新计算连线；如果因此九格全亮，就进入彩金领取流程。")

heading(doc, "开发按什么顺序进行")
steps = [
    ("第一步  确认奖项", "确定九张图片、转盘每类奖励的数量和出现机会，以及游戏币和彩票何时发出。完成后形成一份固定规则表。"),
    ("第二步  完成主机游戏", "保留现有投币换局数和连线币奖；球经过幸运口就立即抽奖，之后独立判断最终落点。让补灯、加局数、吐币和出票都能正确改变机器状态。"),
    ("第三步  做整机试验", "反复测试幸运口先抽奖、随后重复落点失败，以及断电再开、九格全亮、实际吐币和出票数量，确认没有漏奖或重复出奖。"),
    ("第四步  接入屏幕", "制作转动动画和各中奖停留画面。机器先选好结果，再通知屏幕播放并停在指定画面；屏幕不决定实际奖励。"),
    ("第五步  最终验收", "按真实玩家操作连续试玩，核对显示、灯光、局数、彩金以及吐出的币和彩票，然后再准备批量使用。"),
]
for name, detail in steps:
    para(doc, name + "。" + detail, bold_prefix=name)

heading(doc, "目前需要确定的内容")
para(doc, "1. 转盘的具体奖额：补几格、吐多少游戏币、出多少张彩票、加多少局，以及各奖项出现的机会。目前只确定了奖励种类，尚未启用转盘实际出奖。")
para(doc, "2. 币奖和彩票是转盘停下后立即发出，还是统一等玩家按退奖按钮领取。")
para(doc, "3. 九张正式图片及转盘画面。会员卡属于参考玩法，当前方案只确定投币；如需会员卡，应作为新增需求单独安排。")

doc.save(OUTPUT)
print(OUTPUT)
