import math
import random
import struct
import sys
import time
from collections import deque
from pathlib import Path

from continuous_motion import ContinuousMotion
from frame_motion import FrameMotion

from PyQt5.QtCore import QIODevice, QRectF, Qt, QTimer
from PyQt5.QtGui import QColor, QFont, QFontDatabase, QPainter, QPixmap
from PyQt5.QtSerialPort import QSerialPort, QSerialPortInfo
from PyQt5.QtWidgets import (
    QApplication, QCheckBox, QComboBox, QDoubleSpinBox, QFormLayout,
    QGridLayout, QGroupBox, QHBoxLayout, QLabel, QMainWindow,
    QPlainTextEdit, QPushButton, QSpinBox, QVBoxLayout, QWidget,
)

END = b"\xff\xff\xff"  # 屏幕指令终止符，单位：字节
COUNT = 9  # 固定图片控件数量，单位：个
CARD_SIZE = 480  # 正方形卡片边长，单位：px
CARD_X = 160  # 卡片在800像素宽屏幕上的居中横坐标，单位：px
ROOT = Path(__file__).resolve().parent  # 程序目录，无量纲
ERRORS = {  # 屏幕返回错误码及中文含义，无量纲
    0x00: "指令无效", 0x02: "控件ID无效", 0x03: "页面ID无效",
    0x04: "图片ID无效", 0x05: "字库ID无效", 0x11: "波特率无效",
    0x12: "曲线参数无效", 0x1A: "变量名称无效", 0x1B: "变量操作无效",
    0x1C: "赋值操作失败", 0x1D: "存储操作失败", 0x1E: "参数数量无效",
    0x1F: "IO操作失败", 0x20: "转义字符无效", 0x23: "变量名称过长",
    0x24: "串口缓冲区溢出",
}


## @brief  将多条 ASCII 指令打包，每条附加三个 FF
# @param commands 输入指令列表，无量纲
# @retval bytes 可直接写入串口的字节串
def packCommands(commands):
    return b"".join(command.encode("ascii") + END for command in commands)


## @brief  用数字控件ID生成两条同优先级的最短完整移动指令
# @param outgoingId 退出控件的实际ID，范围：1~254
# @param incomingId 进入控件的实际ID，范围：1~254，不能与outgoingId相同
# @param durationMs 移动时长，范围：100~65534，单位：ms
# @retval list 两条完整ASCII移动指令，每条仍需独立FF结束符
def buildMovePair(outgoingId, incomingId, durationMs):
    if not (1 <= outgoingId <= 254 and 1 <= incomingId <= 254 and outgoingId != incomingId and 100 <= durationMs <= 65534):
        raise ValueError("移动控件ID或时间无效")
    return [
        f"move {outgoingId},{CARD_X},0,{CARD_X},-{CARD_SIZE},0,{durationMs}",
        f"move {incomingId},{CARD_X},{CARD_SIZE},{CARD_X},0,0,{durationMs}",
    ]


## @brief  生成九张卡片跨越八个间距的单次长行程，不在卡片边界重建任务
# @param controlIds 九个实际控件ID，顺序对应reel0~reel8，无量纲
# @param durationMs 整组移动时间，单位：ms，范围：100~65534
# @retval list 九条同优先级、同位移和同时间的完整move指令
def buildStripMoves(controlIds, durationMs):
    if len(controlIds) != COUNT or len(set(controlIds)) != COUNT or not all(1 <= value <= 254 for value in controlIds) or not 100 <= durationMs <= 65534:
        raise ValueError("整组控件ID或移动时间无效")
    return [f"move {controlId},{CARD_X},{index * CARD_SIZE},{CARD_X},{(index - COUNT + 1) * CARD_SIZE},0,{durationMs}" for index, controlId in enumerate(controlIds)]


## @brief  显式加载中文字体，兼容Windows和离屏检查环境
# @param app Qt应用对象，无量纲
# @retval None
def setAppFont(app):
    fontPath = Path("C:/Windows/Fonts/msyh.ttc")  # 系统中文字体路径，无量纲
    if fontPath.exists():
        QFontDatabase.addApplicationFont(str(fontPath))
    app.setFont(QFont("Microsoft YaHei", 10))


## @brief  规划逐张减速的随机陪跑序列，最终严格指定中奖控件
# @param current 当前已完成进入的控件下标，范围：0~8
# @param target 目标控件下标，范围：0~8
# @param baseMs 上一段移动时间，单位：ms
# @param budgetMs 可用停止预算，单位：ms，不含调用方预留时间
# @param rng 随机数生成器，无量纲
# @retval list 图片下标和移动时长组成的列表；已到目标且预算不足时为空
def planBrake(current, target, baseMs, budgetMs, rng):
    if not (0 <= current < COUNT and 0 <= target < COUNT):
        raise ValueError("图片编号必须为0～8")
    for count in (6, 5, 4, 3, 2, 1):  # 由多到少尝试减速段数，单位：段
        if count == 1 and current == target:
            continue
        weights = [1 + 3 * ((index + 1) / count) ** 3 for index in range(count)]  # 前段缓慢降速、末段明显放慢的权重，无量纲
        usableMs = int(budgetMs) - count * 25  # 为串口和坐标查询预留的时间，单位：ms
        if usableMs < math.ceil(baseMs * sum(weights)):
            continue
        times = [int(usableMs * weight / sum(weights)) for weight in weights]  # 各段移动时间，单位：ms
        times[-1] += usableMs - sum(times)
        pool = [index for index in range(COUNT) if index not in (current, target)]  # 不重复陪跑候选下标，无量纲
        route = rng.sample(pool, count - 1) + [target]  # 本次完整结果路线，下标数组
        return list(zip(route, times))
    if current == target:
        return []
    # ponytail: 真机已经超出预算时优先完整减速到结果，界面报告超时，不伪造硬实时保证。
    return [(target, max(int(baseMs * 1.15), int(budgetMs) - 25, 100))]


class Preview(QWidget):
    ## @brief  创建按800×480屏幕比例绘制的卡片预览
    # @param self 当前预览对象，无量纲
    # @param owner 主窗口对象，无量纲
    # @retval None
    def __init__(self, owner):
        super().__init__()
        self.owner = owner  # 控制状态所属窗口，无量纲
        self.images = [QPixmap(str(ROOT.parent / "素材" / f"蛋人{index + 1:02d}_卡片.png")) for index in range(COUNT)]  # 本地卡片预览数组，无量纲
        self.setMinimumSize(480, 288)

    ## @brief  绘制估算移动进度；实际屏幕完成状态由串口回读判断
    # @param self 当前预览对象，无量纲
    # @param event Qt绘制事件，无量纲
    # @retval None
    def paintEvent(self, event):
        painter = QPainter(self)  # 当前绘图上下文，无量纲
        painter.fillRect(self.rect(), QColor("#020617"))
        scale = min(self.width() / 800, self.height() / 480)  # 预览缩放比例，无量纲
        painter.translate((self.width() - 800 * scale) / 2, (self.height() - 480 * scale) / 2)
        painter.scale(scale, scale)
        painter.setClipRect(QRectF(0, 0, 800, 480))
        painter.setRenderHint(QPainter.SmoothPixmapTransform)
        cards = [(self.owner.current, 0)]  # 静止卡片及纵坐标，单位：px
        if self.owner.moving:
            progress = min(1.0, max(0.0, (time.monotonic() - self.owner.startedAt) * 1000 / self.owner.durationMs))  # 当前段估算进度，无量纲
            cards = [(self.owner.current, -CARD_SIZE * progress), (self.owner.incoming, CARD_SIZE * (1 - progress))]
            if self.owner.stripRoute:
                cards = [(index, (slot - (COUNT - 1) * progress) * CARD_SIZE) for slot, index in enumerate(self.owner.stripRoute)]
            if self.owner.flow.active:
                cards = [(index, self.owner.flow.position(index, time.monotonic())) for index in self.owner.flow.jobs]
            if self.owner.frames.active:
                cards = self.owner.frames.poses()
        for index, y in cards:
            rect = QRectF(CARD_X, y, CARD_SIZE, CARD_SIZE)  # 卡片显示区域，单位：px
            if self.images[index].isNull():
                painter.fillRect(rect, QColor.fromHsv(index * 40, 180, 210))
                painter.setPen(Qt.white)
                painter.drawText(rect, Qt.AlignCenter, str(index + 1))
            else:
                painter.drawPixmap(rect, self.images[index], QRectF(self.images[index].rect()))
        painter.end()


class LotteryWindow(QMainWindow):
    ## @brief  初始化串口、抽奖状态和Qt界面
    # @param self 当前主窗口，无量纲
    # @retval None
    def __init__(self):
        super().__init__()
        self.serial = QSerialPort(self)  # Qt异步串口对象，无量纲
        self.linkBaud = 512000  # 本次连接使用的波特率，单位：bit/s
        self.serial.readyRead.connect(self.readSerial)
        self.serial.errorOccurred.connect(self.serialError)
        self.buffer = bytearray()  # 未解析接收数据，单位：字节
        self.pending = deque()  # 等待数值回复的查询类型队列，无量纲
        self.controlIds = list(range(1, COUNT + 1))  # 控件下标对应的实际ID；真机连接时重新查询，无量纲
        self.cardSizes = [[None, None] for _ in range(COUNT)]  # 真机控件宽高，单位：px
        self.recycleSlot = None  # 待回收的退出控件下标，None表示无需回收，无量纲
        self.rng = random.Random()  # 陪跑顺序随机源，无量纲
        self.cardBag = []  # 尚未播放的洗牌卡片下标，无量纲
        self.recentCards = deque([0], maxlen=2)  # 最近两张已到位卡片下标，无量纲
        self.connected = False  # 已校验屏幕或已进入离线模式标志，无量纲
        self.offline = False  # 本轮是否为离线演示，无量纲
        self.state = "未连接"  # 当前抽奖阶段，无量纲
        self.current = 0  # 当前移出或静止卡片下标，范围：0~8
        self.incoming = 1  # 当前移入卡片下标，范围：0~8
        self.moving = False  # 是否有尚未确认完成的移动段，无量纲
        self.stripRoute = []  # 整组长行程对照的卡片下标列表，空表示普通抽奖，无量纲
        self.startedAt = 0.0  # 当前段发送后的主机时刻，单位：s
        self.durationMs = 900  # 当前段移动时间，单位：ms
        self.readyAt = 0.0  # 下一次允许查询的单调时刻，单位：s
        self.queryAt = 0.0  # 等待查询开始的单调时刻，单位：s
        self.accelStep = 0  # 已完成加速段计数，单位：段
        self.target = None  # 本轮选定结果，None表示尚未锁定，无量纲
        self.brake = deque()  # 待执行减速卡片和时间，无量纲、ms
        self.stopAt = 0.0  # 结果按钮按下时刻，单位：s
        self.stopDeadline = 0.0  # 本轮停止目标截止时刻，单位：s
        self.abortRequested = False  # 当前段完成后不再续发标志，无量纲
        self.positions = []  # 最近一组成对坐标回复，单位：px
        self.queryCount = 0  # 当前移动段发出的成对坐标查询次数，单位：次
        self.pendingBoundary = None  # 已确认终点到下一段发送的诊断起点，无量纲及s
        self.boundarySamples = deque(maxlen=20)  # 最近二十组边界耗时，单位：ms及次
        self.boundaryCount = 0  # 本轮已统计边界次数，单位：次
        self.nextPreviewAt = 0.0  # 下一次电脑预览重绘时刻，单位：s
        self.flow = ContinuousMotion(self)  # 提前接入的连续穿屏调度器，无量纲
        self.frames = FrameMotion(self)  # 两张卡片共用滚动偏移的逐帧控制器，无量纲
        self.buildUi()
        self.timer = QTimer(self)  # 电脑端事件调度器，单位：ms；屏幕不需要定时器
        self.timer.setTimerType(Qt.PreciseTimer)
        self.timer.setInterval(5)
        self.timer.timeout.connect(self.tick)
        self.timer.start()
        self.refreshPorts()
        self.updateControls()

    ## @brief  创建串口设置、运行参数、结果按钮和日志界面
    # @param self 当前主窗口，无量纲
    # @retval None
    def buildUi(self):
        self.setWindowTitle("卡片抽奖 · 串口屏控制台")
        self.resize(1080, 820)
        central = QWidget()  # 中央布局容器，无量纲
        self.setCentralWidget(central)
        layout = QVBoxLayout(central)  # 窗口纵向布局，无量纲
        title = QLabel("卡片抽奖控制台")  # 顶部标题，无量纲
        title.setStyleSheet("font-size:26px;font-weight:700;color:#e2e8f0")
        layout.addWidget(title)
        layout.addWidget(QLabel("9张固定卡片 · 480×480 · 默认同步坐标滚动 · 屏幕无定时器"))
        top = QHBoxLayout()  # 连接工具栏，无量纲
        self.portBox = QComboBox()  # 可用串口列表，无量纲
        self.portBox.setEditable(True)
        self.baudBox = QComboBox()  # 通信波特率选择，无量纲
        self.baudBox.addItems(["115200", "230400", "512000", "921600"])
        self.baudBox.setCurrentText("512000")
        self.refreshButton = QPushButton("刷新串口")  # 枚举串口按钮，无量纲
        self.refreshButton.clicked.connect(self.refreshPorts)
        self.connectButton = QPushButton("连接屏幕")  # 连接或断开按钮，无量纲
        self.connectButton.clicked.connect(self.toggleConnection)
        self.offlineBox = QCheckBox("离线演示")  # 不打开物理串口的演示选项，无量纲
        self.offlineBox.toggled.connect(self.updateControls)
        top.addWidget(QLabel("串口"))
        top.addWidget(self.portBox)
        top.addWidget(self.baudBox)
        top.addWidget(QLabel("8N1 / Break关闭"))
        top.addWidget(self.refreshButton)
        top.addWidget(self.offlineBox)
        top.addWidget(self.connectButton)
        layout.addLayout(top)
        middle = QHBoxLayout()  # 预览和参数横向布局，无量纲
        left = QVBoxLayout()  # 预览区域纵向布局，无量纲
        self.preview = Preview(self)  # 屏幕效果估算预览，无量纲
        left.addWidget(self.preview)
        left.addWidget(QLabel("电脑预览；提交帧率不等于LCD实际帧率。未使用上下遮挡。"))
        middle.addLayout(left, 3)
        settings = QGroupBox("本轮参数（开始后锁定）")  # 参数设置面板，无量纲
        form = QFormLayout(settings)  # 参数表单，无量纲
        self.speedBox = QSpinBox()  # 巡航单张移动时间，单位：ms
        self.speedBox.setRange(180, 800)
        self.speedBox.setValue(600)
        self.speedBox.setSuffix(" ms / 张")
        self.stopBox = QDoubleSpinBox()  # 停止目标总时长，单位：s
        self.stopBox.setRange(2.0, 8.0)
        self.stopBox.setSingleStep(0.5)
        self.stopBox.setValue(5.0)
        self.stopBox.setSuffix(" 秒")
        self.randomBox = QCheckBox("随机洗牌巡航（避免最近两张）")  # 否则按0～8顺序巡航，无量纲
        self.randomBox.setChecked(True)
        self.waitBox = QCheckBox("等待屏幕坐标确认")  # 关闭时按主机预计结束时间续播，无量纲
        self.waitBox.setChecked(True)
        self.waitBox.setToolTip("默认开启：确认两张卡片均到终点后才续播。不等待模式实机已出现上一张不退出，请保持勾选。")
        self.flowBox = QCheckBox("实验：长行程提前接入")  # 仅供对照，默认使用成对480像素移动，无量纲
        self.flowBox.setChecked(False)
        self.flowBox.setToolTip("卡片经过中央时不换任务，下一张在屏幕外提前接入。该模式暂不加减速，结果按钮仍有效。")
        self.frameBox = QCheckBox("同步坐标滚动（全程连续加减速）")  # 默认优先使用统一偏移控制两张卡片，无量纲
        self.frameBox.setChecked(True)
        self.frameBox.setToolTip("每帧共用一个滚动偏移，当前图底边与下一张顶边重合。不使用原生move；提交后等待处理确认，避免积压。")
        self.frameBox.toggled.connect(self.updateControls)
        self.fpsBox = QSpinBox()  # 主机同步帧提交频率上限，单位：fps
        self.fpsBox.setRange(20, 60)
        self.fpsBox.setValue(40)
        self.fpsBox.setSuffix(" fps上限")
        form.addRow("巡航速度", self.speedBox)
        form.addRow("按结果后停止目标", self.stopBox)
        form.addRow(self.randomBox)
        form.addRow(self.waitBox)
        form.addRow(self.flowBox)
        form.addRow(self.frameBox)
        form.addRow("同步刷新上限", self.fpsBox)
        form.addRow(QLabel("默认同步坐标模式，不使用move。\n600ms/张，40fps提交上限。\n屏幕处理较慢时会放慢，不堆积旧帧。"))
        self.stateLabel = QLabel("未连接")  # 当前状态显示，无量纲
        self.stateLabel.setWordWrap(True)
        self.stateLabel.setStyleSheet("font-size:20px;color:#38bdf8;font-weight:700")
        form.addRow(self.stateLabel)
        self.detailLabel = QLabel("先关闭VOFA串口，再连接。")  # 当前段和结果耗时显示，无量纲
        self.detailLabel.setWordWrap(True)
        form.addRow(self.detailLabel)
        self.timingLabel = QLabel("换图诊断：等待第一组坐标回复")  # 换图边界耗时显示，无量纲
        self.timingLabel.setWordWrap(True)
        self.timingLabel.setStyleSheet("font-size:12px;color:#fbbf24")
        form.addRow(self.timingLabel)
        middle.addWidget(settings, 2)
        layout.addLayout(middle)
        actions = QHBoxLayout()  # 开始和安全停发操作栏，无量纲
        self.startButton = QPushButton("开始抽奖")  # 新一轮启动按钮，无量纲
        self.startButton.setMinimumHeight(52)
        self.startButton.setStyleSheet("background:#0284c7;font-size:20px;font-weight:700")
        self.startButton.clicked.connect(self.startLottery)
        self.haltButton = QPushButton("完成当前张后停下")  # 不指定结果的停发按钮，无量纲
        self.haltButton.clicked.connect(self.requestHalt)
        self.resetButton = QPushButton("复位到第1张")  # 待机时重置屏幕布局，无量纲
        self.resetButton.clicked.connect(self.initializeScreen)
        actions.addWidget(self.startButton, 2)
        actions.addWidget(self.haltButton)
        actions.addWidget(self.resetButton)
        layout.addLayout(actions)
        self.stripButton = QPushButton("整组连续滚动对照（1 → 9，中途不收发指令）")  # 排除逐张调度的单次对照按钮，无量纲
        self.stripButton.clicked.connect(self.startStrip)
        layout.addWidget(self.stripButton)
        grid = QGridLayout()  # 九个结果选择按钮，无量纲
        self.resultButtons = []  # 结果按钮数组，数组下标0~8
        for index in range(COUNT):
            button = QPushButton(f"结果 {index + 1}   /   reel{index}")  # 固定中奖结果按钮，无量纲
            button.setMinimumHeight(45)
            button.clicked.connect(lambda checked=False, target=index: self.chooseResult(target))
            grid.addWidget(button, index // 3, index % 3)
            self.resultButtons.append(button)
        layout.addLayout(grid)
        self.logBox = QPlainTextEdit()  # 串口与运动诊断日志，无量纲
        self.logBox.setReadOnly(True)
        self.logBox.setMaximumBlockCount(500)
        self.logBox.setMaximumHeight(135)
        layout.addWidget(self.logBox)
        self.setStyleSheet("QMainWindow,QWidget{background:#0f172a;color:#cbd5e1;font-family:'Microsoft YaHei';font-size:13px;} QGroupBox{border:1px solid #334155;border-radius:8px;margin-top:10px;padding:14px;} QPushButton,QComboBox,QSpinBox,QDoubleSpinBox{background:#1e293b;border:1px solid #475569;border-radius:6px;padding:7px;} QPushButton:hover{border-color:#38bdf8;} QPushButton:disabled{color:#64748b;border-color:#263448;} QPlainTextEdit{background:#020617;border:1px solid #334155;border-radius:6px;} ")

    ## @brief  向界面添加带时间的事件记录
    # @param self 当前主窗口，无量纲
    # @param message 日志文本，无量纲
    # @retval None
    def log(self, message):
        self.logBox.appendPlainText(time.strftime("%H:%M:%S ") + message)

    ## @brief  刷新串口列表，优先选COM8
    # @param self 当前主窗口，无量纲
    # @retval None
    def refreshPorts(self):
        previous = self.portBox.currentText() or "COM8"  # 保留的端口名称，无量纲
        self.portBox.clear()
        self.portBox.addItems([port.portName() for port in QSerialPortInfo.availablePorts()])
        self.portBox.setCurrentText(previous)

    ## @brief  根据当前状态统一更新按钮可用性
    # @param self 当前主窗口，无量纲
    # @param _ Qt信号附加参数，未使用，无量纲
    # @retval None
    def updateControls(self, *_):
        active = self.moving or self.state in ("加速", "巡航", "等待当前张", "减速")  # 抽奖是否运行中，无量纲
        self.startButton.setEnabled(self.connected and not active)
        self.resetButton.setEnabled(self.connected and not active)
        self.stripButton.setEnabled(self.connected and not active)
        self.haltButton.setEnabled(active and not self.abortRequested and not self.stripRoute)
        self.connectButton.setEnabled(not active)
        self.offlineBox.setEnabled(not self.connected and not self.serial.isOpen())
        self.portBox.setEnabled(not self.connected and not self.serial.isOpen() and not self.offlineBox.isChecked())
        self.baudBox.setEnabled(not self.connected and not self.serial.isOpen())
        for control in (self.speedBox, self.stopBox, self.randomBox, self.waitBox, self.flowBox, self.frameBox, self.fpsBox):
            control.setEnabled(not active)
        self.waitBox.setEnabled(not active and not self.frameBox.isChecked())
        self.flowBox.setEnabled(not active and not self.frameBox.isChecked())
        self.fpsBox.setEnabled(not active and self.frameBox.isChecked())
        for button in self.resultButtons:
            button.setEnabled(active and self.target is None and not self.abortRequested)
        self.stateLabel.setText(self.state)

    ## @brief  连接屏幕并验证控件，或断开待机连接
    # @param self 当前主窗口，无量纲
    # @retval None
    def toggleConnection(self):
        if self.connected or self.serial.isOpen():
            self.serial.close()
            self.connected = False
            self.pending.clear()
            self.state = "未连接"
            self.connectButton.setText("连接屏幕")
            self.updateControls()
            return
        self.offline = self.offlineBox.isChecked()
        self.linkBaud = int(self.baudBox.currentText())
        if self.offline:
            self.connected = True
            self.connectButton.setText("退出演示")
            self.initializeScreen()
            return
        self.serial.setPortName(self.portBox.currentText().strip())
        self.serial.setBaudRate(self.linkBaud)
        self.serial.setDataBits(QSerialPort.Data8)
        self.serial.setParity(QSerialPort.NoParity)
        self.serial.setStopBits(QSerialPort.OneStop)
        self.serial.setFlowControl(QSerialPort.NoFlowControl)
        if not self.serial.open(QIODevice.ReadWrite):
            self.log("打开失败：" + self.serial.errorString() + "。请关闭VOFA或HMI下载工具的串口。")
            return
        self.serial.setBreakEnabled(False)
        self.buffer.clear()
        self.serial.clear()
        self.state = "正在校验屏幕"
        self.connectButton.setText("断开连接")
        self.controlIds.clear()
        if not self.send(["bkcmd=2", "page lottery"]):
            return
        self.queryAt = time.monotonic()
        self.pending.append("pageWait")
        self.updateControls()

    ## @brief  非阻塞写入整批屏幕指令
    # @param self 当前主窗口，无量纲
    # @param commands ASCII指令列表，无量纲
    # @retval bool 是否成功排入发送缓冲区
    def send(self, commands):
        if self.offline:
            return True
        packet = packCommands(commands)  # 待发送整包，单位：字节
        if self.serial.write(packet) != len(packet):
            self.fail("串口写入失败：" + self.serial.errorString())
            return False
        self.serial.flush()
        return self.serial.isOpen()

    ## @brief  按本次连接的8N1波特率估算字节在线路上的传输时间
    # @param self 当前主窗口，无量纲
    # @param byteCount 非负传输字节数，单位：字节
    # @retval float 理论传输时间，单位：ms，不包含USB或屏幕处理延迟
    def wireMs(self, byteCount):
        return byteCount * 10 * 1000 / self.linkBaud

    ## @brief  初始化固定卡片坐标，不改图片资源绑定
    # @param self 当前主窗口，无量纲
    # @retval None
    def initializeScreen(self):
        self.frames.active = False
        self.flow.active = False
        self.flow.jobs.clear()
        self.current = 0
        self.cardBag.clear()
        self.recentCards.clear()
        self.recentCards.append(0)
        self.target = None
        self.recycleSlot = None
        self.pendingBoundary = None
        self.boundarySamples.clear()
        self.boundaryCount = 0
        self.timingLabel.setText("换图诊断：等待第一组坐标回复")
        self.brake.clear()
        self.abortRequested = False
        self.moving = False
        self.stripRoute.clear()
        self.pending.clear()
        if self.offline:
            self.controlIds = list(range(1, COUNT + 1))
            self.state = "待机（离线）"
            self.detailLabel.setText("离线演示已就绪，点击开始。")
            self.log("离线演示已就绪，没有打开串口。")
            self.updateControls()
            return
        self.state = "正在复位屏幕"
        commands = ["ref_star"]  # 固定控件初始化指令列表，先恢复可能暂停的刷新，无量纲
        for index in range(COUNT):
            commands.extend([f"reel{index}.x={1000 + index * 500}", f"reel{index}.y=0", f"vis reel{index},1"])
        commands.extend([f"reel0.x={CARD_X}", "reel0.y=0", "get reel0.y"])
        self.pending.append("reset")
        self.queryAt = time.monotonic()
        if not self.send(commands):
            return
        self.updateControls()

    ## @brief  回读全部卡片控件宽高，验证与480像素滚动间距一致
    # @param self 当前主窗口，无量纲
    # @retval None
    def checkCardSizes(self):
        self.state = "正在检查控件尺寸"
        self.cardSizes = [[None, None] for _ in range(COUNT)]
        self.pending = deque((index, attribute) for index in range(COUNT) for attribute in ("w", "h"))
        self.queryAt = time.monotonic()
        self.send([f"get reel{index}.{attribute}" for index, attribute in self.pending])
        self.updateControls()

    ## @brief  读取并解析定长数值返回，避免数值中的FF被误判为帧尾
    # @param self 当前主窗口，无量纲
    # @retval None
    def readSerial(self):
        self.buffer.extend(bytes(self.serial.readAll()))
        while self.buffer:
            code = self.buffer[0]  # 当前候选帧头，单位：字节
            size = {0x71: 8, 0x66: 5, 0x65: 7, 0x67: 9, 0x68: 9}.get(code, 4)  # 当前类型帧长，单位：字节
            if len(self.buffer) < size:
                return
            if self.buffer[size - 3:size] != END:
                del self.buffer[0]
                continue
            frame = bytes(self.buffer[:size])  # 当前完整协议帧，单位：字节
            del self.buffer[:size]
            if code in ERRORS:
                self.fail(f"屏幕报错 {code:02X}：{ERRORS[code]}。检查reel0～reel8名称、480×480尺寸和X2型号。")
                return
            if code == 0x71:
                self.receiveNumber(struct.unpack("<i", frame[1:5])[0])

    ## @brief  根据查询目的处理控件ID、宽高、复位或移动终点回复
    # @param self 当前主窗口，无量纲
    # @param value 返回的有符号32位数值，无量纲或px
    # @retval None
    def receiveNumber(self, value):
        if not self.pending or self.pending[0] == "pageWait":
            return
        purpose = self.pending.popleft()  # 当前回复对应的查询目的，无量纲
        if purpose == "frameAck":
            self.frames.acknowledge(value)
        elif purpose in ("flowY", "flowEnd", "flowRetire"):
            self.flow.receive(value, purpose)
        elif purpose == "id":
            if not 1 <= value <= 254 or value in self.controlIds:
                self.fail(f"控件ID查询异常：{value}，请检查reel0～reel8。")
                return
            self.controlIds.append(value)
            if not self.pending:
                self.log("已读取实际控件ID：" + ",".join(map(str, self.controlIds)))
                self.checkCardSizes()
        elif isinstance(purpose, tuple):
            index, attribute = purpose  # 当前控件下标及宽高属性名，无量纲
            self.cardSizes[index][0 if attribute == "w" else 1] = value
            if not self.pending:
                self.log("屏幕控件尺寸：" + "；".join(f"reel{slot}={size[0]}×{size[1]}" for slot, size in enumerate(self.cardSizes)))
                invalid = [f"reel{slot}={size[0]}×{size[1]}" for slot, size in enumerate(self.cardSizes) if size != [CARD_SIZE, CARD_SIZE]]  # 尺寸不符合移动间距的控件列表，无量纲
                if invalid:
                    self.fail("控件尺寸不匹配：" + "；".join(invalid) + "。请在HMI属性栏改为480×480，重新编译下载。")
                    return
                self.initializeScreen()
        elif purpose == "reset":
            if value != 0:
                self.fail(f"复位坐标异常：reel0.y={value}")
                return
            self.connected = True
            self.state = "待机"
            self.detailLabel.setText("9个控件已校验，点击开始。")
            self.log(f"屏幕已连接，波特率{self.linkBaud}，Break已关闭，reel0～reel8已校验。")
            self.updateControls()
        else:
            self.positions.append(value)
            if not self.pending:
                if self.positions == [-CARD_SIZE, 0]:
                    confirmedAt = time.monotonic()  # 收到第二个终点坐标的主机时刻，单位：s
                    self.pendingBoundary = (self.startedAt + self.durationMs / 1000, confirmedAt, (confirmedAt - self.queryAt) * 1000, self.queryCount)
                    self.finishMove()
                else:
                    self.queryPositions()

    ## @brief  处理串口连接丢失或资源错误
    # @param self 当前主窗口，无量纲
    # @param error Qt串口错误枚举，无量纲
    # @retval None
    def serialError(self, error):
        if error in (QSerialPort.ResourceError, QSerialPort.ReadError, QSerialPort.WriteError) and self.serial.isOpen():
            self.fail("串口异常：" + self.serial.errorString())

    ## @brief  停止续发并报告错误；已发出的原生移动可能仍会完成
    # @param self 当前主窗口，无量纲
    # @param message 错误文本，无量纲
    # @retval None
    def fail(self, message):
        self.frames.active = False
        self.flow.active = False
        self.log(message)
        self.pending.clear()
        self.moving = False
        self.connected = False
        self.state = "异常，请屏幕重上电后重连"
        self.serial.close()
        self.connectButton.setText("重新连接")
        self.detailLabel.setText(message)
        self.updateControls()

    ## @brief  从当前完整显示的卡片启动一轮抽奖
    # @param self 当前主窗口，无量纲
    # @retval None
    def startLottery(self):
        if not self.connected or self.moving:
            return
        if self.frameBox.isChecked():
            self.frames.start()
            return
        if self.flowBox.isChecked():
            self.flow.start()
            return
        self.target = None
        self.brake.clear()
        self.abortRequested = False
        self.accelStep = 0
        self.cardBag.clear()
        self.pendingBoundary = None
        self.boundarySamples.clear()
        self.boundaryCount = 0
        self.state = "加速"
        self.log(f"开始抽奖，巡航{self.speedBox.value()}ms/张，成对480像素移动：当前退出＋下一张进入；" + ("到位确认后立即同包续发。" if self.waitBox.isChecked() else "不等待坐标回复，按预计时刻续播。"))
        self.startMove(self.nextCard(), max(900, self.speedBox.value()))

    ## @brief  一次发送整组长行程，仅整组结束后确认终点，用于分离屏幕绘制与逐张调度
    # @param self 当前主窗口，无量纲
    # @retval None
    def startStrip(self):
        if not self.connected or self.moving or self.pending:
            return
        self.stripRoute = list(range(COUNT))
        self.current = COUNT - 2
        self.incoming = COUNT - 1
        self.target = COUNT - 1
        self.brake.clear()
        self.pendingBoundary = None
        self.recycleSlot = None
        self.abortRequested = False
        self.durationMs = (COUNT - 1) * self.speedBox.value()
        commands = []  # 开始前停车指令和整组移动指令，无量纲
        for index in range(COUNT):
            commands.extend([f"reel{index}.x={1000 + index * 500}", f"reel{index}.y=0"])
        prefixMs = self.wireMs(len(packCommands(commands)))  # 前置指令的理论线路传输时间，单位：ms
        commands.extend(buildStripMoves(self.controlIds, self.durationMs))
        self.startedAt = time.monotonic() + (0 if self.offline else prefixMs / 1000)
        self.readyAt = self.startedAt + self.durationMs / 1000 + 0.1
        self.queryCount = 0
        self.positions.clear()
        self.moving = True
        self.state = "整组长行程对照"
        if not self.send(commands):
            return
        self.detailLabel.setText(f"卡片1 → 9，整组{self.durationMs}ms\n中间8次换卡不收发指令\n整组结束后检查终点")
        self.log(f"整组长行程开始：每张{self.speedBox.value()}ms，九个控件同位移{(COUNT - 1) * CARD_SIZE}px；中间不发指令，不查坐标。")
        self.updateControls()

    ## @brief  从洗牌列表选择巡航卡片，排除最近两张，耗尽后重新洗牌
    # @param self 当前主窗口，无量纲
    # @retval int 下一张控件下标，范围：0~8
    def nextCard(self):
        if self.randomBox.isChecked():
            candidates = [index for index in self.cardBag if index not in self.recentCards and index != self.current]  # 可用洗牌下标，无量纲
            if not candidates:
                self.cardBag = [index for index in range(COUNT) if index not in self.recentCards and index != self.current]
                self.rng.shuffle(self.cardBag)
                candidates = self.cardBag.copy()
            selected = candidates[-1]  # 本次巡航选中的控件下标，无量纲
            self.cardBag.remove(selected)
            return selected
        return (self.current + 1) % COUNT

    ## @brief  发送成对同优先级move，不在移动中改pic或vis
    # @param self 当前主窗口，无量纲
    # @param target 移入控件下标，范围：0~8，必须不同于current
    # @param durationMs 本段完整移动时间，单位：ms，范围：100~65534
    # @retval None
    def startMove(self, target, durationMs):
        assert target != self.current and 100 <= durationMs <= 65534
        self.stripRoute.clear()
        self.incoming = target
        self.durationMs = int(durationMs)
        self.positions.clear()
        commands = buildMovePair(self.controlIds[self.current], self.controlIds[target], self.durationMs)  # 数字ID成对移动指令，无量纲
        commands.extend(self.recycleCommands((self.current, target)))
        queuedAt = time.monotonic()  # 本组指令开始写入主机串口缓冲区的时刻，单位：s
        pairWireMs = 0 if self.offline else self.wireMs(len(packCommands(commands[:2])))  # 两条move指令的理论线路时间，单位：ms
        self.startedAt = queuedAt + pairWireMs / 1000
        self.queryCount = 0
        self.readyAt = self.startedAt + self.durationMs / 1000
        self.moving = True
        if not self.send(commands):
            return
        if self.pendingBoundary is not None:
            expectedEnd, confirmedAt, roundTripMs, queryCount = self.pendingBoundary  # 预计终点、确认时刻、最后一次往返耗时和查询次数，单位：s、s、ms、次
            gapMs = (queuedAt - expectedEnd) * 1000  # 预计结束到下段写入的主机间隔，单位：ms
            processMs = (queuedAt - confirmedAt) * 1000  # 坐标齐全后到下段写入的电脑处理耗时，单位：ms
            self.boundarySamples.append((gapMs, roundTripMs, processMs, queryCount))
            self.boundaryCount += 1
            self.pendingBoundary = None
            if self.boundaryCount == 1 or self.boundaryCount % 5 == 0:
                message = f"边界诊断：预计结束→续发 {gapMs:.1f}ms；坐标往返 {roundTripMs:.1f}ms；电脑处理 {processMs:.1f}ms；本段查询 {queryCount} 次"  # 主机侧诊断文本，无量纲
                self.timingLabel.setText(message)
                self.log(message)
        self.detailLabel.setText(f"卡片{self.current + 1} → 卡片{target + 1}\n本段 {self.durationMs} ms")
        self.updateControls()

    ## @brief  锁定一个结果并记录停止截止时间，不覆盖当前移动
    # @param self 当前主窗口，无量纲
    # @param target 中奖控件下标，范围：0~8
    # @retval None
    def chooseResult(self, target):
        if not self.moving or self.target is not None or self.abortRequested:
            return
        if self.frames.active:
            self.frames.choose(target, self.stopBox.value())
            return
        self.target = target
        self.stopAt = time.monotonic()
        self.stopDeadline = self.stopAt + self.stopBox.value()
        if self.flow.active:
            self.state = "连续穿屏，结果已锁定"
            self.log(f"锁定结果{target + 1}，连续匀速运行，目标约{self.stopBox.value():.1f}秒后让结果停在中央。此模式不加减速。")
            self.updateControls()
            return
        self.state = "等待当前张"
        self.log(f"锁定结果{target + 1}，停止目标{self.stopBox.value():.1f}秒，当前段完成后规划减速。")
        self.updateControls()

    ## @brief  请求当前段结束后安全停发
    # @param self 当前主窗口，无量纲
    # @retval None
    def requestHalt(self):
        if self.frames.active:
            self.frames.halt()
            return
        self.abortRequested = True
        if self.flow.active:
            self.stopAt = time.monotonic()
        self.updateControls()

    ## @brief  生成单条横向回收指令，复用的控件不回收
    # @param self 当前主窗口，无量纲
    # @param protected 当前正在移动的控件下标集合，无量纲，可为空
    # @retval list 零条或一条回收指令；取出后清除待回收状态
    def recycleCommands(self, protected=()):
        slot = self.recycleSlot  # 本次待回收控件下标，None表示空，无量纲
        self.recycleSlot = None
        if slot is None or slot in protected:
            return []
        return [f"reel{slot}.x={1000 + slot * 500}"]

    ## @brief  到位后优先续发下一组移动，再将旧控件回收指令放在包尾
    # @param self 当前主窗口，无量纲
    # @retval None
    def finishMove(self):
        outgoing = self.current  # 已经退出的卡片下标，范围：0~8
        wasStrip = bool(self.stripRoute)  # 本次结束是否为整组长行程，无量纲
        self.stripRoute.clear()
        self.current = self.incoming
        self.recentCards.append(self.current)
        self.moving = False
        self.recycleSlot = outgoing
        if wasStrip:
            if not self.send(self.recycleCommands()):
                return
            self.pendingBoundary = None
            self.state = "整组对照已结束"
            self.detailLabel.setText("已停在卡片9\n请对比卡片经过中央时是否停顿")
            self.log("整组对照结束。只观察中间换卡是否停顿；最后停在第9张是预期行为。")
            self.updateControls()
            return
        if self.abortRequested:
            self.pendingBoundary = None
            if not self.send(self.recycleCommands()):
                return
            self.state = "已停发"
            self.detailLabel.setText(f"停在卡片{self.current + 1}")
            self.log("当前张已完成，不再续发。")
            self.updateControls()
            return
        if self.target is not None:
            if self.state == "等待当前张":
                budgetMs = (self.stopDeadline - time.monotonic()) * 1000 - 120  # 剩余预算，单位：ms
                self.brake = deque(planBrake(self.current, self.target, self.durationMs, budgetMs, self.rng))
                self.state = "减速"
                self.log("减速路线：" + " → ".join(f"卡片{index + 1}({duration}ms)" for index, duration in self.brake))
            if self.brake:
                target, duration = self.brake.popleft()  # 下一段控件下标及移动时长，无量纲、ms
                self.startMove(target, duration)
            else:
                self.pendingBoundary = None
                if not self.send(self.recycleCommands()):
                    return
                self.state = "结果展示"
                elapsed = time.monotonic() - self.stopAt  # 实际停止总耗时，单位：s
                confirmation = "离线估算" if self.offline else ("屏幕已确认到位" if self.waitBox.isChecked() else "预计到位，未回读确认")  # 结果确认方式，无量纲
                self.detailLabel.setText(f"结果 {self.current + 1}\n{confirmation}\n主机停止耗时 {elapsed:.3f} 秒")
                self.log(f"结果{self.current + 1}：{confirmation}，主机停止{elapsed:.3f}秒" + ("，超过设定目标。" if elapsed > self.stopBox.value() else "。"))
                self.updateControls()
            return
        self.accelStep += 1
        progress = min(1.0, self.accelStep / 4)  # 四次速度递进的加速进度，无量纲
        cruiseMs = self.speedBox.value()  # 巡航单张时间，单位：ms
        duration = round(cruiseMs + (max(900, cruiseMs) - cruiseMs) * (1 - progress) ** 2)  # 平滑递减的逐张移动时间，单位：ms
        self.state = "巡航" if progress == 1 else "加速"
        self.startMove(self.nextCard(), duration)

    ## @brief  立即异步查询两个终点；未到位回复后直接重查，不再等待10ms定时轮询
    # @param self 当前主窗口，无量纲
    # @retval None
    def queryPositions(self):
        if self.pending or not self.moving:
            return
        now = time.monotonic()  # 本轮查询发起的主机时刻，单位：s
        if now - self.startedAt > self.durationMs / 1000 + 1.5:
            self.fail("移动未到终点，已停止续发。请检查屏幕画面和控件尺寸，不会重复补发move。")
            return
        self.positions.clear()
        self.pending = deque(["position", "position"])
        self.queryAt = now
        self.queryCount += 1
        self.send([f"get reel{self.current}.y", f"get reel{self.incoming}.y"])

    ## @brief  用电脑事件循环更新预览和发起首次查询；后续重查由串口回复直接驱动
    # @param self 当前主窗口，无量纲
    # @retval None
    def tick(self):
        now = time.monotonic()  # 当前单调时刻，单位：s
        if now >= self.nextPreviewAt:
            self.preview.update()
            self.nextPreviewAt = now + 1 / 30
        if self.pending:
            if self.pending[0] == "pageWait" and now - self.queryAt >= 0.3:
                self.pending = deque(["id"] * COUNT)
                self.queryAt = now
                self.send([f"get reel{index}.id" for index in range(COUNT)])
            elif now - self.queryAt > 2:
                self.fail(f"屏幕查询超时，请确认已下载9卡片工程，VOFA已关闭，屏幕运行波特率与电脑的{self.linkBaud}一致。")
            return
        if not self.moving:
            return
        if self.frames.active:
            self.frames.tick(now)
            return
        if self.flow.active:
            self.flow.tick(now)
            return
        if self.offline or not self.waitBox.isChecked():
            if now >= self.readyAt:
                self.finishMove()
        elif now >= self.readyAt:
            self.queryPositions()

    ## @brief  退出时释放串口，屏幕上已经启动的move仍会自行完成
    # @param self 当前主窗口，无量纲
    # @param event Qt关闭事件，无量纲
    # @retval None
    def closeEvent(self, event):
        self.timer.stop()
        self.serial.close()
        event.accept()


## @brief  启动Qt抽奖控制窗口
# @param 无
# @retval None
def main():
    app = QApplication(sys.argv)  # Qt应用对象，无量纲
    setAppFont(app)
    window = LotteryWindow()  # 主控制窗口，无量纲
    window.show()
    sys.exit(app.exec_())


if __name__ == "__main__":
    main()
