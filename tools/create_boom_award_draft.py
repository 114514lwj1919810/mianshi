"""Create the owner-facing revised award rules for Boom Gamer."""

from docx import Document
from docx.enum.table import WD_CELL_VERTICAL_ALIGNMENT
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor


OUTPUT = r"E:\game-pro\GD32\boom-gamer\爆破玩家出奖方式老板意见确认版.docx"


def set_font(run, size=10.5, bold=False, color="202932"):
    run.font.name = "Microsoft YaHei"
    run._element.get_or_add_rPr().rFonts.set(qn("w:eastAsia"), "Microsoft YaHei")
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.color.rgb = RGBColor.from_string(color)


def add_para(doc, text, bold_prefix=None):
    p = doc.add_paragraph(style="Normal")
    if bold_prefix and text.startswith(bold_prefix):
        set_font(p.add_run(bold_prefix), bold=True)
        set_font(p.add_run(text[len(bold_prefix):]))
    else:
        set_font(p.add_run(text))
    return p


def add_heading(doc, text):
    p = doc.add_paragraph(style="Heading 1")
    set_font(p.add_run(text), 13, True, "000000")


def set_cell(cell, text, header=False):
    cell.text = ""
    cell.vertical_alignment = WD_CELL_VERTICAL_ALIGNMENT.CENTER
    p = cell.paragraphs[0]
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(0)
    p.paragraph_format.line_spacing = 1.15
    set_font(p.add_run(text), 9.4, header)
    props = cell._tc.get_or_add_tcPr()
    margins = OxmlElement("w:tcMar")
    for side, value in (("top", "90"), ("left", "110"), ("bottom", "90"), ("right", "110")):
        margin = OxmlElement(f"w:{side}")
        margin.set(qn("w:w"), value)
        margin.set(qn("w:type"), "dxa")
        margins.append(margin)
    props.append(margins)
    borders = OxmlElement("w:tcBorders")
    for side in ("top", "left", "bottom", "right"):
        edge = OxmlElement(f"w:{side}")
        edge.set(qn("w:val"), "single")
        edge.set(qn("w:color"), "D9E1E7")
        edge.set(qn("w:sz"), "4")
        borders.append(edge)
    props.append(borders)
    if header:
        shading = OxmlElement("w:shd")
        shading.set(qn("w:fill"), "E8F0F5")
        props.append(shading)


def add_table(doc, headers, rows, widths):
    table = doc.add_table(rows=1, cols=len(headers))
    table.autofit = False
    for idx, width in enumerate(widths):
        table.columns[idx].width = Cm(width)
    for idx, value in enumerate(headers):
        set_cell(table.rows[0].cells[idx], value, True)
    for row in rows:
        cells = table.add_row().cells
        for idx, value in enumerate(row):
            set_cell(cells[idx], value)
    return table


doc = Document()
section = doc.sections[0]
section.page_width, section.page_height = Cm(21), Cm(29.7)
section.top_margin, section.bottom_margin = Cm(1.9), Cm(1.8)
section.left_margin, section.right_margin = Cm(2.25), Cm(2.25)

normal = doc.styles["Normal"]
normal.font.name = "Microsoft YaHei"
normal.font.size = Pt(10.5)
normal.paragraph_format.space_after = Pt(6)
normal.paragraph_format.line_spacing = 1.18
for name in ("Title", "Heading 1"):
    style = doc.styles[name]
    style.font.name = "Microsoft YaHei"
    style.font.color.rgb = RGBColor(32, 41, 50)
    style.paragraph_format.keep_with_next = True
    style_ppr = style.element.get_or_add_pPr()
    style_border = style_ppr.find(qn("w:pBdr"))
    if style_border is not None:
        style_ppr.remove(style_border)
doc.styles["Title"].paragraph_format.space_after = Pt(5)
doc.styles["Heading 1"].paragraph_format.space_before = Pt(11)
doc.styles["Heading 1"].paragraph_format.space_after = Pt(5)

p = doc.add_paragraph(style="Title")
set_font(p.add_run("爆破玩家出奖方式"), 20, True, "000000")
title_ppr = p._p.get_or_add_pPr()
title_border = title_ppr.find(qn("w:pBdr"))
if title_border is not None:
    title_ppr.remove(title_border)
p = doc.add_paragraph(style="Subtitle")
set_font(p.add_run("老板意见确认版 参考 joker v1 的押分 中分和补奖思路"), 10, False, "000000")

add_para(doc, "本版按老板意见整理出奖顺序和奖池做法。九格全部点亮时，领取当前显示的彩金，并叠加本轮普通连线奖。球经过幸运口时，机器先记下转盘机会并让屏幕开始转动；等最终落点判定完成后，机器再决定奖项，屏幕只负责停在对应画面。")

add_heading(doc, "一  一颗球怎样完成出奖")
for n, text in enumerate([
    "投币先换成可玩的局数；按一次开始才消耗一局，并按本次实际消耗的币数记一笔押分。",
    "球经过任一幸运口，屏幕马上开始转动。每颗球最多触发一次；这时先不显示最终奖项。",
    "球最终落入 1 至 9 的一个位置，先判定主游戏。落入新位置就点亮对应人物并重新计算连线；重复落入已亮位置就判本轮失败，清空九宫格并把本轮当前连线奖清零。已经实际吐出的游戏币不追回。",
    "最终落点处理完，再确定幸运转盘结果，让屏幕停在指定画面。主游戏即使失败，已经触发的转盘仍然要抽奖。",
    "最终落点成功时，转盘可在补亮一格、增加游戏币、增加彩票、增加可玩局数和未中奖五类结果中选择。最终落点重复失败时，转盘不得选择补亮一格，只能从其余四类结果中选择，整个过程不再亮任何人物灯。",
], 1):
    add_para(doc, f"{n}. {text}")
add_para(doc, "补亮一格只从当前没有点亮的位置中选择，效果等同于该位置又进了一颗球。补亮后重新计算连线并补足新增的连线币奖；转盘允许直接补成第九格，九格全亮后领取当前彩金，并保留本轮普通连线奖。")

add_heading(doc, "二  押分 中分和奖池怎样记")
add_table(doc, ["项目", "修订后的记法"], [
    ("押分", "按开始时才记录本次实际投入的币数。只投币而未开始，不作为已玩的押分。"),
    ("连线币奖", "1 至 6 线的总奖额分别为 5、10、15、35、70、100 币。每次连线增加时，只吐新总额与本轮已经吐出金额的差额。例如从 2 线变成 3 线，再吐 5 币。"),
    ("确定中奖", "转盘结果确定后，把补灯、游戏币、彩票或可玩局数记录一次并执行。设备实际吐币或出票时只核对数量，不再重复记中奖。彩票和赠送局数按确定的换算比例计入总返奖价值。"),
    ("彩金", "九格全部点亮时领取当时显示的彩金。此前已经吐出的普通连线币奖继续保留，再追加彩金；大奖准备金和彩金分开记录，避免同一笔钱重复扣除。"),
], [3.1, 13.4])
add_para(doc, "参考 joker v1 的做法，机器用累计押分、设定返奖比例、已经确认的中奖和大奖准备金计算当前还能安排多少普通奖。以前中奖较多时，新押分先补回差额，再按较低比例安排小奖。具体比例和金额不直接照搬参考机，由本机参数单独确定。")

add_heading(doc, "三  幸运转盘的结果画面")
add_table(doc, ["画面", "机器执行方式", "玩家看到什么"], [
    ("补亮一格", "仅在最终落点成功时，从当前未亮人物中选一个并点亮对应灯。这个位置按真实进球处理，重新计算连线并补足新增币奖；允许补成第九格并触发彩金。", "屏幕停在具体人物图片，下面同一人物灯同时点亮。"),
    ("中彩票", "按画面显示的张数直接出票并记录中奖。主游戏失败不取消这笔奖。", "屏幕停在对应彩票数量的画面。"),
    ("中游戏币", "按画面显示的数量直接吐币并记录中奖。主游戏失败不取消这笔奖。", "屏幕停在对应游戏币数量的画面。"),
    ("增加可玩局数", "按画面显示的数量增加可按开始的局数并记录中奖。主游戏失败不取消这笔奖。", "屏幕停在对应增加局数的画面。"),
    ("没中奖", "本次转盘不增加灯、游戏币、彩票或可玩局数。", "停在没中奖画面。"),
], [3.2, 7.0, 6.3])
add_para(doc, "补亮一格可准备九个人物画面；游戏币、彩票和可玩局数可准备多个数值画面。控制板在最终落点处理后确定结果，再通知屏幕停在哪个画面。若最终落点重复失败，控制板必须排除九个人物画面，保证本球不再亮灯。屏幕只显示结果，动画重播不能重复出奖。")

add_heading(doc, "四  小奖 大奖和补奖怎么选")
add_para(doc, "普通小奖从当前普通奖额度中选择，包括少量游戏币、少量彩票、少量可玩局数，以及在最终落点成功时补一个人物形成的较低档连线。机器先算实际要增加多少奖，额度足够才把该结果放入本次候选；没有合适结果时显示没中奖。")
add_para(doc, "参照 joker v1，可在经营情况较好时从普通奖额度中逐步留出一笔大奖准备金。准备金达到设定门槛，并且补人物后能形成较高档连线，才尝试安排大奖补灯。补灯后达到 4 至 6 线可作为初步的大奖候选，门槛、留存速度和出现机会后续设置。")
add_para(doc, "真实落球自然形成的高连线仍按固定规则直接吐币，不要求大奖准备金达到门槛。最终落点成功时，转盘补灯与真实进球相同，可以直接补成第九格；九格全亮时，在保留本轮普通连线币奖的基础上再发彩金。最终落点重复失败时，转盘补灯不进入候选。")

add_heading(doc, "五  两个例子")
add_para(doc, "例一  当前已经形成 2 线，本轮累计吐出 10 币。转盘停在一个未亮人物，下面对应灯立即点亮，总线数变成 3 线。本轮总奖额是 15 币，因此再吐 5 币。")
add_para(doc, "例二  球经过幸运口后屏幕开始转动，最终却重复落到已亮人物，本轮失败，九宫格清空，本轮当前连线奖清零。机器仍然抽取转盘结果，但本球排除补亮一格，不再出现任何人物亮灯。转盘可停在游戏币、彩票、增加可玩局数或未中奖；中奖时按画面直接执行。")

add_heading(doc, "六  定稿前需要拍板")
for n, text in enumerate([
    "普通返奖比例、超出额度后的较低比例；大奖准备金每押多少币留多少、达到多少才尝试高档补奖。",
    "转盘每档游戏币、彩票和可玩局数的数量、各结果出现的机会，以及彩票和赠送局数折算为多少游戏币价值。",
    "人物奖在不同亮灯数量下的出现机会，以及补成第九格时如何同时核对大奖准备金和彩金池。",
    "出币或出票过程中断电、缺币、缺票或卡住时，重新开机后怎样继续完成剩余奖励。",
    "最终落点失败后，游戏币、彩票、可玩局数和未中奖四类结果各自采用什么出现机会。",
], 1):
    add_para(doc, f"{n}. {text}")

doc.save(OUTPUT)
print(OUTPUT)
