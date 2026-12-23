"""One-table wiring reference for every connector of the supplied outer boards."""
from pathlib import Path
import shutil

ROOT=Path(__file__).resolve().parents[1]
old=ROOT/'finall-boom/爆破玩家硬件接口说明书.docx'
backup=ROOT/'finall-boom/爆破玩家硬件接口说明书_简版.docx'
if old.exists() and not backup.exists():shutil.copy2(old,backup)
prefix=(ROOT/'tools/create_hardware_manual.py').read_text(encoding='utf-8').split("doc.add_paragraph('爆破玩家硬件接口说明书',style='Title')")[0]
exec(compile(prefix,str(ROOT/'tools/create_hardware_manual.py'),'exec'))
doc.add_paragraph('爆破玩家外接板接口对照表',style='Title')
p('按当前新板接线。插座脚号以PCB的1脚标记为准，不按照片左右或线色判断。断电接线，各板GND与主板共地。屏幕和灯板接12V；两块单钩光眼板接5V。')
rows=[
('屏幕','电源及串口接口\n按端子标记接',
 'VCC／电源正极\nGND／电源负极\nRX\nTX',
 '12V正极\n主板及电源GND\n主板串口1 TX1\n主板串口1 RX1',
 'RX接TX、TX接RX。\n运行512000，8N1。\n跳线选MCU方向。\n未提供屏幕插座脚号，按屏幕端子标记接。'),
('九位数码板','CN2\n五针输入座',
 '1脚 DI\n2脚 GND\n3脚 L\n4脚 C\n5脚 12V',
 '主板H20\n主板及电源GND\n主板H19\n主板H18\n12V正极',
 '主板接这个五针座。\n上排1～3位：大奖池；\n中排4～6位：局数；\n下排7～9位：得奖值。'),
('九位数码板','CN1\n六针级联座',
 '1脚 12V\n2脚 C\n3脚 L\n4脚 GND\n5脚 DI\n6脚 DO',
 '人物灯板U1的5脚VCC\n人物灯板U1的4脚C\n人物灯板U1的3脚L\n人物灯板U1的2脚GND\n留空，不接后板\n人物灯板U1的1脚DI',
 '用于连接上方3×3人物灯板。\n此处用6脚DO输出数据，不能用5脚DI代替。'),
('上方3×3\n人物跑灯板','U1\n五针输入座',
 '1脚 DI\n2脚 GND\n3脚 L\n4脚 C\n5脚 VCC',
 '数码板CN1的6脚DO\n数码板CN1的4脚GND\n数码板CN1的3脚L\n数码板CN1的2脚C\n数码板CN1的1脚12V',
 '与上一行是同一条线束，两端对照。\n灯位置：\n1 2 3\n4 5 6\n7 8 9'),
('上方3×3\n人物跑灯板','CN1\n六针级联座',
 '1脚 VCC\n2脚 C\n3脚 L\n4脚 GND\n5脚 DI\n6脚 DO',
 '留空\n留空\n留空\n留空\n留空\n留空',
 '当前为上方显示链末端，整个插座不接。\n1～5脚分别与本板同名信号相通；6脚是继续接下一块板的DO。'),
('下方长光眼\n灯板','U1\n五针灯输入座',
 '1脚 DI\n2脚 GND\n3脚 L\n4脚 C\n5脚 VCC',
 '主板H17\n主板及电源GND\n主板H16\n主板H15\n12V正极',
 '这条灯控制线独立接主板。\n不接在上方数码板或人物灯板后面。'),
('下方长光眼\n灯板','CN1\n六针级联座',
 '1脚 VCC\n2脚 C\n3脚 L\n4脚 GND\n5脚 DI\n6脚 DO',
 '留空\n留空\n留空\n留空\n留空\n留空',
 '当前不接后续灯板，整个插座不接。\n1～5脚与本板同名信号相通；6脚DO留空。'),
('下方长光眼\n灯板','十一针\n光眼信号排座',
 '1脚 12V\n2脚 I1\n3脚 I2\n4脚 I3\n5脚 I4\n6脚 I5\n7脚 I6\n8脚 I7\n9脚 I8\n10脚 I9\n11脚 GND',
 '12V正极\n主板IN18\n主板IN19\n主板IN20\n主板IN21\n主板IN22\n主板IN23\n主板IN24\n主板IN25\n主板IN26\n主板及电源GND',
 '按附件PCB方焊盘12V端起数；同时核对实物标记。\n从左到右光眼1～9分别对应I1～I9。\n此排座编号未从附件确认，按“光眼信号排座”识别。'),
('单独幸运\n光眼A','CN3\n四针座\n回主板',
 '1脚 5V\n2脚 GND\n3脚 D1（本板）\n4脚 D2（转接）',
 '5V正极\n主板及电源GND\n主板IN15\n主板IN16',
 '以下四行按“两块串接”方式连接。\nA本板信号走D1；B信号经A的D2回主板。\n两路信号不能并在一起。'),
('单独幸运\n光眼A','CN1\n三针转接座',
 '1脚 D2\n2脚 GND\n3脚 5V',
 '光眼B的CN3-3脚D1\n光眼B的CN3-2脚GND\n光眼B的CN3-1脚5V',
 '三根线接光眼B。\n此座1脚是信号、3脚是5V，与CN3不同。'),
('单独幸运\n光眼B','CN3\n四针座\n接光眼A',
 '1脚 5V\n2脚 GND\n3脚 D1（本板）\n4脚 D2（转接）',
 '光眼A的CN1-3脚5V\n光眼A的CN1-2脚GND\n光眼A的CN1-1脚D2\n留空',
 '与上一行是同一条三线线束。\nB本板信号最终到主板IN16。'),
('单独幸运\n光眼B','CN1\n三针转接座',
 '1脚 D2\n2脚 GND\n3脚 5V',
 '留空\n留空\n留空',
 'B为最后一块，整个插座不接。'),
('两个单独\n幸运光眼','可选：分开接\n替代上面串接',
 'A：CN3-1、2、3\nA：CN3-4\nB：CN3-1、2、3\nB：CN3-4\nA、B的CN1',
 '分别接5V、GND、IN15\n留空\n分别接5V、GND、IN16\n留空\n均留空',
 '分开接与串接二选一。\n分开接时不再连接A的CN1与B的CN3。'),
('接线总关系','上方显示链\n下方灯控制\n两个幸运光眼',
 '主板 → 数码板 → 人物灯板\n主板 → 下方长光眼灯板\n光眼A、B → 主板IN15、IN16',
 'H18=C、H19=L、H20=DI\nH15=C、H16=L、H17=DI\n串接只借线转接，仍为两路输入',
 '上方C、L共用，数据用前板DO接后板DI。\n两块板DI不要并到H20；六针插头不要直接按1对1接满。'),
]
# The final summary row repeats the connector rows and would create a mostly
# empty third page. Keep the requested single detailed connector table only.
table(['板子','插座','脚位／标记','接到哪里','用途与说明'],rows[:-1],[.65,.85,1.25,2.05,1.7])
footer=sec.footer.paragraphs[0];footer.alignment=2
field=OxmlElement('w:fldSimple');field.set(qn('w:instr'),'PAGE');footer._p.append(field)
doc.save(OUT)
print(OUT)
