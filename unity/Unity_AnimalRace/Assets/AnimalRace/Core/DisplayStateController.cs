using System;
using UnityEngine;

public sealed class DisplayStateController : MonoBehaviour
{
    public readonly NetworkRaceState Network = new NetworkRaceState();
    public readonly AttractPresentationState Attract=new AttractPresentationState();
    private readonly LinkedPresentationClock playbackClock = new LinkedPresentationClock();
    public bool GameplayPaused { get { return Network.Mode && Network.Paused; } }
    public float PresentationTime { get { return playbackClock.Sample(Time.unscaledTime, GameplayPaused); } }
    public bool RecoveredWin { get; private set; }
    private bool snapshotRecoveredWin;
    public float BetRequiredUntil { get; private set; }
    public bool BetRequiredVisible { get { return PresentationTime<BetRequiredUntil; } }
    public const float WinCollectPointsPerSecond = 10f;
    public const float WinCollectDoneHoldSeconds = 0.35f;
    public const float WinCollectFastDoneHoldSeconds = 0.75f;

    public Font uiFont;

    [SerializeField]
    private AndroidSerialService serialService;

    [SerializeField]
    private SerialDebugPanel debugPanel;

    [SerializeField]
    private bool showLegacyUi;

    private readonly GameProtocolParser parser = new GameProtocolParser();
    private DisplaySyncManager displaySync;
    private int[] bets = new int[AnimalCatalog.Count];
    private int[] odds = { 6, 5, 4, 3, 2, 1 };
    private readonly int[] winnerHistory = new int[10];
    private uint lastWinnerHistoryRound = uint.MaxValue;
    private const string WinnerHistoryKey = "AnimalRace.WinnerHistory.v2";
    private const string LegacyWinnerHistoryKey = "AnimalRace.WinnerHistory.v1";
    private bool subscribed;
    private float nextReadyAllowedAt;
    private ShowResultMessage deferredResult;
    private ProtocolMessage deferredPostResultMessage;
    private ProtocolMessage deferredPostCollectMessage;
    private bool racePresentationCompleted;
    private bool resultPresentationCompleted;
    private bool collectDonePresentationActive;
    private float collectDoneShownAt;
    private float collectPresentationStartedAt = -1f;

    public event Action DisplayChanged;
    public event Action<DisplaySnapshot> SnapshotChanged;

    public DisplayMode CurrentMode { get; private set; }
    public DisplayPhase CurrentPhase { get; private set; }
    public DisplayPhase ResumePhase { get; private set; }
    public DisplayPage CurrentPage { get; private set; }
    public uint CurrentSequence { get; private set; }
    public uint CurrentRound { get; private set; }
    public int Balance { get; private set; }
    public int Credit { get { return Balance; } }
    public int TotalBet { get; private set; }
    public int SelectedId { get; private set; }
    private int selectionFrame = -1, firstSelection, frameMoves;
    // Show at most one intermediate highlight. Never queue credits or bets.
    public int HighlightId {
        get { return selectionFrame == Time.frameCount && frameMoves == 2 ? firstSelection : SelectedId; }
    }
    public int WinnerId { get; private set; }
    public int PartnerId { get; private set; }
    public bool IsJackpot { get; private set; }
    public int WinPoints { get; private set; }
    public int WinTotalPoints { get; private set; }
    public int BetStepPoints { get; private set; }
    public bool AudioTimelineEnabled { get; private set; }
    public int AudioStage { get; private set; }
    private uint audioRaceSequence,audioRound;
    private int previousBonus;
    private readonly uint localBonusPreviewSeed=unchecked((uint)Guid.NewGuid().GetHashCode());
    private string lastBonusPreview="000000";
    public int LockedBonusDisplay { get; private set; }
    private float nextBonusRequest;
    public bool AudioPresentationDone { get { return !AudioTimelineEnabled || AudioStage>=3; } }
    public int BonusPoints { get; private set; }
    public bool BonusActive { get; private set; }
    public int RaceIntroMilliseconds { get; private set; }
    private float bonusShownAt=-100f;
    private uint bonusAnimatedRound=uint.MaxValue;
    public float BonusElapsed { get { return Mathf.Max(0f,PresentationTime-bonusShownAt); } }
    public bool FinalLionOddsVisible { get { return ShouldShowFinalLionOdds(BonusActive,CurrentPage,BonusElapsed); } }
    public decimal LionPayoutOdds { get { return odds[0]+(bets[0]>0?(decimal)BonusPoints/bets[0]:0m); } }
    public static bool ShouldShowFinalLionOdds(bool active,DisplayPage page,float elapsed) {
        return active && ((page==DisplayPage.Result && elapsed>=JackpotPresentation.RollSeconds) ||
            page==DisplayPage.WinReady || page==DisplayPage.WinCollecting);
    }
    public int VisualResultWin { get {
        return BonusActive && CurrentPage==DisplayPage.Result
        ? JackpotPresentation.VisualWin(WinTotalPoints,BonusPoints,BonusElapsed):WinPoints; } }
    public string VisualBonusDigits { get {
        if((CurrentPage==DisplayPage.Idle || CurrentPage==DisplayPage.Betting) && (!Network.Mode || Network.Phase==1)) {
            if(Network.Mode) {
                if(Network.Connected)
                    lastBonusPreview=BonusPreview.Sample(Network.Round,Network.BonusPreviewMilliseconds(Time.unscaledTime));
            } else {
                // Bound the cosmetic clock before converting to milliseconds.
                int ms=Mathf.FloorToInt((PresentationTime%120000f)*1000f);
                lastBonusPreview=BonusPreview.Sample(localBonusPreviewSeed,ms);
            }
            return lastBonusPreview;
        }
        if(BonusActive && (CurrentPage==DisplayPage.WinReady || CurrentPage==DisplayPage.WinCollecting))
            return BonusPoints.ToString("D6");
        if(AudioTimelineEnabled && BonusActive && CurrentPage==DisplayPage.Result && AudioStage<2) return previousBonus.ToString("D6");
        return BonusActive && CurrentPage==DisplayPage.Result
        ? JackpotPresentation.Digits(BonusPoints,BonusElapsed):
        (Network.Mode && Network.Phase>=3 && Network.BonusDisplay>0?Network.BonusDisplay:LockedBonusDisplay).ToString("D6"); } }
    private void ApplyBonus(SequencedProtocolMessage message,bool result,bool recovered) {
        if(!message.HasBonusJournal) { BonusActive=false; return; }
        BonusActive=message.BonusActive;
        LockedBonusDisplay=message.BonusDisplay;
        previousBonus=LockedBonusDisplay;
        BonusPoints=message.BonusPoints;
        if(result && BonusActive && bonusAnimatedRound!=CurrentRound) {
            bonusAnimatedRound=CurrentRound;
            if(recovered) bonusShownAt=-100f;
            else if(!AudioTimelineEnabled) bonusShownAt=PresentationTime;
            else if(AudioStage<2) bonusShownAt=float.PositiveInfinity;
        }
    }
    public int PayoutCoins { get; private set; }
    public int PayoutDoneCoins { get; private set; }
    public int Remainder { get; private set; }
    public int RaceDurationMilliseconds { get; private set; }
    public int ResultDurationMilliseconds { get; private set; }
    public int CollectRemainingMilliseconds { get; private set; }
    public int CollectDelta { get; private set; }
    public string CollectSource { get; private set; }
    public bool CollectActive { get; private set; }
    public bool CollectFastFinished { get; private set; }
    public int ResultOdds { get; private set; }
    public string ResultStatus { get; private set; }
    public bool PayoutComplete { get; private set; }
    public string SettingItem { get; private set; }
    public string SettingValue { get; private set; }
    public string SettingMinimum { get; private set; }
    public string SettingMaximum { get; private set; }
    public int SettingIndex { get; private set; }
    public int SettingTotal { get; private set; }
    public int FaultCode { get; private set; }
    public string FaultDetail { get; private set; }
    public bool FaultRecoverable { get; private set; }
    public string LastRawLine { get; private set; }
    public string LastError { get; private set; }
    public string DeviceInfo { get; private set; }
    public string SettingInfo { get; private set; }
    public string FaultInfo { get; private set; }
    public bool HandshakeComplete { get; private set; }
    public bool IsStandbyDemo { get; private set; }
    public readonly MachineSettingsClient Machine = new MachineSettingsClient();
    public int ReadySendCount { get; private set; }
    public DisplaySnapshot CurrentSnapshot { get; private set; }

    public bool ShowLegacyUi
    {
        get { return showLegacyUi; }
        set { showLegacyUi = value; }
    }

    public AndroidSerialService SerialService
    {
        get { return serialService; }
        set
        {
            serialService = value;
            if (displaySync == null)
            {
                displaySync = new DisplaySyncManager(serialService);
            }
            else
            {
                displaySync.SetSerialService(serialService);
            }
        }
    }

    public SerialDebugPanel DebugPanel
    {
        get { return debugPanel; }
        set { debugPanel = value; }
    }

    public int[] Bets { get { return (int[])bets.Clone(); } }
    public int GetBet(int index) { return bets[Mathf.Clamp(index,0,bets.Length-1)]; }
    public int GetOdds(int index) { return odds[Mathf.Clamp(index,0,odds.Length-1)]; }
    public void CopyDisplayArrays(int[] targetBets,int[] targetOdds,int[] targetHistory) {
        Array.Copy(bets,targetBets,bets.Length);Array.Copy(odds,targetOdds,odds.Length);
        Array.Copy(winnerHistory,targetHistory,winnerHistory.Length);
    }
    public int[] Odds { get { return (int[])odds.Clone(); } }
    public int[] WinnerHistory { get { return (int[])winnerHistory.Clone(); } }
    public string WinnerName { get { return AnimalCatalog.GetName(WinnerId); } }

    private void LoadWinnerHistory()
    {
        Array.Clear(winnerHistory,0,winnerHistory.Length);
        lastWinnerHistoryRound=uint.MaxValue;
        bool legacyHistory = !PlayerPrefs.HasKey(WinnerHistoryKey) && PlayerPrefs.HasKey(LegacyWinnerHistoryKey);
        string[] saved = PlayerPrefs.GetString(legacyHistory ? LegacyWinnerHistoryKey : WinnerHistoryKey, "").Split(',');
        uint savedRound;
        if (saved.Length == winnerHistory.Length + 1 && uint.TryParse(saved[0], out savedRound))
        {
            lastWinnerHistoryRound = savedRound;
            for (int i = 0; i < winnerHistory.Length; i++)
            {
                int id;
                if (int.TryParse(saved[i + 1], out id) && AnimalCatalog.IsValidId(id))
                    winnerHistory[legacyHistory ? winnerHistory.Length - 1 - i : i] = id;
            }
        }
    }
    private void Awake()
    {
        LoadWinnerHistory();
        CurrentMode = DisplayMode.Boot;
        CurrentPhase = DisplayPhase.Unknown;
        ResumePhase = DisplayPhase.Unknown;
        CurrentPage = DisplayPage.Loading;
        SelectedId = 1; BetStepPoints=10;
        LastRawLine = "等待协议消息";
        LastError = string.Empty;
        DeviceInfo = "等待 hello / FULL_STATE V3.1";
        SettingInfo = string.Empty;
        FaultInfo = string.Empty;
        ResultStatus = string.Empty;
        CollectSource = string.Empty;
        SettingItem = string.Empty;
        SettingValue = string.Empty;
        SettingMinimum = string.Empty;
        SettingMaximum = string.Empty;
        FaultDetail = string.Empty;
        RaceDurationMilliseconds = 15000;
        ResultDurationMilliseconds = 3000;

        if (serialService == null)
        {
            serialService = FindObjectOfType<AndroidSerialService>();
        }
        if (debugPanel == null)
        {
            debugPanel = FindObjectOfType<SerialDebugPanel>();
        }
        displaySync = new DisplaySyncManager(serialService);
        PublishSnapshot();
    }

    private void Start()
    {
        SubscribeToSerial();
        if (serialService != null && serialService.IsOpen)
        {
            BeginHandshake();
        }
    }

    private void Update()
    {
        if(GameplayPaused) return;
        if(AudioTimelineEnabled && BonusActive && AudioStage==2 && BonusElapsed>=JackpotPresentation.RollSeconds && PresentationTime>=nextBonusRequest) {
            nextBonusRequest=float.PositiveInfinity; SendAudioEvent(4,0);
        }
        if (collectDonePresentationActive && IsWinCollectPresentationComplete(PresentationTime))
        {
            CompleteWinTransferPresentation(CurrentRound);
        }
    }

    private bool IsWinCollectPresentationComplete(float now)
    {
        if (CollectFastFinished)
        {
            return now - collectDoneShownAt >= WinCollectFastDoneHoldSeconds;
        }

        float startedAt = collectPresentationStartedAt >= 0f
            ? collectPresentationStartedAt
            : collectDoneShownAt;
        return now - startedAt >= GetWinCollectVisualDurationSeconds(WinTotalPoints) &&
               now - collectDoneShownAt >= WinCollectDoneHoldSeconds;
    }

    public static float GetWinCollectVisualDurationSeconds(int winPoints)
    {
        return Mathf.Max(0, winPoints) / WinCollectPointsPerSecond;
    }

    private void SubscribeToSerial()
    {
        if (!subscribed && serialService != null)
        {
            serialService.OnLineReceived += ProcessSerialLine;
            serialService.OnConnectionChanged += HandleConnectionChanged;
            subscribed = true;
        }
    }

    private void HandleConnectionChanged(bool open)
    {
        Attract.Reset();
        Machine.Reset();
        HandshakeComplete = false;
        if (open)
        {
            BeginHandshake();
        }
    }

    private void ProcessSerialLine(string rawLine)
    {
        ProcessRawLine(rawLine);
    }

    public bool ProcessRawLine(string rawLine)
    {
        if(rawLine!=null && rawLine.StartsWith("ATTRACT:",StringComparison.Ordinal)) {
            if(Network.Mode) return false;
            bool accepted=Attract.Process(rawLine);
            if(accepted && Attract.Phase>0) IsStandbyDemo=false;
            return accepted;
        }
        if(rawLine!=null && rawLine.StartsWith("AUDIO_STATE:",StringComparison.Ordinal)) return ProcessAudioState(rawLine);
        if(rawLine=="UI:RECOVERY=1" || rawLine=="UI:RECOVERY=0") {
            RecoveredWin=rawLine.EndsWith("=1",StringComparison.Ordinal) || (snapshotRecoveredWin && WinPoints>0);
            return true;
        }
        if(rawLine=="UI:BET_REQUIRED") { BetRequiredUntil=PresentationTime+1.5f; return true; }
        if(rawLine!=null && rawLine.StartsWith("N:",StringComparison.Ordinal)) {
            bool accepted=Network.Process(rawLine);
            if(accepted && Network.Mode) Attract.Reset();
            if(accepted) playbackClock.Sample(Time.unscaledTime,GameplayPaused);
            return accepted;
        }
        EnsureDisplaySync();
        Machine.Send = SendMachineCommand;
        if (MachineSettingsClient.IsFrame(rawLine))
        {
            bool accepted = Machine.Process(rawLine);
            if(accepted && rawLine.StartsWith("UC:",StringComparison.Ordinal))
                ApplyUpgradeClear(Machine.UpgradeUid,Machine.UpgradeRelease);
            if (accepted && rawLine.StartsWith("D:v=1,p=2,", StringComparison.Ordinal))
            {
                // The archived pool must not overwrite the last BONUS.
                PublishSnapshot();
            }
            return accepted;
        }
        ProtocolMessage message;
        string error;
        if (!parser.TryParse(rawLine, out message, out error))
        {
            LastError = error;
            if (debugPanel != null)
            {
                debugPanel.AddError("Protocol: " + error + " | " + rawLine);
            }
            Debug.LogWarning("Protocol parse failed: " + error + " | " + rawLine);
            return false;
        }

        LastError = string.Empty;
        if (message is ShowBettingMessage && rawLine.StartsWith("Q1:", StringComparison.Ordinal)) {
            var quick = (ShowBettingMessage)message;
            if (!HandshakeComplete || (CurrentPage == DisplayPage.Betting && CurrentRound == quick.Round &&
                unchecked((int)(quick.Sequence - CurrentSequence)) <= 0)) return false;
        }
        LastRawLine = message.RawLine;
        var demoRace=message as ShowRaceMessage; var demoResult=message as ShowResultMessage;
        bool demo=(demoRace!=null && demoRace.IsDemo) || (demoResult!=null && demoResult.IsDemo);
        var sequencedPresentation=message as SequencedProtocolMessage;
        bool shouldApply = (!demo || (!Network.Mode && Attract.AcceptsDemo(sequencedPresentation.Sequence))) &&
            (displaySync == null || displaySync.ShouldApply(message));
        bool deferred = shouldApply && TryDeferUntilRaceCompletes(message);
        if (shouldApply && !deferred)
        {
            ApplyMessage(message);
        }

        if (message.Command == ProtocolCommand.Hello)
        {
            Machine.Reset();
            bool wasComplete = HandshakeComplete;
            HandshakeComplete = false;
            SendUnityReady(wasComplete);
        }
        else if (message.Command == ProtocolCommand.FullState)
        {
            HandshakeComplete = true;
            if (serialService != null && serialService.IsOpen) SendMachineCommand("FAST_BET:1");
        }

        if (displaySync != null)
        {
            displaySync.Acknowledge(message);
        }

        if (shouldApply && !deferred)
        {
            PublishSnapshot();
        }
        return true;
    }

    private bool TryDeferResultLegacy(ProtocolMessage message)
    {
        ShowResultMessage result = message as ShowResultMessage;
        if (result == null || CurrentPage != DisplayPage.Race || result.Round != CurrentRound)
        {
            return false;
        }

        deferredResult = result;
        DeviceInfo = "比赛动画进行中，结果已缓存";
        return true;
    }

    private bool TryDeferUntilRaceCompletes(ProtocolMessage message)
    {
        ShowResultMessage incomingResult = message as ShowResultMessage;
        if (IsStandbyDemo && (incomingResult == null || !incomingResult.IsDemo))
        {
            // Coin/service/paid-game authority always interrupts an attract-mode presentation.
            return false;
        }

        ShowResultMessage result = incomingResult;
        if (result != null && CurrentPage == DisplayPage.Race && result.Round == CurrentRound)
        {
            if (racePresentationCompleted)
            {
                return false;
            }

            deferredResult = result;
            DeviceInfo = "Race presentation active; result buffered";
            return true;
        }

        if ((CurrentPage == DisplayPage.Race ||
             (CurrentPage == DisplayPage.Result && racePresentationCompleted &&
              !resultPresentationCompleted)) &&
            IsPostResultTransitionForCurrentRound(message))
        {
            deferredPostResultMessage = message;
            DeviceInfo = "Timed presentation active; next page buffered";
            return true;
        }

        if (collectDonePresentationActive &&
            IsPostResultTransitionForCurrentRound(message))
        {
            deferredPostCollectMessage = message;
            DeviceInfo = "Win collect result active; next page buffered";
            return true;
        }

        return false;
    }

    private bool IsPostResultTransitionForCurrentRound(ProtocolMessage message)
    {
        ShowBettingMessage betting = message as ShowBettingMessage;
        if (betting != null)
        {
            return betting.Round == CurrentRound;
        }

        ShowIdleMessage idle = message as ShowIdleMessage;
        if (idle != null)
        {
            return idle.Round == CurrentRound;
        }

        ShowWinReadyMessage winReady = message as ShowWinReadyMessage;
        return winReady != null && winReady.Round == CurrentRound;
    }

    public bool CompleteRacePresentation(uint round)
    {
        racePresentationCompleted = true;
        if (deferredResult == null || deferredResult.Round != round)
        {
            return false;
        }

        ShowResultMessage result = deferredResult;
        deferredResult = null;
        ApplyResult(result);
        PublishSnapshot();
        return true;
    }

    public bool CompleteResultPresentation(uint round)
    {
        if (CurrentPage != DisplayPage.Result || CurrentRound != round)
        {
            return false;
        }

        resultPresentationCompleted = true;
        if (deferredPostResultMessage == null)
        {
            return false;
        }

        ProtocolMessage nextMessage = deferredPostResultMessage;
        deferredPostResultMessage = null;
        ApplyMessage(nextMessage);
        PublishSnapshot();
        return true;
    }

    public bool CompleteWinTransferPresentation(uint round)
    {
        if (!collectDonePresentationActive || CurrentRound != round)
        {
            return false;
        }

        collectDonePresentationActive = false;
        if (deferredPostCollectMessage != null)
        {
            ProtocolMessage nextMessage = deferredPostCollectMessage;
            deferredPostCollectMessage = null;
            ApplyMessage(nextMessage);
        }
        else if(Network.Mode && Network.Participating && Network.Phase>=4)
        {
            CurrentPhase=DisplayPhase.WinWaitStart; CurrentPage=DisplayPage.WinReady;
            CollectActive=false; CollectFastFinished=true;
        }
        else
        {
            CurrentPhase = Balance > 0 ? DisplayPhase.Betting : DisplayPhase.Idle;
            CurrentPage = Balance > 0 ? DisplayPage.Betting : DisplayPage.Idle;
            ClearRoundDisplay();
        }

        PublishSnapshot();
        return true;
    }

    public bool BeginHandshake()
    {
        EnsureDisplaySync();
        HandshakeComplete = false;
        return SendUnityReady(true);
    }

    public bool SendMachineCommand(string line)
    {
        return HandshakeComplete && serialService != null && serialService.SendText(line + "\r\n");
    }

    private bool SendUnityReady(bool force)
    {
        float now = Time.realtimeSinceStartup;
        if (!force && now < nextReadyAllowedAt)
        {
            return false;
        }
        if (displaySync == null || !displaySync.SendUnityReady())
        {
            return false;
        }
        ReadySendCount++;
        nextReadyAllowedAt = now + 0.25f;
        DeviceInfo = "UNITY_READY V3.1 已发送，等待 FULL_STATE";
        return true;
    }

    private void EnsureDisplaySync()
    {
        if (displaySync == null)
        {
            displaySync = new DisplaySyncManager(serialService);
        }
    }

    private void BeginAudio(SequencedProtocolMessage message,uint sequence,bool recovered)
    {
        AudioTimelineEnabled=message.HasAudioTimeline;
        if(audioRaceSequence!=sequence || audioRound!=CurrentRound) {
            previousBonus=BonusPoints; AudioStage=0; bonusShownAt=float.PositiveInfinity;
        }
        audioRaceSequence=sequence; audioRound=CurrentRound;
        if(recovered && (CurrentPhase==DisplayPhase.WaitResultOver || CurrentPhase==DisplayPhase.WinWaitStart || CurrentPhase==DisplayPhase.WinCollecting)) AudioStage=3;
    }
    public bool SendAudioEvent(int id,int value)
    {
        return SendMachineCommand("AUDIO_EVENT:seq="+audioRaceSequence+",round="+audioRound+",id="+id+",v="+value);
    }
    private bool ProcessAudioState(string line)
    {
        string[] fields=line.Substring(12).Split(',');
        uint seq=0,round=0; int stage=-1,normal=-1;
        if(fields.Length!=4) return false;
        foreach(string field in fields) {
            string[] pair=field.Split('='); if(pair.Length!=2) return false;
            switch(pair[0]) {
                case "seq": if(!uint.TryParse(pair[1],out seq)) return false; break;
                case "round": if(!uint.TryParse(pair[1],out round)) return false; break;
                case "normal": if(!int.TryParse(pair[1],out normal)) return false; break;
                case "stage": if(!int.TryParse(pair[1],out stage)) return false; break;
                default:return false;
            }
        }
        if(!AudioTimelineEnabled || seq!=audioRaceSequence || round!=audioRound || seq==0 || normal<0 || stage<0 || stage>3) return false;
        // Sound stages are one-shot notifications, not an ACK/retry exchange.
        if(stage<=AudioStage) return true;
        if(AudioStage<2 && stage>=2) { bonusShownAt=PresentationTime; nextBonusRequest=0f; }
        AudioStage=stage; PublishSnapshot(); return true;
    }

    private void ApplyMessage(ProtocolMessage message)
    {
        var sequenced=message as SequencedProtocolMessage;
        if(sequenced!=null && sequenced.BetStepPoints>0) BetStepPoints=sequenced.BetStepPoints;
        switch (message.Command)
        {
            case ProtocolCommand.Hello: ApplyHello((HelloMessage)message); break;
            case ProtocolCommand.FullState: ApplyFullState((FullStateMessage)message); break;
            case ProtocolCommand.ShowIdle: ApplyIdle((ShowIdleMessage)message); break;
            case ProtocolCommand.ShowBetting: ApplyBetting((ShowBettingMessage)message); break;
            case ProtocolCommand.BalanceUpdate: ApplyBalanceUpdate((BalanceUpdateMessage)message); break;
            case ProtocolCommand.ShowRace: ApplyRace((ShowRaceMessage)message); break;
            case ProtocolCommand.ShowResult: ApplyResult((ShowResultMessage)message); break;
            case ProtocolCommand.ShowWinReady: ApplyWinReady((ShowWinReadyMessage)message); break;
            case ProtocolCommand.WinTransferUpdate: ApplyWinTransferUpdate((WinTransferUpdateMessage)message); break;
            case ProtocolCommand.WinTransferDone: ApplyWinTransferDone((WinTransferDoneMessage)message); break;
            case ProtocolCommand.ShowSetting: ApplySetting((ShowSettingMessage)message); break;
            case ProtocolCommand.ShowPayout: ApplyPayout((ShowPayoutMessage)message); break;
            case ProtocolCommand.ShowPayoutProgress: ApplyPayoutProgress((ShowPayoutProgressMessage)message); break;
            case ProtocolCommand.ShowPayoutDone: ApplyPayoutDone((ShowPayoutDoneMessage)message); break;
            case ProtocolCommand.ShowFault: ApplyFault((ShowFaultMessage)message); break;
        }
    }

    private void ApplyHello(HelloMessage message)
    {
        Attract.Reset();
        DeviceInfo = message.RawLine == "hello"
            ? "收到 H743 hello"
            : "设备 " + message.DeviceId + "  固件 " + message.Firmware + "  协议 V" + message.ProtocolVersion;
    }

    private void ApplyFullState(FullStateMessage message)
    {
        selectionFrame = -1;
        bool liveRound = !IsStandbyDemo && CurrentRound == message.Round &&
            (CurrentPage == DisplayPage.Race || CurrentPage == DisplayPage.Result ||
             CurrentPage == DisplayPage.WinReady || CurrentPage == DisplayPage.WinCollecting ||
             (CurrentPage == DisplayPage.Setting && (ResumePhase == DisplayPhase.WaitRaceOver ||
              ResumePhase == DisplayPhase.WaitResultOver || ResumePhase == DisplayPhase.WinWaitStart ||
              ResumePhase == DisplayPhase.WinCollecting)));
        bool pendingResult = message.Phase == "WAIT_RESULT_OVER" ||
            message.Phase == "WIN_WAIT_START" || message.Phase == "WIN_COLLECTING" ||
            (message.Mode == "SETTING" && (message.ResumePhase == "WAIT_RESULT_OVER" ||
             message.ResumePhase == "WIN_WAIT_START" || message.ResumePhase == "WIN_COLLECTING"));
        // Android can restart without the MCU reboot marker. The snapshot owns the debt.
        snapshotRecoveredWin = message.WinRemaining > 0 && pendingResult && (snapshotRecoveredWin || !liveRound);
        RecoveredWin = message.WinRemaining > 0 && pendingResult && (RecoveredWin || snapshotRecoveredWin);
        deferredResult = null;
        deferredPostResultMessage = null;
        deferredPostCollectMessage = null;
        racePresentationCompleted = false;
        resultPresentationCompleted = false;
        collectDonePresentationActive = false;
        IsStandbyDemo = false;
        CurrentMode = ParseMode(message.Mode);
        CurrentPhase = ParsePhase(message.Phase);
        ResumePhase = ParsePhase(message.ResumePhase);
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        Balance = message.Credit;
        TotalBet = message.TotalBet;
        SelectedId = message.SelectedId;
        bets = (int[])message.Bets.Clone();
        odds = (int[])message.Odds.Clone();
        WinnerId = message.WinnerId;
        PartnerId = message.PartnerId;
        IsJackpot = message.IsJackpot;
        WinTotalPoints = message.WinTotal;
        WinPoints = message.WinRemaining;
        BeginAudio(message,message.RaceSequence,true);
        RaceIntroMilliseconds=message.HasBonusJournal?message.IntroRemaining:0;
        ApplyBonus(message,CurrentPhase==DisplayPhase.WaitResultOver,true);
        PayoutCoins = message.PayoutTarget;
        PayoutDoneCoins = message.PayoutDone;
        Remainder = message.Credit;
        PayoutComplete = message.PayoutTarget > 0 && message.PayoutDone >= message.PayoutTarget;
        CollectActive = message.CollectActive;
        CollectRemainingMilliseconds = message.CollectRemainingMilliseconds;
        FaultCode = message.FaultCode;
        FaultDetail = message.FaultCode == 0 ? string.Empty : "fault_" + message.FaultCode;
        FaultInfo = message.FaultCode == 0 ? string.Empty : "故障码 " + message.FaultCode;

        if (CurrentPhase == DisplayPhase.WaitRaceOver && message.RaceSequence != 0U)
        {
            CurrentSequence = message.RaceSequence;
            RaceDurationMilliseconds = message.RaceRemainingMilliseconds > 0
                ? Mathf.Max(1,message.RaceRemainingMilliseconds-RaceIntroMilliseconds)
                : RaceDurationMilliseconds;
        }
        else if (CurrentPhase == DisplayPhase.WaitResultOver && message.ResultSequence != 0U)
        {
            CurrentSequence = message.ResultSequence;
            ResultDurationMilliseconds = message.ResultRemainingMilliseconds > 0
                ? message.ResultRemainingMilliseconds
                : ResultDurationMilliseconds;
        }
        else if (CurrentPhase == DisplayPhase.WinCollecting && message.CollectSequence != 0U)
        {
            CurrentSequence = message.CollectSequence;
        }

        CurrentPage = message.FaultCode == 0
            ? PageFromModeAndPhase(CurrentMode, CurrentPhase)
            : DisplayPage.Fault;
        DeviceInfo = "FULL_STATE V3.2 已同步，SEQ " + message.Sequence;
    }

    private void ApplyIdle(ShowIdleMessage message)
    {
        RecoveredWin=snapshotRecoveredWin=false;
        deferredResult = null;
        deferredPostResultMessage = null;
        deferredPostCollectMessage = null;
        racePresentationCompleted = false;
        resultPresentationCompleted = false;
        collectDonePresentationActive = false;
        IsStandbyDemo = false;
        CurrentMode = DisplayMode.Run;
        CurrentPhase = DisplayPhase.Idle;
        CurrentPage = DisplayPage.Idle;
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        Balance = message.Credit;
        WinTotalPoints = message.LastWin;
        WinPoints = message.WinRemaining;
        ClearRoundDisplay();
    }

    private void ApplyBetting(ShowBettingMessage message)
    {
        int frame = Time.frameCount;
        if (CurrentPage != DisplayPage.Betting || CurrentRound != message.Round ||
            TotalBet != message.TotalBet || Balance != message.Credit) {
            selectionFrame = -1;
        } else if (SelectedId != message.SelectedId) {
            if (selectionFrame != frame) {
                selectionFrame = frame;
                firstSelection = message.SelectedId;
                frameMoves = 0;
            }
            frameMoves++;
        }
        RecoveredWin=snapshotRecoveredWin=false;
        deferredResult = null;
        deferredPostResultMessage = null;
        deferredPostCollectMessage = null;
        racePresentationCompleted = false;
        resultPresentationCompleted = false;
        collectDonePresentationActive = false;
        IsStandbyDemo = false;
        CurrentMode = DisplayMode.Run;
        CurrentPhase = DisplayPhase.Betting;
        CurrentPage = DisplayPage.Betting;
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        Balance = message.Credit;
        TotalBet = message.TotalBet;
        SelectedId = message.SelectedId;
        bets = (int[])message.Bets.Clone();
        odds = (int[])message.Odds.Clone();
        WinnerId = 0;
        PartnerId = 0;
        IsJackpot = false;
        WinTotalPoints = 0;
        WinPoints = 0;
        CollectActive = false;
    }

    private void ApplyBalanceUpdate(BalanceUpdateMessage message)
    {
        // A coin pulse must not restart the animation or change its completion sequence.
        if(CurrentPhase!=DisplayPhase.WaitRaceOver && CurrentPhase!=DisplayPhase.WaitResultOver)
            CurrentSequence = message.Sequence;
        if (message.Round != 0U)
        {
            CurrentRound = message.Round;
        }
        Balance = message.Credit;
        WinPoints = message.Win;
        CollectDelta = message.Delta;
        CollectSource = message.Source;
    }

    private void ApplyRace(ShowRaceMessage message)
    {
        RecoveredWin=snapshotRecoveredWin=false;
        deferredResult = null;
        deferredPostResultMessage = null;
        deferredPostCollectMessage = null;
        racePresentationCompleted = false;
        resultPresentationCompleted = false;
        collectDonePresentationActive = false;
        IsStandbyDemo = message.IsDemo;
        CurrentMode = DisplayMode.Run;
        CurrentPhase = DisplayPhase.WaitRaceOver;
        CurrentPage = DisplayPage.Race;
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        WinnerId = message.WinnerId;
        PartnerId = message.PartnerId;
        IsJackpot = message.IsJackpot;
        BeginAudio(message,message.Sequence,false);
        RaceIntroMilliseconds=message.HasBonusJournal?message.IntroRemaining:(message.PartnerId>0?15024:0);
        ApplyBonus(message,false,false);
        RaceDurationMilliseconds = message.DurationMilliseconds;
        bets = (int[])message.Bets.Clone();
        odds = (int[])message.Odds.Clone();
    }

    private void ApplyResult(ShowResultMessage message)
    {
        resultPresentationCompleted = false;
        IsStandbyDemo = message.IsDemo;
        CurrentMode = DisplayMode.Run;
        CurrentPhase = DisplayPhase.WaitResultOver;
        CurrentPage = DisplayPage.Result;
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        WinnerId = message.WinnerId;
        PartnerId = message.PartnerId;
        IsJackpot = message.IsJackpot;
        WinTotalPoints = message.WinTotal;
        WinPoints = message.WinRemaining;
        Balance = message.Credit;
        ResultStatus = message.Result;
        ResultOdds = message.Odds;
        AudioTimelineEnabled=message.HasAudioTimeline;
        ApplyBonus(message,true,false);
        ResultDurationMilliseconds = message.DurationMilliseconds;
        if (!message.IsDemo)
        {
            RecordWinner(message.Round, message.WinnerId);
        }
    }

    private void ApplyUpgradeClear(string uid,uint release)
    {
        string key="AnimalRace.UpgradeClear."+uid;
        uint previous;uint.TryParse(PlayerPrefs.GetString(key,"0"),out previous);
        string active=PlayerPrefs.GetString("AnimalRace.UpgradeDevice","");
        if(release<=previous && active==uid) return;
        ClearWinnerHistory();
        PlayerPrefs.SetString(key,Math.Max(previous,release).ToString());
        PlayerPrefs.SetString("AnimalRace.UpgradeDevice",uid);PlayerPrefs.Save();
    }

    public void ClearWinnerHistory()
    {
        Array.Clear(winnerHistory,0,winnerHistory.Length);
        lastWinnerHistoryRound=uint.MaxValue;
        PlayerPrefs.DeleteKey(WinnerHistoryKey);
        PlayerPrefs.DeleteKey(LegacyWinnerHistoryKey);
        PlayerPrefs.Save();
        PublishSnapshot();
    }

    private void RecordWinner(uint round, int winnerId)
    {
        if (!AnimalCatalog.IsValidId(winnerId) || round == lastWinnerHistoryRound)
        {
            return;
        }

        for (int index = winnerHistory.Length - 1; index > 0; index--)
        {
            winnerHistory[index] = winnerHistory[index - 1];
        }

        winnerHistory[0] = winnerId;
        lastWinnerHistoryRound = round;
        string saved = round.ToString();
        foreach (int id in winnerHistory) saved += "," + id;
        PlayerPrefs.SetString(WinnerHistoryKey, saved);
        PlayerPrefs.DeleteKey(LegacyWinnerHistoryKey);
        PlayerPrefs.Save();
    }

    private void ApplyWinReady(ShowWinReadyMessage message)
    {
        IsStandbyDemo = false;
        deferredPostCollectMessage = null;
        collectDonePresentationActive = false;
        CurrentMode = DisplayMode.Run;
        CurrentPhase = DisplayPhase.WinWaitStart;
        CurrentPage = DisplayPage.WinReady;
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        WinPoints = message.Win;
        if (WinTotalPoints < message.Win)
        {
            WinTotalPoints = message.Win;
        }
        Balance = message.Credit;
        CollectActive = false;
        CollectFastFinished = false;
        collectPresentationStartedAt = -1f;
    }

    private void ApplyWinTransferUpdate(WinTransferUpdateMessage message)
    {
        IsStandbyDemo = false;
        deferredPostCollectMessage = null;
        collectDonePresentationActive = false;
        CurrentMode = DisplayMode.Run;
        CurrentPhase = DisplayPhase.WinCollecting;
        CurrentPage = DisplayPage.WinCollecting;
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        WinPoints = message.Win;
        Balance = message.Credit;
        CollectDelta = message.Delta;
        CollectSource = message.Source;
        CollectActive = true;
        CollectFastFinished = false;
        if (collectPresentationStartedAt < 0f)
        {
            collectPresentationStartedAt = PresentationTime;
        }
    }

    private void ApplyWinTransferDone(WinTransferDoneMessage message)
    {
        RecoveredWin=snapshotRecoveredWin=false;
        IsStandbyDemo = false;
        CurrentMode = DisplayMode.Run;
        CurrentPhase = DisplayPhase.WinCollecting;
        CurrentPage = DisplayPage.WinCollecting;
        CurrentSequence = message.Sequence;
        CurrentRound = message.Round;
        WinPoints = message.Win;
        Balance = message.Credit;
        CollectActive = false;
        CollectFastFinished = message.Fast;
        collectDonePresentationActive = true;
        collectDoneShownAt = PresentationTime;
        if (!message.Fast && collectPresentationStartedAt < 0f)
        {
            collectPresentationStartedAt = collectDoneShownAt;
        }
    }

    private void ApplySetting(ShowSettingMessage message)
    {
        IsStandbyDemo = false;
        if (CurrentMode != DisplayMode.Setting)
        {
            ResumePhase = CurrentPhase;
        }
        CurrentMode = DisplayMode.Setting;
        CurrentPage = DisplayPage.Setting;
        CurrentSequence = message.Sequence;
        SettingIndex = message.Index;
        SettingTotal = message.Total;
        SettingItem = message.Item;
        SettingValue = message.Value;
        SettingMinimum = message.Minimum;
        SettingMaximum = message.Maximum;
        if (!string.IsNullOrEmpty(message.ResumePhase))
        {
            ResumePhase = ParsePhase(message.ResumePhase);
        }
        SettingInfo = message.Item + " = " + message.Value + "  范围 " + message.Minimum + " - " + message.Maximum;
    }

    private void ApplyPayout(ShowPayoutMessage message)
    {
        if(CurrentSequence!=0 && unchecked((int)(message.Sequence-CurrentSequence))<0) return;
        ClearPayoutFault(); CurrentMode=DisplayMode.Run;
        IsStandbyDemo = false;
        CurrentPhase = DisplayPhase.Payout;
        CurrentPage = DisplayPage.Payout;
        CurrentSequence = message.Sequence;
        Balance = message.BalanceBefore;
        PayoutCoins = message.Coins;
        PayoutDoneCoins = 0;
        Remainder = message.Remainder;
        PayoutComplete = false;
    }

    private void ApplyPayoutProgress(ShowPayoutProgressMessage message)
    {
        if(CurrentSequence!=0 && unchecked((int)(message.Sequence-CurrentSequence))<0) return;
        ClearPayoutFault(); CurrentMode=DisplayMode.Run;
        IsStandbyDemo = false;
        CurrentPhase = DisplayPhase.Payout;
        CurrentPage = DisplayPage.Payout;
        CurrentSequence = message.Sequence;
        PayoutCoins = message.Target;
        PayoutDoneCoins = message.Done;
        Remainder = message.Remainder;
        if(message.HasCredit) Balance=message.Credit;
        PayoutComplete = message.Done >= message.Target;
    }

    private void ApplyPayoutDone(ShowPayoutDoneMessage message)
    {
        if(CurrentSequence!=0 && unchecked((int)(message.Sequence-CurrentSequence))<0) return;
        ClearPayoutFault(); CurrentMode=DisplayMode.Run; CurrentPhase=DisplayPhase.Payout;
        IsStandbyDemo = false;
        CurrentPage = DisplayPage.Payout;
        CurrentSequence = message.Sequence;
        PayoutCoins = message.Coins;
        PayoutDoneCoins = message.Coins;
        Balance = message.Credit;
        Remainder = message.Credit;
        PayoutComplete = true;
    }
    private void ClearPayoutFault()
    {
        if(FaultCode!=2 && FaultCode!=3) return;
        FaultCode=0; FaultDetail=FaultInfo=string.Empty;
    }

    private void ApplyFault(ShowFaultMessage message)
    {
        IsStandbyDemo = false;
        CurrentMode = DisplayMode.Fault;
        CurrentPage = DisplayPage.Fault;
        CurrentSequence = message.Sequence;
        FaultCode = message.Code;
        FaultDetail = message.Detail;
        FaultRecoverable = message.Recoverable;
        FaultInfo = "故障 " + message.Code + "：" + message.Detail;
    }

    private void ClearRoundDisplay()
    {
        TotalBet = 0;
        SelectedId = 1;
        WinnerId = 0;
        PartnerId = 0;
        IsJackpot = false;
        bets = new int[AnimalCatalog.Count];
    }

    private void PublishSnapshot()
    {
        CurrentSnapshot = new DisplaySnapshot(
            CurrentMode, CurrentPhase, ResumePhase, CurrentPage, CurrentSequence,
            CurrentRound, Balance, WinTotalPoints, WinPoints, BonusPoints, TotalBet,
            SelectedId, WinnerId, bets, odds, CollectActive,
            CollectRemainingMilliseconds, FaultCode);

        Action<DisplaySnapshot> snapshotChanged = SnapshotChanged;
        if (snapshotChanged != null)
        {
            snapshotChanged(CurrentSnapshot);
        }
        Action changed = DisplayChanged;
        if (changed != null)
        {
            changed();
        }
    }

    private static DisplayMode ParseMode(string mode)
    {
        switch ((mode ?? string.Empty).ToUpperInvariant())
        {
            case "SETTING": return DisplayMode.Setting;
            case "FAULT": return DisplayMode.Fault;
            case "SERVICE": return DisplayMode.Service;
            case "BOOT": return DisplayMode.Boot;
            default: return DisplayMode.Run;
        }
    }

    private static DisplayPhase ParsePhase(string phase)
    {
        switch ((phase ?? string.Empty).ToUpperInvariant())
        {
            case "IDLE": return DisplayPhase.Idle;
            case "BETTING": return DisplayPhase.Betting;
            case "RACE_PREPARE": return DisplayPhase.RacePrepare;
            case "WAIT_RACE_OVER": return DisplayPhase.WaitRaceOver;
            case "RESULT":
            case "RESULT_PREPARE": return DisplayPhase.ResultPrepare;
            case "WAIT_RESULT_OVER": return DisplayPhase.WaitResultOver;
            case "WIN_WAIT_START": return DisplayPhase.WinWaitStart;
            case "WIN_COLLECTING": return DisplayPhase.WinCollecting;
            case "ROUND_RESET": return DisplayPhase.RoundReset;
            case "PAYOUT": return DisplayPhase.Payout;
            case "TICKET": return DisplayPhase.Ticket;
            default: return DisplayPhase.Unknown;
        }
    }

    private static DisplayPage PageFromModeAndPhase(DisplayMode mode, DisplayPhase phase)
    {
        if (mode == DisplayMode.Setting) return DisplayPage.Setting;
        if (mode == DisplayMode.Fault) return DisplayPage.Fault;
        switch (phase)
        {
            case DisplayPhase.Idle: return DisplayPage.Idle;
            case DisplayPhase.Betting:
            case DisplayPhase.RacePrepare:
            case DisplayPhase.RoundReset: return DisplayPage.Betting;
            case DisplayPhase.WaitRaceOver: return DisplayPage.Race;
            case DisplayPhase.ResultPrepare:
            case DisplayPhase.WaitResultOver: return DisplayPage.Result;
            case DisplayPhase.WinWaitStart: return DisplayPage.WinReady;
            case DisplayPhase.WinCollecting: return DisplayPage.WinCollecting;
            case DisplayPhase.Payout: return DisplayPage.Payout;
            default: return DisplayPage.Loading;
        }
    }

    private void OnGUI()
    {
        if (!showLegacyUi)
        {
            return;
        }
        GUI.Box(new Rect(8f, 8f, 430f, 100f), string.Empty);
        GUI.Label(new Rect(20f, 18f, 400f, 24f), "V3.1 " + CurrentMode + " / " + CurrentPhase);
        GUI.Label(new Rect(20f, 44f, 400f, 24f), "CREDIT " + Balance + "  WIN " + WinPoints + "  ROUND " + CurrentRound);
        GUI.Label(new Rect(20f, 70f, 400f, 24f), DeviceInfo + (string.IsNullOrEmpty(LastError) ? string.Empty : "  ERR " + LastError));
    }

    private void OnDestroy()
    {
        if (subscribed && serialService != null)
        {
            serialService.OnLineReceived -= ProcessSerialLine;
            serialService.OnConnectionChanged -= HandleConnectionChanged;
        }
        subscribed = false;
    }
}
