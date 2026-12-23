import os
import random
import struct
import time
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PyQt5.QtTest import QTest
from PyQt5.QtWidgets import QApplication

from lottery import COUNT, END, ROOT, LotteryWindow, buildMovePair, buildStripMoves, packCommands, planBrake, setAppFont
from frame_motion import buildFrameAck


## @brief  验证逐帧滚动的相邻边缘、连续位移、帧确认及九个指定结果
# @param window 已创建的离线Qt窗口，无量纲
# @retval None
def checkFrames(window):
    assert buildFrameAck(1) == "printh 71 01 00 00 00 FF FF FF"
    assert buildFrameAck(0x00FFFFFF) == "printh 71 FF FF FF 00 FF FF FF"
    window.frameBox.setChecked(True)
    for target in range(COUNT):
        for chooseStep in (8, 80):  # 分别覆盖加速初期和巡航阶段选择结果，单位：25ms步
            window.offline = True
            window.initializeScreen()
            window.offline = False
            with patch("frame_motion.time.monotonic", return_value=100.0) as clock, patch.object(window, "send", return_value=True) as sender:
                window.startLottery()
                assert window.frames.active and list(window.pending) == ["frameAck"]
                window.receiveNumber(window.frames.frameId)
                previousDistance = 0.0  # 上次累计位移，单位：px
                previousSpeed = None  # 已进入减速阶段的上一帧速度，单位：px/s
                for step in range(1, 600):
                    clock.return_value = 100 + step * 0.025
                    if step == chooseStep:
                        window.chooseResult(target)
                    window.tick()
                    assert window.frames.distance >= previousDistance - 0.000001
                    previousDistance = window.frames.distance
                    poses = window.frames.poses()  # 当前同步坐标，单位：px
                    if len(poses) == 2:
                        assert poses[0][0] != poses[1][0] and poses[1][1] - poses[0][1] == 480
                    if window.frames.phase == "stop" and chooseStep == 80:
                        if previousSpeed is not None:
                            assert window.frames.speed <= previousSpeed + 0.000001
                        previousSpeed = window.frames.speed
                    if window.pending:
                        assert list(window.pending) == ["frameAck"]
                        window.receiveNumber(window.frames.frameId)
                    if not window.frames.active:
                        break
                assert not window.frames.active and not window.moving and window.current == target
                assert window.frames.poses() == [(target, 0)]
                for call in sender.call_args_list:
                    commands = call.args[0]  # 单帧提交命令，无量纲
                    assert commands[0] == "ref_stop" and "ref_star" in commands
                    assert not any("sys0" in command for command in commands)
                    assert commands[-1].startswith("printh 71 ")
                    assert commands.index("ref_star") < len(commands) - 1
                    assert not any(command.startswith("move ") or ".pic=" in command for command in commands)
                    coordinates = [int(command.split("=")[1]) for command in commands if ".y=" in command]  # 单帧两个纵坐标，单位：px
                    assert len(coordinates) in (1, 2)
                    if len(coordinates) == 2:
                        assert coordinates[1] - coordinates[0] == 480
            window.offline = True
    window.initializeScreen()
    window.offline = False
    with patch("frame_motion.time.monotonic", return_value=100.0) as clock, patch.object(window, "send", return_value=True) as sender:
        window.startLottery()
        clock.return_value = 100.1
        window.tick()
        assert sender.call_count == 1
        ackBytes = b"\x71" + window.frames.frameId.to_bytes(4, "little") + END  # 无变量确认指令返回的实际字节帧，单位：字节
        with patch.object(window.serial, "readAll", return_value=ackBytes):
            window.readSerial()
        assert not window.pending and window.frames.active
        window.tick()
        assert sender.call_count == 2
        with patch.object(window, "fail") as failure:
            window.receiveNumber(-1)
            assert failure.call_count == 1
    window.offline = True
    window.initializeScreen()
    window.frameBox.setChecked(False)


## @brief  检查减速规划、二进制帧、九个结果及真实Qt事件循环，不连接硬件
# @param 无
# @retval None
def main():
    rng = random.Random(1234)  # 可复现的规划随机源，无量纲
    for current in range(COUNT):
        for target in range(COUNT):
            for baseMs in (180, 325, 400, 650, 800):
                for budgetMs in (1000, 1600, 3000, 4500):
                    plan = planBrake(current, target, baseMs, budgetMs, rng)  # 本组待检查路线，无量纲、ms
                    if not plan:
                        assert current == target
                        continue
                    route = [index for index, duration in plan]  # 本组图片下标序列，无量纲
                    times = [duration for index, duration in plan]  # 本组移动时间序列，单位：ms
                    assert route[-1] == target
                    assert all(left != right for left, right in zip([current] + route, route))
                    assert len(set(route[:-1])) == len(route[:-1])
                    assert current not in route[:-1] and target not in route[:-1]
                    assert all(left <= right for left, right in zip([baseMs] + times, times))
                    assert all(100 <= duration <= 65534 for duration in times)
                    if len(plan) > 1:
                        assert sum(times) <= budgetMs

    packet = packCommands(["move reel0,160,0,160,-480,0,800", "get reel1.y"])  # 串口打包结果，单位：字节
    assert packet == b"move reel0,160,0,160,-480,0,800" + END + b"get reel1.y" + END
    assert buildMovePair(17, 23, 325) == ["move 17,160,0,160,-480,0,325", "move 23,160,480,160,0,0,325"]
    shortPacket = packCommands(buildMovePair(1, 2, 325))  # 数字ID移动包，单位：字节
    longPacket = packCommands(["move reel0,160,0,160,-480,0,325", "move reel1,160,480,160,0,0,325"])  # 原名称移动包，单位：字节
    assert len(longPacket) - len(shortPacket) == 8 and shortPacket.count(END) == 2
    stripMoves = buildStripMoves(list(range(2, 11)), 2600)  # 整组长行程指令，无量纲
    assert len(stripMoves) == 9
    assert stripMoves[0] == "move 2,160,0,160,-3840,0,2600"
    assert stripMoves[-1] == "move 10,160,3840,160,0,0,2600"
    assert all(int(command.split(",")[4]) - int(command.split(",")[2]) == -3840 for command in stripMoves)
    suspensePlan = planBrake(0, 8, 325, 4500, rng)  # 默认巡航下的长减速路线，无量纲、ms
    assert len(suspensePlan) == 6 and suspensePlan[-1][0] == 8
    assert suspensePlan[-1][1] > suspensePlan[0][1] * 3

    app = QApplication([])  # 离屏Qt应用，无量纲
    setAppFont(app)
    window = LotteryWindow()  # 被测窗口，无量纲
    window.timer.stop()
    window.offlineBox.setChecked(True)
    window.toggleConnection()
    assert window.baudBox.currentText() == "512000" and window.linkBaud == 512000
    assert window.wireMs(100) == 1.953125
    window.toggleConnection()
    window.baudBox.setCurrentText("115200")
    window.toggleConnection()
    assert window.linkBaud == 115200 and abs(window.wireMs(100) - 8.680555556) < 0.000001
    window.toggleConnection()
    window.baudBox.setCurrentText("512000")
    window.toggleConnection()
    assert window.connected and window.offline and not window.serial.isOpen()
    assert all(not image.isNull() for image in window.preview.images)
    assert window.speedBox.value() == 600
    assert window.stopBox.value() == 5.0 and window.randomBox.isChecked()
    assert window.waitBox.isChecked()
    assert window.frameBox.isChecked() and window.fpsBox.value() == 40
    window.frameBox.setChecked(False)
    assert not window.flowBox.isChecked()
    window.flowBox.setChecked(False)
    with patch.object(window, "send", return_value=True) as sender:
        window.startStrip()
        assert window.moving and window.durationMs == 4800 and len(window.stripRoute) == 9
        assert not window.haltButton.isEnabled() and all(not button.isEnabled() for button in window.resultButtons)
        assert sender.call_count == 1
        window.tick()
        assert sender.call_count == 1 and not window.pending
        window.readyAt = time.monotonic() - 1
        window.tick()
        assert window.current == 8 and not window.moving and not window.stripRoute
        assert window.state == "整组对照已结束"
    window.initializeScreen()
    window.offline = False
    window.controlIds.clear()
    window.pending.extend(["id"] * COUNT)
    expectedIds = [17, 23, 4, 9, 6, 12, 30, 8, 11]  # 模拟不连续的真实控件ID，无量纲
    with patch.object(window, "checkCardSizes") as sizeChecker:
        for controlId in expectedIds:
            window.receiveNumber(controlId)
        assert window.controlIds == expectedIds and sizeChecker.call_count == 1
    with patch.object(window, "send", return_value=True) as sender, patch.object(window, "initializeScreen") as initializer:
        window.checkCardSizes()
        assert len(window.pending) == 18
        assert sender.call_args.args[0][12:16] == ["get reel6.w", "get reel6.h", "get reel7.w", "get reel7.h"]
        for _ in range(18):
            window.receiveNumber(480)
        assert initializer.call_count == 1 and window.cardSizes == [[480, 480]] * COUNT
    with patch.object(window, "send", return_value=True), patch.object(window, "fail") as failure, patch.object(window, "initializeScreen") as initializer:
        window.checkCardSizes()
        for sampleIndex in range(18):  # 按控件顺序返回宽高数据，数组下标
            window.receiveNumber(328 if sampleIndex == 13 else 480)
        assert failure.call_count == 1 and initializer.call_count == 0
        assert "reel6=480×328" in failure.call_args.args[0]
    window.offline = True
    window.initializeScreen()
    window.pendingBoundary = (time.monotonic() - 0.02, time.monotonic() - 0.005, 7.0, 1)
    window.startMove(1, 325)
    assert len(window.boundarySamples) == 1 and window.boundarySamples[0][1:] == (7.0, window.boundarySamples[0][2], 1)
    assert "边界诊断" in window.timingLabel.text()
    window.initializeScreen()
    window.offline = False
    window.current = 0
    with patch.object(window, "send", return_value=True) as sender:
        window.startMove(1, 600)
        commands = sender.call_args.args[0]  # 本次同包发送的指令，无量纲
        assert commands[:2] == buildMovePair(window.controlIds[0], window.controlIds[1], 600)
        assert abs(window.readyAt - window.startedAt - 0.6) < 0.000001
        window.pending.extend(["position", "position"])
        window.receiveNumber(-480)
        assert sender.call_count == 1
        window.receiveNumber(0)
        assert sender.call_count == 2
        nextCommands = sender.call_args.args[0]  # 完整到位后立即生成的下一组移动指令，无量纲
        assert nextCommands[0].startswith(f"move {window.controlIds[1]},160,0,160,-480,0,")
        assert nextCommands[1].startswith("move ") and ",160,480,160,0,0," in nextCommands[1]
    window.offline = True
    window.initializeScreen()
    window.recycleSlot = 0
    assert window.recycleCommands((0, 1)) == []
    window.recycleSlot = 2
    assert window.recycleCommands((0, 1)) == ["reel2.x=2000"]
    assert window.recycleCommands() == []
    for _ in range(100):
        selected = window.nextCard()  # 本次随机巡航下标，无量纲
        assert selected not in window.recentCards
        window.current = selected
        window.recentCards.append(selected)
    window.randomBox.setChecked(False)
    assert window.nextCard() == (window.current + 1) % COUNT
    window.randomBox.setChecked(True)
    window.initializeScreen()
    window.startLottery()
    assert window.durationMs == 900
    for expectedMs in (769, 675, 619, 600):  # 加速阶段预期完整移动时长，单位：ms
        window.readyAt = time.monotonic() - 1
        window.tick()
        assert window.durationMs == expectedMs
    assert window.state == "巡航"
    window.requestHalt()
    window.readyAt = time.monotonic() - 1
    window.tick()
    assert not window.moving
    window.initializeScreen()
    window.offline = False
    window.waitBox.setChecked(False)
    window.state = "巡航"
    window.moving = True
    window.current = 0
    window.incoming = 1
    window.readyAt = time.monotonic() - 1
    with patch.object(window, "send", return_value=True) as sender:
        window.tick()
        assert window.current == 1 and window.moving and not window.pending
        assert all(not command.startswith("get ") for call in sender.call_args_list for command in call.args[0])
        assert sender.call_count == 1
        assert sender.call_args.args[0][:2] == buildMovePair(window.controlIds[1], window.controlIds[window.incoming], window.durationMs)
    window.waitBox.setChecked(True)
    window.readyAt = time.monotonic() - 1
    with patch.object(window, "send", return_value=True) as sender:
        window.tick()
        assert list(window.pending) == ["position", "position"]
        assert sender.call_args.args[0] == [f"get reel{window.current}.y", f"get reel{window.incoming}.y"]
    window.pending.clear()
    window.pending.extend(["position", "position"])
    window.positions.clear()
    window.startedAt = time.monotonic()
    window.queryAt = window.startedAt
    window.queryCount = 1
    with patch.object(window, "send", return_value=True) as sender:
        window.receiveNumber(-470)
        assert sender.call_count == 0
        window.receiveNumber(10)
        assert window.queryCount == 2 and list(window.pending) == ["position", "position"]
        assert sender.call_count == 1
        window.queryPositions()
        assert sender.call_count == 1
        with patch.object(window, "finishMove") as finished:
            window.receiveNumber(-480)
            assert finished.call_count == 0
            window.receiveNumber(0)
            assert finished.call_count == 1
    window.pending.clear()
    window.startedAt = time.monotonic() - 5
    with patch.object(window, "fail") as failure, patch.object(window, "send") as sender:
        window.queryPositions()
        assert failure.call_count == 1 and sender.call_count == 0
    window.moving = False
    window.offline = True
    window.waitBox.setChecked(True)
    window.initializeScreen()
    window.flowBox.setChecked(True)
    with patch("continuous_motion.time.monotonic", return_value=100.0) as clock, patch.object(window, "send", return_value=True):
        window.startLottery()
        assert len(window.flow.jobs) == 2
        clock.return_value = 100.11
        window.tick()
        assert len(window.flow.jobs) == 3
        assert window.flow.jobs[window.flow.lead][0] > 800
    window.moving = False
    window.initializeScreen()
    with patch("continuous_motion.time.monotonic", return_value=100.0) as clock, patch.object(window, "send", return_value=True) as sender:
        window.startLottery()
        assert window.flow.active and window.moving
        assert all(job[1] == -480 for job in window.flow.jobs.values())
        for step in range(1, 1000):  # 模拟时钟步数，单位：10ms
            clock.return_value = 100 + step * 0.01
            if step == 100:
                window.chooseResult(4)
            window.tick()
            assert not window.pending
            if not window.flow.active:
                break
        assert not window.flow.active and not window.moving and window.current == 4
        commands = [command for call in sender.call_args_list for command in call.args[0] if command.startswith("move ")]  # 全部移动指令，无量纲
        assert len(commands) > 5
        assert all(int(command.split(",")[2]) >= 480 for command in commands[2:])
        assert all(int(command.split(",")[4]) == -480 for command in commands[:-1])
        assert int(commands[-1].split(",")[4]) == 0
    window.flowBox.setChecked(False)
    window.initializeScreen()
    window.flowBox.setChecked(True)
    for delayedY in (472, 479):  # 实机报告的延迟启动坐标，单位：px
        window.initializeScreen()
        window.offline = False
        with patch("continuous_motion.time.monotonic", return_value=100.0) as clock, patch.object(window, "send", return_value=True) as sender:
            window.startLottery()
            lead = window.flow.lead  # 延迟启动的前导控件下标，无量纲
            clock.return_value = 100.11
            window.queryAt = 100.105
            window.pending.append("flowY")
            window.receiveNumber(delayedY)
            assert window.flow.active and window.moving and len(window.flow.jobs) == 2
            assert window.flow.position(lead, clock.return_value) > 460
            assert sender.call_count == 1
            clock.return_value = 100.3
            window.queryAt = 100.295
            window.pending.append("flowY")
            window.receiveNumber(390)
            assert window.flow.active and len(window.flow.jobs) == 3 and sender.call_count == 2
            retiring = window.current  # 尚未确认退出的原始卡片下标，无量纲
            window.flow.retiring = retiring
            window.pending.append("flowRetire")
            window.receiveNumber(-470)
            assert retiring in window.flow.jobs and sender.call_count == 2
            window.flow.retiring = retiring
            window.pending.append("flowRetire")
            window.receiveNumber(-480)
            assert retiring not in window.flow.jobs and sender.call_count == 3
            clock.return_value = window.flow.leadDeadlineAt + 0.1
            with patch.object(window, "fail") as failure:
                window.flow.tick(clock.return_value)
                assert failure.call_count == 1 and not window.flow.active
        window.offline = True
    for result in range(COUNT):
        window.initializeScreen()
        window.offline = False
        with patch("continuous_motion.time.monotonic", return_value=100.0) as clock, patch.object(window, "send", return_value=True):
            window.startLottery()
            for step in range(1, 1200):  # 模拟真实查询分支的时钟步数，单位：10ms
                clock.return_value = 100 + step * 0.01
                if step == 100:
                    window.chooseResult(result)
                window.tick()
                if window.pending and window.pending[0] == "flowY":
                    window.receiveNumber(round(window.flow.position(window.flow.lead, clock.return_value)))
                elif window.pending and window.pending[0] == "flowEnd":
                    window.receiveNumber(0)
                elif window.pending and window.pending[0] == "flowRetire":
                    window.receiveNumber(round(window.flow.position(window.flow.retiring, clock.return_value)))
                if not window.flow.active:
                    break
            assert not window.flow.active and not window.moving and window.current == result
        window.offline = True
    window.flowBox.setChecked(False)
    window.initializeScreen()
    for target in range(COUNT):
        window.startLottery()
        assert window.moving
        window.chooseResult(target)
        window.chooseResult((target + 1) % COUNT)
        assert window.target == target
        for _ in range(8):
            if not window.moving:
                break
            window.readyAt = time.monotonic() - 1
            window.tick()
        assert window.current == target and window.state == "结果展示" and not window.moving

    window.offline = False
    window.pending.extend(["position", "position"])
    window.positions.clear()
    window.current = 0
    window.incoming = 1
    window.moving = True
    window.readyAt = time.monotonic() + 10
    window.state = "减速"
    window.target = 1
    window.stopAt = time.monotonic()
    # 数值中含连续FF，必须按8字节解析而不是简单按帧尾分割。
    frame = b"\x71" + struct.pack("<i", -480) + END  # 退出端点数值帧，单位：字节
    window.buffer.extend(frame[:6])
    window.readSerial()
    assert len(window.pending) == 2
    window.buffer.extend(frame[6:])
    window.readSerial()
    assert window.positions == [-480] and len(window.pending) == 1
    window.pending.clear()
    window.moving = False
    window.offline = True

    window.logBox.clear()
    window.initializeScreen()
    window.show()
    app.processEvents()
    window.timer.start()
    window.startLottery()
    QTest.qWait(250)
    window.chooseResult(4)
    QTest.qWait(5300)
    assert window.current == 4 and window.state == "结果展示"
    assert window.startButton.isEnabled() and not window.serial.isOpen()
    checkFrames(window)
    window.frameBox.setChecked(True)
    window.logBox.clear()
    window.initializeScreen()
    window.show()
    app.processEvents()
    window.grab().save(str(ROOT / "界面预览.png"))
    window.close()
    print("PASS: 同步逐帧模式18组结果、每帧边缘差0、位移不倒退、巡航后连续减速、帧确认防积压、最终y=0，以及原有回归检查。")


if __name__ == "__main__":
    main()
