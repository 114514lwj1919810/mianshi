import time
from collections import deque


## @brief  生成无变量依赖的帧处理确认指令，沿用0x71定长数值返回格式
# @param frameId 确认序号，范围：1~2147483647，无量纲
# @retval str 可发送给屏幕的printh指令，指令本身仍需三个FF终止字节
def buildFrameAck(frameId):
    if not 1 <= frameId <= 2147483647:
        raise ValueError("确认序号超出范围")
    frame = bytes([0x71]) + frameId.to_bytes(4, "little") + b"\xff\xff\xff"  # 屏幕处理本帧后返回的完整数值帧，单位：字节
    return "printh " + " ".join(f"{byte:02X}" for byte in frame)


class FrameMotion:
    ## @brief  建立共用滚动偏移的逐帧控制器，不在单张入框处结束运动
    # @param self 当前控制器，无量纲
    # @param owner 提供串口和界面的主窗口，无量纲
    # @retval None
    def __init__(self, owner):
        self.owner = owner  # 主窗口，无量纲
        self.active = False  # 逐帧模式运行标志，无量纲
        self.route = deque()  # 当前、下一张及已规划结果下标，无量纲
        self.distance = 0.0  # 累计滚动距离，单位：px
        self.crossed = 0  # 已跨过的卡片边界数，单位：个
        self.speed = 0.0  # 当前连续速度，单位：px/s
        self.cruiseSpeed = 800.0  # 巡航速度，单位：px/s
        self.phase = "run"  # run为加速巡航，stop为整体减速，无量纲
        self.phaseTime = 0.0  # 本阶段逻辑时间，单位：s
        self.lastFrameAt = 0.0  # 上帧发送时刻，单位：s
        self.stopDuration = 5.0  # 减速逻辑时长，单位：s
        self.stopStart = 0.0  # 减速起点，单位：px
        self.stopDistance = 0.0  # 减速总位移，单位：px
        self.startSpeed = 0.0  # 减速初始速度，单位：px/s
        self.frameId = 0  # 串口帧确认序号，无量纲
        self.finalPending = False  # 最终画面等待确认标志，无量纲
        self.drawn = set()  # 上帧实际参与绘制的控件下标，无量纲
        self.fpsAt = 0.0  # 刷新率统计起点，单位：s
        self.fpsFrames = 0  # 刷新率统计帧数，单位：帧

    ## @brief  选取不与当前邻接卡片重复的下一张
    # @param self 当前控制器，无量纲
    # @retval int 卡片下标，范围：0~8
    def pickCard(self):
        pool = [index for index in range(9) if index not in self.route and index not in self.owner.recentCards]  # 可用卡片下标，无量纲
        if not pool:
            pool = [index for index in range(9) if index != self.route[-1]]
        if self.owner.randomBox.isChecked():
            return self.owner.rng.choice(pool)
        return min(pool, key=lambda index: (index - self.route[-1]) % 9)

    ## @brief  返回当前两张卡片的精确相邻坐标
    # @param self 当前控制器，无量纲
    # @retval list 卡片下标和纵坐标组成的列表，单位：px
    def poses(self):
        offset = max(0, min(479, round(self.distance - self.crossed * 480)))  # 当前卡片内部滚动偏移，单位：px
        if len(self.route) == 1:
            return [(self.route[0], 0)]
        return [(self.route[0], -offset), (self.route[1], 480 - offset)]

    ## @brief  从当前静止卡片开始整体加速，无运行时图片加载
    # @param self 当前控制器，无量纲
    # @retval None
    def start(self):
        owner = self.owner  # 主窗口，无量纲
        owner.flow.active = False
        owner.flow.jobs.clear()
        owner.stripRoute.clear()
        self.active = True
        self.route = deque([owner.current])
        self.route.append(self.pickCard())
        self.distance = 0
        self.crossed = 0
        self.speed = 0
        self.cruiseSpeed = 480000 / owner.speedBox.value()
        self.phase = "run"
        self.phaseTime = 0
        self.frameId = 0
        self.finalPending = False
        self.drawn = set(range(9))
        self.lastFrameAt = time.monotonic()
        self.fpsAt = self.lastFrameAt
        self.fpsFrames = 0
        owner.pending.clear()
        owner.pendingBoundary = None
        owner.target = None
        owner.abortRequested = False
        owner.moving = True
        owner.state = "同步坐标 · 加速"
        owner.incoming = self.route[1]
        owner.log(f"同步坐标滚动开始：巡航{owner.speedBox.value()}ms/张，{owner.fpsBox.value()}fps上限。两张图共用偏移，帧内边缘差为0。")
        self.render()
        owner.updateControls()

    ## @brief  用三次位移曲线规划整体减速和固定结果，保留已可见的下一张
    # @param self 当前控制器，无量纲
    # @param target 结果下标，范围：0~8
    # @param duration 减速逻辑时长，范围：0.4~8，单位：s
    # @retval None
    def choose(self, target, duration):
        if not self.active or self.phase == "stop":
            return
        owner = self.owner  # 主窗口，无量纲
        remaining = (self.crossed + 1) * 480 - self.distance  # 到下一完整入框边界的剩余位移，单位：px
        ideal = self.speed * duration / 2  # 与当前速度匹配的理想减速距离，单位：px
        candidates = [count for count in range(1, 31) if (count != 1 or target == self.route[1]) and remaining + (count - 1) * 480 >= self.speed * duration / 3]  # 可保证位置不倒退的边界数量，无量纲
        preferred = [count for count in candidates if remaining + (count - 1) * 480 <= self.speed * duration * 2 / 3]  # 可连续减速的候选边界数量，无量纲
        count = owner.rng.choice(preferred) if preferred else min(candidates, key=lambda value: abs(remaining + (value - 1) * 480 - ideal))  # 减速过程中经过的图片边界数量，无量纲
        route = [self.route[0], self.route[1]]  # 已经可见的两张卡片，无量纲
        if count > 1:
            for _ in range(count - 2):
                pool = [index for index in range(9) if index not in route[-2:] and index != target]  # 不重复相邻卡片和目标的陪跑候选，无量纲
                route.append(owner.rng.choice(pool))
            route.append(target)
        self.route = deque(route)
        self.stopStart = self.distance
        self.stopDistance = remaining + (count - 1) * 480
        self.startSpeed = self.speed
        self.stopDuration = duration
        self.phaseTime = 0
        self.phase = "stop"
        self.lastFrameAt = time.monotonic()
        owner.target = target
        owner.stopAt = self.lastFrameAt
        owner.state = "同步坐标 · 连续减速"
        owner.log(f"锁定结果{target + 1}，整体减速{duration:.1f}秒，经过{count}张：" + " → ".join(str(index + 1) for index in route[1:]))
        owner.updateControls()

    ## @brief  完成当前下一张后减速停下
    # @param self 当前控制器，无量纲
    # @retval None
    def halt(self):
        if self.phase == "stop":
            return
        remaining = (self.crossed + 1) * 480 - self.distance  # 当前剩余移动距离，单位：px
        self.choose(self.route[1], max(0.4, min(1.2, 2 * remaining / max(1, self.speed))))
        self.owner.abortRequested = True
        self.owner.updateControls()

    ## @brief  更新整体位移；卡片边界只换引用，不停止或重启动画
    # @param self 当前控制器，无量纲
    # @param now 当前单调时刻，单位：s
    # @retval None
    def tick(self, now):
        if not self.active or self.owner.pending or self.finalPending:
            return
        elapsed = now - self.lastFrameAt  # 距离上帧的主机时间，单位：s
        if elapsed < 1 / self.owner.fpsBox.value():
            return
        self.lastFrameAt = now
        self.phaseTime += min(elapsed, 0.04)
        finished = False  # 逻辑轨迹是否已到最终结果，无量纲
        if self.phase == "run":
            progress = min(1.0, self.phaseTime)  # 一秒加速阶段的进度，无量纲
            self.speed = self.cruiseSpeed * (3 * progress ** 2 - 2 * progress ** 3)
            self.distance = self.cruiseSpeed * (progress ** 3 - progress ** 4 / 2 + max(0, self.phaseTime - 1))
            self.owner.state = "同步坐标 · 巡航" if progress == 1 else "同步坐标 · 加速"
        else:
            progress = min(1.0, self.phaseTime / self.stopDuration)  # 整体减速进度，无量纲
            c = self.startSpeed * self.stopDuration  # 三次位移曲线的一次项系数，单位：px
            b = 3 * self.stopDistance - 2 * c  # 三次位移曲线的二次项系数，单位：px
            a = c - 2 * self.stopDistance  # 三次位移曲线的三次项系数，单位：px
            self.distance = self.stopStart + a * progress ** 3 + b * progress ** 2 + c * progress
            self.speed = max(0, (3 * a * progress ** 2 + 2 * b * progress + c) / self.stopDuration)
            finished = progress == 1
        while self.distance >= (self.crossed + 1) * 480 - 0.000001:
            self.route.popleft()
            self.crossed += 1
            self.owner.current = self.route[0]
            self.owner.recentCards.append(self.route[0])
            if self.phase == "run":
                self.route.append(self.pickCard())
        self.finalPending = finished
        self.render()

    ## @brief  将同一偏移算出的两张坐标放入一帧，等待帧处理确认以防命令积压
    # @param self 当前控制器，无量纲
    # @retval None
    def render(self):
        owner = self.owner  # 主窗口，无量纲
        poses = self.poses()  # 本帧卡片下标及精确相邻坐标，单位：px
        visible = {index for index, y in poses}  # 本帧有效控件下标集合，无量纲
        commands = ["ref_stop"]  # 暂停自动刷新后批量改坐标，无量纲
        for index in sorted(self.drawn - visible):
            commands.append(f"reel{index}.x={1000 + index * 500}")
        for index, y in poses:
            if index not in self.drawn or self.frameId == 0:
                commands.append(f"reel{index}.x=160")
            commands.append(f"reel{index}.y={y}")
        commands.append("ref_star")
        self.frameId += 1
        if not owner.offline:
            commands.append(buildFrameAck(self.frameId))
            owner.pending.append("frameAck")
            owner.queryAt = time.monotonic()
        self.drawn = visible
        if not owner.send(commands):
            self.active = False
            return
        self.fpsFrames += 1
        now = time.monotonic()  # 本次帧提交时刻，单位：s
        if now - self.fpsAt >= 1:
            owner.timingLabel.setText(f"主机提交 {self.fpsFrames / (now - self.fpsAt):.1f}fps；相邻边缘差0px；慢时放慢逻辑时间，不积压旧帧。")
            owner.stateLabel.setText(owner.state)
            self.fpsAt = now
            self.fpsFrames = 0
        if owner.offline and self.finalPending:
            self.finish()

    ## @brief  确认屏幕已经处理本帧，最终帧确认后展示结果
    # @param self 当前控制器，无量纲
    # @param frameId 屏幕返回的帧序号，无量纲
    # @retval None
    def acknowledge(self, frameId):
        if not self.active:
            return
        if frameId != self.frameId:
            self.owner.fail(f"同步滚动帧序号不一致：收到{frameId}，期待{self.frameId}。")
            return
        if self.finalPending:
            self.finish()

    ## @brief  最终画面处理完成后结束抽奖
    # @param self 当前控制器，无量纲
    # @retval None
    def finish(self):
        owner = self.owner  # 主窗口，无量纲
        self.active = False
        owner.current = self.route[0]
        owner.incoming = owner.current
        owner.moving = False
        owner.state = "结果展示"
        elapsed = time.monotonic() - owner.stopAt  # 实际主机停止耗时，单位：s
        owner.detailLabel.setText(f"结果{owner.current + 1}\n{'离线演示' if owner.offline else '最终帧已处理'}\n停止耗时 {elapsed:.3f} 秒")
        owner.log(f"同步坐标滚动结束，结果{owner.current + 1}，实际停止{elapsed:.3f}秒。")
        owner.updateControls()
