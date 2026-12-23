import time


class ContinuousMotion:
    ## @brief  创建匀速穿屏调度器，卡片经过中央时不结束move任务
    # @param self 当前调度器，无量纲
    # @param owner 提供串口、界面和结果选择的主窗口，无量纲
    # @retval None
    def __init__(self, owner):
        self.owner = owner  # 主窗口，无量纲
        self.active = False  # 连续穿屏模式是否运行，无量纲
        self.jobs = {}  # 控件下标到起点、终点、开始时刻和时长的映射，单位：px、px、s、ms
        self.lead = 0  # 最后加入流水线的卡片下标，无量纲
        self.final = None  # 已安排在中央结束的结果卡片下标，无量纲
        self.travelMs = 600  # 移动一个卡片间距所需时间，单位：ms
        self.nextLeadQueryAt = 0.0  # 下一次允许查询前导卡片的时刻，单位：s
        self.leadDeadlineAt = 0.0  # 前导卡片进度查询的绝对超时时刻，单位：s
        self.finalDeadlineAt = 0.0  # 最终结果的绝对确认截止时刻，单位：s
        self.retiring = None  # 正在确认是否完全退出的控件下标，无量纲
        self.retireAfter = {}  # 各退出候选下一次允许确认的时刻，单位：s

    ## @brief  计算一张已发卡片在主机时间轴上的估计位置
    # @param self 当前调度器，无量纲
    # @param index 卡片下标，必须存在于jobs，无量纲
    # @param now 当前单调时刻，单位：s
    # @retval float 估计纵坐标，单位：px
    def position(self, index, now):
        startY, endY, startedAt, durationMs = self.jobs[index]  # 移动参数，单位：px、px、s、ms
        progress = min(1.0, max(0.0, (now - startedAt) * 1000 / durationMs))  # 本段完成比例，无量纲
        return startY + (endY - startY) * progress

    ## @brief  用实际回读坐标校准预览时间轴，估计值不作为判错或回收依据
    # @param self 当前调度器，无量纲
    # @param index 已存在的控件下标，无量纲
    # @param value 实际纵坐标，单位：px
    # @param sampledAt 坐标估计采样时刻，单位：s
    # @retval None
    def syncPosition(self, index, value, sampledAt):
        startY, endY, startedAt, durationMs = self.jobs[index]  # 原始运动参数，单位：px、px、s、ms
        progress = min(1.0, max(0.0, (startY - value) / (startY - endY)))  # 回读坐标对应进度，无量纲
        self.jobs[index] = (startY, endY, sampledAt - progress * durationMs / 1000, durationMs)

    ## @brief  保留当前卡片，先启动一个退出任务和一个穿过中央的长任务
    # @param self 当前调度器，无量纲
    # @retval None
    def start(self):
        owner = self.owner  # 主窗口，无量纲
        self.active = True
        self.final = None
        self.jobs.clear()
        self.retireAfter.clear()
        self.retiring = None
        self.nextLeadQueryAt = 0
        self.travelMs = owner.speedBox.value()
        owner.target = None
        owner.stopAt = 0
        owner.abortRequested = False
        owner.pendingBoundary = None
        owner.pending.clear()
        owner.brake.clear()
        owner.stripRoute.clear()
        owner.cardBag.clear()
        incoming = owner.nextCard()  # 首张从下方进入的卡片下标，无量纲
        commands = []  # 起始布局和成对移动指令，无量纲
        for index in range(9):
            if index != owner.current:
                commands.extend([f"reel{index}.x={1000 + index * 500}", f"reel{index}.y=0"])
        commands.extend([
            f"move {owner.controlIds[owner.current]},160,0,160,-480,0,{self.travelMs}",
            f"move {owner.controlIds[incoming]},160,480,160,-480,0,{2 * self.travelMs}",
        ])
        wireMs = owner.wireMs(sum(len(command) + 3 for command in commands))  # 全包理论线路时长，单位：ms
        startedAt = time.monotonic() + (0 if owner.offline else wireMs / 1000)  # 移动估计开始时刻，单位：s
        self.jobs[owner.current] = (0, -480, startedAt, self.travelMs)
        self.jobs[incoming] = (480, -480, startedAt, 2 * self.travelMs)
        self.lead = incoming
        self.leadDeadlineAt = startedAt + 2 * self.travelMs / 1000 + 3
        owner.incoming = incoming
        owner.moving = True
        owner.state = "连续穿屏（匀速）"
        owner.timingLabel.setText("提前在屏幕外接入下一张；经过中央不结束move。")
        if not owner.send(commands):
            self.active = False
            return
        owner.log(f"连续穿屏开始：{self.travelMs}ms/张，移动任务终点在y=-480。此模式优先匀速顺滑，暂不加减速。")
        owner.updateControls()

    ## @brief  查询前导卡片的实际进度，退出控件经回读确认后才回收
    # @param self 当前调度器，无量纲
    # @param now 当前单调时刻，单位：s
    # @retval None
    def tick(self, now):
        owner = self.owner  # 主窗口，无量纲
        if owner.pending:
            return
        if self.final is not None:
            job = self.jobs[self.final]  # 最终结果任务，单位：px、px、s、ms
            if now > self.finalDeadlineAt:
                owner.fail("连续穿屏结果没有到位，已停止调度。")
                self.active = False
                return
            if now >= job[2] + job[3] / 1000 + 0.005:
                if owner.offline:
                    self.finish()
                    return
                owner.pending.append("flowEnd")
                owner.queryAt = now
                owner.send([f"get reel{self.final}.y"])
            return
        if now > self.leadDeadlineAt:
            owner.fail("连续穿屏进度长时间没有完成，已停止续发。")
            self.active = False
            return
        if now >= self.nextLeadQueryAt and self.position(self.lead, now) <= 400:
            if owner.offline:
                self.receive(round(self.position(self.lead, now)), "flowY")
            else:
                owner.pending.append("flowY")
                owner.queryAt = now
                owner.send([f"get reel{self.lead}.y"])
            return
        for index, job in list(self.jobs.items()):
            if index != self.lead and now > max(job[2] + job[3] / 1000 + 0.15, self.retireAfter.get(index, 0)):
                self.retiring = index
                if owner.offline:
                    self.receive(round(self.position(index, now)), "flowRetire")
                else:
                    owner.pending.append("flowRetire")
                    owner.queryAt = now
                    owner.send([f"get reel{index}.y"])
                return

    ## @brief  根据前导卡片实测坐标，在屏幕外提前接入下一张，或者确认最终结果
    # @param self 当前调度器，无量纲
    # @param value 前导或结果卡片纵坐标，单位：px
    # @param purpose 查询目的，flowY为提前接入、flowEnd为结果确认、flowRetire为退出确认
    # @retval None
    def receive(self, value, purpose):
        if not self.active:
            return
        owner = self.owner  # 主窗口，无量纲
        now = time.monotonic()  # 本次回复处理时刻，单位：s
        roundTripMs = 0 if owner.offline else (now - owner.queryAt) * 1000  # 位置查询往返时间，单位：ms
        sampledAt = now - roundTripMs / 2000  # 坐标估计采样时刻，单位：s
        if purpose == "flowRetire":
            index = self.retiring  # 本次退出确认对象下标，无量纲
            self.retiring = None
            if index not in self.jobs or index == self.lead:
                return
            if value == -480:
                del self.jobs[index]
                self.retireAfter.pop(index, None)
                if not owner.send([f"reel{index}.x={1000 + index * 500}"]):
                    self.active = False
            else:
                self.syncPosition(index, value, sampledAt)
                self.retireAfter[index] = now + 0.1
            return
        if purpose == "flowEnd":
            if value == 0:
                self.finish()
            else:
                self.syncPosition(self.final, value, sampledAt)
            return
        velocity = 480 / self.travelMs  # 所有在途卡片的共同速度，单位：px/ms
        if not -480 <= value <= self.jobs[self.lead][0] + 8:
            owner.fail(f"收到超出当前运动范围的坐标：reel{self.lead}.y={value}。")
            self.active = False
            return
        self.syncPosition(self.lead, value, sampledAt)
        if value > 400:
            self.nextLeadQueryAt = now + min(0.05, max(0.005, (value - 400) / velocity / 2000))
            return
        startY = round(value + 480 - velocity * (roundTripMs / 2 + (0 if owner.offline else owner.wireMs(35))))  # 按当前波特率估算短命令传输并补偿接入坐标，单位：px
        if startY < 480:
            owner.fail("提前接入已错过屏幕外区域，停止续发以免出现大黑缝。")
            self.active = False
            return
        pool = [index for index in range(9) if index not in self.jobs]  # 没有尚未结束任务的可用控件下标，无量纲
        if not pool:
            owner.fail("没有空闲卡片，停止连续穿屏。")
            self.active = False
            return
        stopping = owner.abortRequested or (owner.target in pool and now + startY / velocity / 1000 >= owner.stopDeadline - 0.15)  # 是否安排最终结果，无量纲
        if stopping:
            selected = owner.target if owner.target in pool else owner.rng.choice(pool)  # 最终进入中央的控件下标，无量纲
            self.final = selected
            self.finalDeadlineAt = now + startY / velocity / 1000 + 3
            owner.target = selected
            endY = 0  # 只有最终结果在中央结束，单位：px
            owner.state = "连续穿屏 → 结果"
        else:
            pool = [index for index in pool if index != owner.target]
            selected = owner.rng.choice(pool) if owner.randomBox.isChecked() else min(pool, key=lambda index: (index - self.lead) % 9)  # 随机或顺序选中的空闲控件下标，无量纲
            endY = -480  # 普通卡片完整退出才结束任务，单位：px
        durationMs = round((startY - endY) / velocity)  # 与其他卡片保持相同速度的移动时间，单位：ms
        command = f"move {owner.controlIds[selected]},160,{startY},160,{endY},0,{durationMs}"  # 单张提前接入指令，无量纲
        wireMs = 0 if owner.offline else owner.wireMs(len(command) + 3)  # 这条指令的理论线路时长，单位：ms
        self.jobs[selected] = (startY, endY, now + wireMs / 1000, durationMs)
        self.lead = selected
        self.nextLeadQueryAt = 0
        self.leadDeadlineAt = now + durationMs / 1000 + 3
        owner.incoming = selected
        if not owner.send([command]):
            self.active = False
            return
        owner.detailLabel.setText(f"连续匀速 {self.travelMs}ms/张\n提前在y={startY}接入卡片{selected + 1}\n只让最终结果停在中央")
        owner.updateControls()

    ## @brief  完成最终结果显示，其他普通卡片均已退出
    # @param self 当前调度器，无量纲
    # @retval None
    def finish(self):
        owner = self.owner  # 主窗口，无量纲
        self.active = False
        owner.current = self.final
        owner.incoming = self.final
        owner.moving = False
        owner.state = "结果展示"
        elapsed = time.monotonic() - owner.stopAt if owner.stopAt else 0  # 选择结果后的主机耗时，单位：s
        owner.detailLabel.setText(f"结果 {self.final + 1}\n{'离线估算' if owner.offline else '屏幕已确认到位'}\n停止耗时 {elapsed:.3f} 秒")
        owner.log(f"连续穿屏结束，结果{self.final + 1}，停止耗时{elapsed:.3f}秒。")
        self.jobs.clear()
        owner.updateControls()
