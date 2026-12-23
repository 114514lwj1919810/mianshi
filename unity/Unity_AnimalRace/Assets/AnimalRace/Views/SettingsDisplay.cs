using UnityEngine;
using System;

public sealed partial class SettingsDisplay : MonoBehaviour
{
    private const float LogicalWidth = 640f;
    private const float LogicalHeight = 480f;
    public const string AndroidRelease = "12140010";

    private enum SettingsPage
    {
        Root, BranchMenu, BranchParameters, BranchAccount, LinkTimes,
        SingleMenu, SingleParameters1, SingleParameters2, SingleAccount,
        ReportConfirm, MaintenanceConfirm, SystemPassword, SystemSettings, SystemValueEditor, Advanced, LockReport, LockSettings, DataView, Prize, ProbabilityDetails, Audio
    }

    private enum SystemValueTarget
    {
        MachineNumber, Formula, Password, LockMinutes, LockCoins
    }

    private static readonly string[] RootItems = { "品种选择", "分机设置", "单机设置", "数据查看", "操作模式", "【退出】" };
    private static readonly string[] BranchItems = { "参数调整", "查帐", "报账归零", "联机时间", "【退出】" };
    private static readonly string[] SingleItems = { "参数调整1", "参数调整2", "查帐", "报帐", "系统设置", "出奖设置", "硬件设置", "清账", "恢复出厂", "【退出】" };
    private static readonly string[] SystemItems = { "运行时间", "打码设置", "机台号码", "计算公式", "系统密码", "保存并退出", "不保存退出" };
    private static readonly string[] LockItems = { "打码方式", "打码时间", "盈利币数", "保存", "返回" };

    private static readonly string[] BranchParameterItems =
    {
        "分机号码", "音量设置", "投退币器类型",
        "恢复默认值", "保存并退出", "不保存退出"
    };

    private static readonly string[] Parameter1Items =
    {
        "投币比例", "难度设置", "彩票比例", "狮子最大押注", "其他最大押注",
        "当前押分档位", "恢复默认值", "保存并退出", "不保存退出"
    };

    private static readonly string[] Parameter2Items =
    {
        "音量设置", "倍数选择", "投退币器类型",
        "恢复默认值", "保存并退出", "不保存退出"
    };

    private static readonly string[] Difficulties = { "很容易", "容易", "简单", "困难", "死难" };
    private static readonly string[] AcceptorTypes = { "常开型", "常闭型" };
    private static readonly string[] AcceptorSources = { "12P插座", "娱乐麻将接口" };
    private static readonly int[] CoinPoints = { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
    private static readonly int[] MinimumBets = { 1, 10, 50 };

    [SerializeField] private DisplayStateController displayController;
    [SerializeField] private Font uiFont;
    [SerializeField] private Texture2D titleAtlas;
    [SerializeField] private Texture2D cursorArtwork;
    [SerializeField] private Texture2D navigationHints;
    [SerializeField] private Texture2D confirmHints;
    [SerializeField] private Texture2D singleMachineMenuAtlas;
    [SerializeField] private Texture2D parameterLabelsAtlas;
    [SerializeField] private Texture2D accountLabelsAtlas;
    [SerializeField] private Texture2D passwordPanelArtwork;
    [SerializeField] private Texture2D systemLabelsAtlas;

    private bool localMenuVisible;
    private SettingsPage currentPage;
    private int selectedRow;
    private int dataPage;
    private int selectedAdjustmentDirection = -1;
    private bool reportYes;
    private readonly int[] passwordDigits = new int[8];
    private readonly bool[] passwordDigitTouched = new bool[8];
    private int passwordCursor;
    private bool passwordError;
    private int maintenanceAction;
    private bool maintenanceYes;
    private readonly int[] lockDigits = new int[8];
    private int lockCursor;
    private readonly int[] editorDigits = new int[8];
    private int editorDigitCount;
    private int editorCursor;
    private SystemValueTarget editorTarget;

    private int machineMode, branchNumber, branchVolume, branchType, branchSource;
    private int coinPointIndex, difficultyIndex, ticketCoins, lionMaxBet, otherMaxBet, minimumBetIndex;
    private int singleVolume, multiplierIndex, singleType, singleSource;
    private int systemMachineNumber, systemFormula, systemPassword;
    private int lockModeDraft, lockMinutesDraft, lockCoinsDraft;
    private float nextLockRefresh;

    private Texture2D whiteTexture, backgroundTexture, panelTexture, idlePillTexture, selectedPillTexture;
    private Texture2D leftArrowTexture, rightArrowTexture;
    private GUIStyle menuStyle, valueStyle, titleNumberStyle, hintStyle, smallStyle;

    public DisplayStateController DisplayController { get { return displayController; } set { displayController = value; } }
    public Font UiFont { get { return uiFont; } set { uiFont = value; } }
    public Texture2D TitleAtlas { get { return titleAtlas; } set { titleAtlas = value; } }
    public Texture2D CursorArtwork { get { return cursorArtwork; } set { cursorArtwork = value; } }
    public Texture2D NavigationHints { get { return navigationHints; } set { navigationHints = value; } }
    public Texture2D ConfirmHints { get { return confirmHints; } set { confirmHints = value; } }
    public Texture2D SingleMachineMenuAtlas { get { return singleMachineMenuAtlas; } set { singleMachineMenuAtlas = value; } }
    public Texture2D ParameterLabelsAtlas { get { return parameterLabelsAtlas; } set { parameterLabelsAtlas = value; } }
    public Texture2D AccountLabelsAtlas { get { return accountLabelsAtlas; } set { accountLabelsAtlas = value; } }
    public Texture2D PasswordPanelArtwork { get { return passwordPanelArtwork; } set { passwordPanelArtwork = value; } }
    public Texture2D SystemLabelsAtlas { get { return systemLabelsAtlas; } set { systemLabelsAtlas = value; } }

    public bool IsVisible { get { return displayController != null && displayController.CurrentPage == DisplayPage.Setting; } }
    public bool LocalMenuVisible { get { return localMenuVisible; } }
    public bool ShouldRender { get { return IsVisible || localMenuVisible ||
        (Device != null && Device.HasLockState && Device.Lock.Locked); } }
    public int SelectedRow { get { return selectedRow; } }
    public string CurrentMenuName { get { return currentPage.ToString(); } }
    public bool ParameterArrowFocus { get { return false; } }
    public bool AdjustmentFocus { get { return false; } }
    public int SelectedAdjustmentDirection { get { return selectedAdjustmentDirection; } }
    public const int DefaultSystemPassword = 39425100;
    public static int RecoveredVideoPageCount { get { return 11; } }
    public string ItemName { get { return displayController == null ? string.Empty : displayController.SettingItem; } }
    public string Detail { get { return "[上下][AB]移动  [左右][CD]修改  [开始]确定"; } }

    private void Awake()
    {
        if (displayController == null) displayController = FindObjectOfType<DisplayStateController>();
        BindDevice();
        LoadValues();
    }

    public void OpenLocalMenu() { BindDevice(); if (Device != null) Device.Request("SERVICE_ENTER", ""); }
    public void OpenBranchMachineMenu() { Open(SettingsPage.BranchMenu, 0); }
    public void OpenBranchParameterAdjustment() { Open(SettingsPage.BranchParameters, 0); }
    public void OpenBranchAccount() { OpenLiveAccount(SettingsPage.BranchAccount); }
    public void OpenSingleMachineMenu() { Open(SettingsPage.SingleMenu, 0); }
    public void OpenParameterAdjustmentOne() { Open(SettingsPage.SingleParameters1, 0); }
    public void OpenParameterAdjustmentTwo() { Open(SettingsPage.SingleParameters2, 0); }
    public void OpenSingleAccount() { OpenLiveAccount(SettingsPage.SingleAccount); }
    private void OpenDataView() {
        dataPage=0; Open(SettingsPage.DataView,0);
        if(Device!=null && Device.HasSettings) Device.SelectAccount(Device.Values[22]);
    }
    public void OpenReportConfirmation()
    {
        Open(SettingsPage.LockReport, 0);
        if (Device != null && Device.Send != null) Device.Send("LOCK_GET");
    }
    public void OpenSystemPassword()
    {
        passwordCursor = 0;
        passwordError = false;
        for (int i = 0; i < passwordDigits.Length; i++)
        {
            passwordDigits[i] = 0;
            passwordDigitTouched[i] = false;
        }
        Open(SettingsPage.SystemPassword, 4);
    }
    public void OpenSystemSettingsPreview() { Open(SettingsPage.SystemSettings, 0); }

    private void Open(SettingsPage page, int row)
    {
        if(page==SettingsPage.LockReport && currentPage!=SettingsPage.LockReport && Device!=null) {
            Device.NewReportSnapshot(); Array.Clear(lockDigits,0,lockDigits.Length); lockCursor=0;
        }
        if((currentPage==SettingsPage.SingleAccount || currentPage==SettingsPage.BranchAccount) &&
           page!=currentPage && Device!=null && Device.HasSettings)
            Device.SelectAccount(Device.Values[22]);
        localMenuVisible = true;
        currentPage = page;
        if((page==SettingsPage.LockReport || page==SettingsPage.ReportConfirm) &&
           Device!=null && Device.HasSettings && Device.AccountMode!=Device.Values[22])
            Device.SelectAccount(Device.Values[22]);
        selectedRow = row;
    }

    public void SelectParameterAdjustmentDirection(int direction)
    {
        if (currentPage == SettingsPage.SingleParameters1) SelectAdjustmentDirection(direction);
    }
    public void SelectCurrentAdjustmentDirection(int direction) { SelectAdjustmentDirection(direction); }
    public void CloseLocalMenu() { if (Device != null) Device.Request("SERVICE_EXIT", ""); }

    private void Update()
    {
        BindDevice();
        if (Device != null) Device.Tick();
        if (Device != null && Device.Send != null && localMenuVisible &&
            (currentPage == SettingsPage.SystemSettings || currentPage == SettingsPage.LockSettings ||
             currentPage == SettingsPage.BranchAccount || currentPage == SettingsPage.SingleAccount) &&
            Time.realtimeSinceStartup >= nextLockRefresh) {
            Device.Send("LOCK_GET");
            if (currentPage == SettingsPage.BranchAccount || currentPage == SettingsPage.SingleAccount)
                Device.Send("ACCOUNT_GET");
            nextLockRefresh = Time.realtimeSinceStartup + 60f;
        }
        if (!ShouldRender) return;
        if(Device!=null && Device.HasLockState && Device.Lock.Locked && !lockReportOpen) return;
        if (Device == null || !Device.HasSettings || Device.Busy) return;
        if ((Device.HasLockState && Device.Lock.Locked) || currentPage==SettingsPage.LockReport)
        {
            if (UpPressed()) ChangeLockDigit(1);
            if (DownPressed()) ChangeLockDigit(-1);
            if (LeftPressed()) MoveLockCursor(-1);
            if (RightPressed()) MoveLockCursor(1);
            if (ConfirmPressed()) SubmitLockCode();
            if(BackPressed() && (!Device.HasLockState || !Device.Lock.Locked)) Open(SettingsPage.SingleMenu,3);
            return;
        }
        if (!localMenuVisible && displayController != null)
        {
            currentPage = SettingsPage.Root;
            selectedRow = Mathf.Clamp(displayController.SettingIndex, 0, RootItems.Length - 1);
        }

        if (currentPage == SettingsPage.SystemPassword)
        {
            if (UpPressed()) ChangePasswordDigit(1);
            if (DownPressed()) ChangePasswordDigit(-1);
            if (LeftPressed()) MovePasswordCursor(-1);
            if (RightPressed()) MovePasswordCursor(1);
            if (ConfirmPressed()) ConfirmPassword();
            if (BackPressed()) CancelPasswordEntry();
            return;
        }
        if (currentPage == SettingsPage.SystemValueEditor)
        {
            if (UpPressed()) ChangeEditorDigit(1);
            if (DownPressed()) ChangeEditorDigit(-1);
            if (LeftPressed()) editorCursor = Mathf.Max(0, editorCursor - 1);
            if (RightPressed()) editorCursor = Mathf.Min(editorDigitCount - 1, editorCursor + 1);
            if (ConfirmPressed()) ConfirmSystemValueEditor();
            if (BackPressed()) ReturnFromValueEditor();
            return;
        }
        if (currentPage == SettingsPage.ReportConfirm)
        {
            if (LeftPressed()) reportYes = true;
            if (RightPressed()) reportYes = false;
            if (ConfirmPressed()) ConfirmReport();
            if (BackPressed()) Open(SettingsPage.LockReport, 0);
            return;
        }
        if (currentPage == SettingsPage.DataView)
        {
            if (LeftPressed() || UpPressed()) dataPage=(dataPage+DataPageCount-1)%DataPageCount;
            if (RightPressed() || DownPressed()) dataPage=(dataPage+1)%DataPageCount;
            if (ConfirmPressed() || BackPressed()) Open(SettingsPage.Root,3);
            return;
        }
        if (currentPage == SettingsPage.ProbabilityDetails) {
            if(LeftPressed() || RightPressed() || UpPressed() || DownPressed()) probabilityPage=1-probabilityPage;
            if(ConfirmPressed() || BackPressed()) Open(SettingsPage.Prize,1);
            return;
        }
        if (currentPage == SettingsPage.MaintenanceConfirm)
        {
            if (LeftPressed()) maintenanceYes = true;
            if (RightPressed()) maintenanceYes = false;
            if (ConfirmPressed()) ConfirmMaintenance();
            if (BackPressed()) CancelMaintenance();
            return;
        }
        if (currentPage == SettingsPage.LockReport)
        {
            if (ConfirmPressed() || BackPressed()) Open(SettingsPage.SingleMenu, 3);
            return;
        }

        if (UpPressed()) MoveSelection(-1);
        if (DownPressed()) MoveSelection(1);
        if (LeftPressed()) SelectAdjustmentDirection(-1);
        if (RightPressed()) SelectAdjustmentDirection(1);
        if (ConfirmPressed()) ConfirmSelection();
        if (localMenuVisible && BackPressed()) NavigateBack();
    }

    private static bool UpPressed() { return Input.GetKeyDown(KeyCode.UpArrow) || Input.GetKeyDown(KeyCode.A); }
    private static bool DownPressed() { return Input.GetKeyDown(KeyCode.DownArrow) || Input.GetKeyDown(KeyCode.B); }
    private static bool LeftPressed() { return Input.GetKeyDown(KeyCode.LeftArrow) || Input.GetKeyDown(KeyCode.C); }
    private static bool RightPressed() { return Input.GetKeyDown(KeyCode.RightArrow) || Input.GetKeyDown(KeyCode.D); }
    private static bool BackPressed() { return Input.GetKeyDown(KeyCode.Backspace); }
    private static bool ConfirmPressed()
    {
        return Input.GetKeyDown(KeyCode.Return) || Input.GetKeyDown(KeyCode.KeypadEnter) || Input.GetKeyDown(KeyCode.Space);
    }

    private void MoveSelection(int direction)
    {
        int count = GetRowCount(currentPage);
        if (count > 1) selectedRow = (selectedRow + direction + count) % count;
    }

    private void SelectAdjustmentDirection(int direction)
    {
        if(currentPage==SettingsPage.Audio) { AdjustAudio(direction); return; }
        if(currentPage==SettingsPage.Prize && selectedRow==0) {
            if(Device!=null && Device.SettingsSchema==8 && !HostSettingsReadOnly)
                draft[33]=Step(draft[33],direction,0,1000,100);
            return;
        }
        if (!HasAdjustment(currentPage, selectedRow)) return;
        selectedAdjustmentDirection = direction < 0 ? -1 : 1;
        if (currentPage == SettingsPage.Root)
        {
            if(selectedRow==4) singleSource=Wrap(singleSource,direction,2);
            else machineMode = Wrap(machineMode, direction, 2);
            SaveAndReturn(SettingsPage.Root, selectedRow);
        }
        else if (currentPage == SettingsPage.BranchParameters)
        {
            if(HostSettingsReadOnly && selectedRow!=0) { deviceStatus="跟随主机，只能修改分机号"; return; }
            if (selectedRow == 0) branchNumber = Step(branchNumber, direction, 1, 8, 1);
            else if (selectedRow == 1) return;
            else if (selectedRow == 2) branchType = Wrap(branchType, direction, AcceptorTypes.Length);
        }
        else if (currentPage == SettingsPage.SingleParameters1)
        {
            if(HostSettingsReadOnly) { deviceStatus="跟随主机，只读"; return; }
            if (selectedRow == 0) coinPointIndex=Wrap(coinPointIndex,direction,CoinPoints.Length);
            else if (selectedRow == 1) difficultyIndex=Wrap(difficultyIndex,direction,Difficulties.Length);
            else if (selectedRow == 2) ticketCoins = Step(ticketCoins, direction, 1, 100, 1);
            else if (selectedRow == 3) lionMaxBet=Step(lionMaxBet,direction,1,10000,1);
            else if (selectedRow == 4) otherMaxBet=Step(otherMaxBet,direction,1,10000,1);
            else if (selectedRow == 5) {
                if(HostSettingsReadOnly) { deviceStatus="跟随主机，只读"; return; }
                minimumBetIndex = Wrap(minimumBetIndex, direction, MinimumBets.Length);
            }
        }
        else if (currentPage == SettingsPage.SingleParameters2)
        {
            if(HostSettingsReadOnly) { deviceStatus="跟随主机，只读"; return; }
                if (selectedRow == 0) return;
            else if (selectedRow == 1) multiplierIndex=Wrap(multiplierIndex,direction,7);
            else if (selectedRow == 2) singleType = Wrap(singleType, direction, AcceptorTypes.Length);
        }
        else if (currentPage == SettingsPage.LockSettings && selectedRow == 0)
        {
            lockModeDraft = Wrap(lockModeDraft, direction, 3);
        }
        else if (currentPage == SettingsPage.Advanced) AdjustAdvanced(direction);
        else if (currentPage == SettingsPage.LinkTimes) AdjustLinkTimes(direction);
    }

    private void ConfirmSelection()
    {
        if (!localMenuVisible) return;
        if(currentPage==SettingsPage.Audio) { ConfirmAudio(); return; }
        if (currentPage == SettingsPage.Root)
        {
            if (selectedRow == 1) OpenBranchMachineMenu();
            else if (selectedRow == 2) OpenSingleMachineMenu();
            else if (selectedRow == 3) OpenDataView();
            else if (selectedRow == 5) CloseLocalMenu();
        }
        else if (currentPage == SettingsPage.BranchMenu)
        {
            if (selectedRow == 0) OpenBranchParameterAdjustment();
            else if (selectedRow == 1) OpenBranchAccount();
            else if (selectedRow == 2) RequestReport(true);
            else if (selectedRow == 3) Open(SettingsPage.LinkTimes,0);
            else Open(SettingsPage.Root, 1);
        }
        else if (currentPage == SettingsPage.SingleMenu)
        {
            if (selectedRow == 0) OpenParameterAdjustmentOne();
            else if (selectedRow == 1) OpenParameterAdjustmentTwo();
            else if (selectedRow == 2) OpenSingleAccount();
            else if (selectedRow == 3) OpenReportConfirmation();
            else if (selectedRow == 4) { authForReport = false; OpenSystemPassword(); }
            else if (selectedRow == 5) Open(SettingsPage.Prize, 0);
            else if (selectedRow == 6) Open(SettingsPage.Advanced, 0);
            else if (selectedRow == 7) BeginMaintenance(1);
            else if (selectedRow == 8) BeginMaintenance(2);
            else Open(SettingsPage.Root, 2);
        }
        else if (currentPage == SettingsPage.BranchParameters)
        {
            if (selectedRow == 1) OpenAudio();
            else if (selectedRow == 3) RestoreBranchDefaults();
            else if (selectedRow == 4) SaveAndReturn(SettingsPage.BranchMenu, 0);
            else if (selectedRow == 5) { LoadValues(); OpenBranchMachineMenu(); }
        }
        else if (currentPage == SettingsPage.SingleParameters1)
        {
            if (selectedRow == 6) RestoreParameter1Defaults();
            else if (selectedRow == 7) SaveAndReturn(SettingsPage.SingleMenu, 0);
            else if (selectedRow == 8) { LoadValues(); OpenSingleMachineMenu(); }
        }
        else if (currentPage == SettingsPage.SingleParameters2)
        {
            if (selectedRow == 0) OpenAudio();
            else if (selectedRow == 3) RestoreParameter2Defaults();
            else if (selectedRow == 4) SaveAndReturn(SettingsPage.SingleMenu, 1);
            else if (selectedRow == 5) { LoadValues(); OpenSingleMachineMenu(); }
        }
        else if (currentPage == SettingsPage.SystemSettings)
        {
            if (selectedRow == 1) { LoadLockValues(); Open(SettingsPage.LockSettings, 0); }
            else if (selectedRow == 2) deviceStatus="机台号由登记信息确定";
            else if (selectedRow == 3) OpenSystemValueEditor(SystemValueTarget.Formula, systemFormula, 8);
            else if (selectedRow == 4) OpenSystemValueEditor(SystemValueTarget.Password, systemPassword, 8);
            else if (selectedRow == 5) SaveAndReturn(SettingsPage.SingleMenu, 4);
            else if (selectedRow == 6) { LoadValues(); Open(SettingsPage.SingleMenu, 4); }
        }
        else if (currentPage == SettingsPage.LockSettings)
        {
            if (selectedRow == 0) lockModeDraft = Wrap(lockModeDraft, 1, 3);
            else if (selectedRow == 1) OpenSystemValueEditor(SystemValueTarget.LockMinutes, lockMinutesDraft, 7);
            else if (selectedRow == 2) OpenSystemValueEditor(SystemValueTarget.LockCoins, lockCoinsDraft, 7);
            else if (selectedRow == 3) SaveLockConfig();
            else Open(SettingsPage.SystemSettings, 1);
        }
        else if (currentPage == SettingsPage.LockReport) { reportYes = false; Open(SettingsPage.ReportConfirm, 3); }
        else if (currentPage == SettingsPage.MaintenanceConfirm) CancelMaintenance();
        else if (currentPage == SettingsPage.BranchAccount) OpenBranchMachineMenu();
        else if (currentPage == SettingsPage.SingleAccount) Open(SettingsPage.SingleMenu, 2);
        else if (currentPage == SettingsPage.Prize) {
            if(selectedRow==1) { probabilityPage=0; Open(SettingsPage.ProbabilityDetails,0); }
            else if(selectedRow==2) SaveAndReturn(SettingsPage.SingleMenu,5);
            else if(selectedRow==3) { LoadValues(); Open(SettingsPage.SingleMenu,5); }
        }
        else if(currentPage==SettingsPage.LinkTimes) {
            if(selectedRow==LinkTimeFields.Length) SaveAndReturn(SettingsPage.BranchMenu,3);
            else if(selectedRow==LinkTimeFields.Length+1) { LoadValues(); Open(SettingsPage.BranchMenu,3); }
        }
        else if (currentPage == SettingsPage.Advanced) {
            if (selectedRow == AdvancedFields.Length) SaveAndReturn(SettingsPage.SingleMenu, 6);
            else if (selectedRow == AdvancedFields.Length + 1) { LoadValues(); Open(SettingsPage.SingleMenu, 6); }
        }
    }

    private void NavigateBack()
    {
        if(currentPage==SettingsPage.Audio) {
            if(audioSaveRequest!=0 || audioAccepted) { deviceStatus="waiting"; return; }
            Open(audioReturnPage,audioReturnRow); return;
        }
        LoadValues();
        if(currentPage==SettingsPage.LinkTimes) { Open(SettingsPage.BranchMenu,3); return; }
        if (currentPage == SettingsPage.Prize || currentPage==SettingsPage.ProbabilityDetails) { Open(SettingsPage.SingleMenu,5); return; }
        if (currentPage == SettingsPage.Advanced) { OpenSingleMachineMenu(); return; }
        if (currentPage == SettingsPage.DataView) { Open(SettingsPage.Root,3); return; }
        if (currentPage == SettingsPage.LockReport) { Open(SettingsPage.SingleMenu, 3); return; }
        if (currentPage == SettingsPage.BranchParameters || currentPage == SettingsPage.BranchAccount) OpenBranchMachineMenu();
        else if (currentPage == SettingsPage.SingleParameters1 || currentPage == SettingsPage.SingleParameters2 || currentPage == SettingsPage.SingleAccount) OpenSingleMachineMenu();
        else if (currentPage == SettingsPage.BranchMenu) Open(SettingsPage.Root, 1);
        else if (currentPage == SettingsPage.SingleMenu) Open(SettingsPage.Root, 2);
        else if (currentPage == SettingsPage.LockSettings) Open(SettingsPage.SystemSettings, 1);
        else if (currentPage == SettingsPage.SystemSettings) Open(SettingsPage.SingleMenu, 4);
        else CloseLocalMenu();
    }

    private void ConfirmReport()
    {
        if (reportYes) RequestReport(false);
        else Open(SettingsPage.LockReport, 0);
    }

    private void MovePasswordCursor(int direction)
    {
        if (direction > 0 && !CanAdvancePasswordCursor(passwordDigitTouched[passwordCursor])) return;
        passwordCursor = Mathf.Clamp(passwordCursor + direction, 0, passwordDigits.Length - 1);
        passwordError = false;
    }

    public static bool CanAdvancePasswordCursor(bool currentDigitEntered)
    {
        return currentDigitEntered;
    }

    private void ChangePasswordDigit(int direction)
    {
        passwordDigits[passwordCursor] = (passwordDigits[passwordCursor] + direction + 10) % 10;
        passwordDigitTouched[passwordCursor] = true;
        passwordError = false;
    }

    private void ConfirmPassword()
    {
        bool complete = true;
        for (int i = 0; i < passwordDigitTouched.Length; i++)
            if (!passwordDigitTouched[i]) complete = false;
        if (complete && Device != null)
            authRequest = Device.Request("SERVICE_AUTH", ",password=" + GetDigitsValue(passwordDigits, passwordDigits.Length));
        else
            passwordError = true;
    }

    private void OpenSystemValueEditor(SystemValueTarget target, int value, int digitCount)
    {
        editorTarget = target;
        editorDigitCount = digitCount;
        editorCursor = 0;
        int divisor = 1;
        for (int i = 1; i < digitCount; i++) divisor *= 10;
        for (int i = 0; i < digitCount; i++)
        {
            editorDigits[i] = (value / divisor) % 10;
            divisor = Mathf.Max(1, divisor / 10);
        }
        Open(SettingsPage.SystemValueEditor, target >= SystemValueTarget.LockMinutes ? (int)target - 2 : (int)target + 2);
    }

    private void ChangeEditorDigit(int direction)
    {
        editorDigits[editorCursor] = (editorDigits[editorCursor] + direction + 10) % 10;
    }

    private void ConfirmSystemValueEditor()
    {
        int value = GetDigitsValue(editorDigits, editorDigitCount);
        if (editorTarget == SystemValueTarget.MachineNumber) systemMachineNumber = value;
        else if (editorTarget == SystemValueTarget.Formula) systemFormula = value;
        else if (editorTarget == SystemValueTarget.Password) systemPassword = value;
        else if (editorTarget == SystemValueTarget.LockMinutes) lockMinutesDraft = value;
        else lockCoinsDraft = value;
        ReturnFromValueEditor();
    }
    private void ReturnFromValueEditor()
    {
        if (editorTarget >= SystemValueTarget.LockMinutes) Open(SettingsPage.LockSettings, (int)editorTarget - 2);
        else Open(SettingsPage.SystemSettings, (int)editorTarget + 2);
    }

    private static int GetDigitsValue(int[] digits, int count)
    {
        int value = 0;
        for (int i = 0; i < count; i++) value = value * 10 + digits[i];
        return value;
    }

    public static bool IsDefaultSystemPassword(int[] digits)
    {
        return digits != null && digits.Length == 8 && GetDigitsValue(digits, 8) == DefaultSystemPassword;
    }

    private static bool HasAdjustment(SettingsPage page, int row)
    {
        if(page==SettingsPage.Audio) return row<4;
        if((page==SettingsPage.BranchParameters && row==1) || (page==SettingsPage.SingleParameters2 && row==0)) return false;
        return (page == SettingsPage.Root && (row == 0 || row == 4)) ||
               (page == SettingsPage.BranchParameters && row < 3) ||
               (page == SettingsPage.SingleParameters1 && row < 6) ||
               (page == SettingsPage.SingleParameters2 && row < 3) ||
               (page == SettingsPage.LockSettings && row == 0) ||
               (page == SettingsPage.Advanced && row < AdvancedFields.Length) ||
               (page == SettingsPage.Prize && row == 0) || (page == SettingsPage.LinkTimes && row < LinkTimeFields.Length);
    }

    private static int GetRowCount(SettingsPage page)
    {
        if(page==SettingsPage.Audio) return AudioNames.Length;
        if (page == SettingsPage.Prize) return 4;
        if (page == SettingsPage.Advanced) return AdvancedFields.Length + 2;
        if (page == SettingsPage.LinkTimes) return LinkTimeFields.Length + 2;
        if (page == SettingsPage.Root) return RootItems.Length;
        if (page == SettingsPage.BranchMenu) return BranchItems.Length;
        if (page == SettingsPage.BranchParameters) return BranchParameterItems.Length;
        if (page == SettingsPage.SingleMenu || page == SettingsPage.ReportConfirm || page == SettingsPage.MaintenanceConfirm || page == SettingsPage.SystemPassword || page == SettingsPage.SystemValueEditor) return SingleItems.Length;
        if (page == SettingsPage.SystemSettings) return SystemItems.Length;
        if (page == SettingsPage.LockSettings) return LockItems.Length;
        if (page == SettingsPage.SingleParameters1) return Parameter1Items.Length;
        if (page == SettingsPage.SingleParameters2) return Parameter2Items.Length;
        return 1;
    }

    public static int GetDirectAdjustedValue(int value, int direction, int minimum, int maximum)
    {
        return Mathf.Clamp(value + (direction < 0 ? -1 : 1), minimum, maximum);
    }
    private static int Step(int value, int direction, int min, int max, int amount)
    {
        return Mathf.Clamp(value + (direction < 0 ? -amount : amount), min, max);
    }
    private static int Wrap(int value, int direction, int count)
    {
        return (value + (direction < 0 ? -1 : 1) + count) % count;
    }

    private void RestoreBranchDefaults() {
        if(HostSettingsReadOnly) { deviceStatus="跟随主机，只能修改分机号"; return; }
        branchNumber = 1; branchVolume = 9; branchType = 0; branchSource = 0;
    }
    private void RestoreParameter1Defaults()
    {
        coinPointIndex = 0; difficultyIndex = 2; ticketCoins = 30;
        lionMaxBet = otherMaxBet=1000; minimumBetIndex = 1; draft[6]=9500;
    }
    private void RestoreParameter2Defaults()
    {
        singleVolume = 9; multiplierIndex = 4; singleType = 0; singleSource = 0;
        int[] defaults = {24,24,8,6,3,3};
        System.Array.Copy(defaults,0,draft,7,6); draft[18]=4;
    }

    private void OnGUI()
    {
        if (!ShouldRender || (displayController!=null && !displayController.HandshakeComplete)) return;
        EnsureArtwork();
        GUI.depth = -2000;
        Matrix4x4 oldMatrix = GUI.matrix;
        Color oldColor = GUI.color;
        GUI.matrix = Matrix4x4.identity;
        GUI.color = Color.black;
        SmoothArtwork.DrawTexture(new Rect(0, 0, Screen.width, Screen.height), whiteTexture);
        GUI.matrix = Matrix4x4.TRS(Vector3.zero, Quaternion.identity,
            new Vector3(Screen.width / LogicalWidth, Screen.height / LogicalHeight, 1));
        GUI.color = Color.white;
        if(Device!=null && Device.HasLockState && Device.Lock.Locked && !lockReportOpen) {
            int row=Device.Lock.Mode==2U?4:3;
            var message=Resources.Load<Texture2D>("IsolatedPrompts/fault"+row);
            if(message!=null) GUI.DrawTexture(new Rect(104,213,432,54),message);
        } else DrawPage();
        DrawDeviceStatus();
        var releaseStyle=new GUIStyle(hintStyle) { alignment=TextAnchor.MiddleLeft, fontSize=11 };
        DrawColored(new Rect(12,437,420,17),"游戏版本："+AndroidRelease,releaseStyle,Color.white);
        DrawColored(new Rect(12,454,420,17),"主板版本："+(Device==null || string.IsNullOrEmpty(Device.FirmwareVersion)?"waiting":Device.FirmwareVersion),releaseStyle,Color.white);
        GUI.color = oldColor;
        GUI.matrix = oldMatrix;
    }

    private void DrawPage()
    {
        SmoothArtwork.DrawTexture(new Rect(0, 0, LogicalWidth, LogicalHeight), backgroundTexture);
        DrawColorRect(new Rect(56, 102, 528, 260), new Color32(0, 23, 81, 255));
        SmoothArtwork.DrawTexture(new Rect(58, 104, 524, 256), panelTexture);
        DrawColorRect(new Rect(58, 104, 524, 3), new Color32(43, 158, 231, 255));
        DrawColorRect(new Rect(58, 356, 524, 4), new Color32(0, 43, 119, 255));
        DrawTitle();

        if (currentPage == SettingsPage.Root) { DrawRoot(); DrawHints(true); }
        else if(currentPage==SettingsPage.Audio) { DrawAudio(); DrawHints(true); }
        else if (currentPage == SettingsPage.BranchMenu) { DrawPlainMenu(BranchItems, 139, 35, 108); DrawHints(false); }
        else if(currentPage==SettingsPage.LinkTimes) { DrawLinkTimes(); DrawHints(true); }
        else if (currentPage == SettingsPage.SingleMenu) { DrawSingleMenu(); DrawHints(false); }
        else if (currentPage == SettingsPage.BranchParameters) { DrawParameters(BranchParameterItems, 3); DrawHints(true); }
        else if (currentPage == SettingsPage.SingleParameters1) { DrawParameters(Parameter1Items, 6); DrawHints(true); }
        else if (currentPage == SettingsPage.SingleParameters2) { DrawParameters(Parameter2Items, 3); DrawHints(true); }
        else if (currentPage == SettingsPage.BranchAccount) DrawBranchAccount();
        else if (currentPage == SettingsPage.SingleAccount) DrawSingleAccount();
        else if (currentPage == SettingsPage.DataView) DrawDataView();
        else if (currentPage == SettingsPage.ReportConfirm) { DrawLockReport(); DrawReport(); }
        else if (currentPage == SettingsPage.MaintenanceConfirm) { DrawSingleMenu(); DrawMaintenanceConfirm(); }
        else if (currentPage == SettingsPage.SystemPassword) {
            if (authForReport) DrawLockReport(); else DrawSingleMenu();
            DrawPassword();
        }
        else if (currentPage == SettingsPage.SystemSettings) { DrawSystemSettings(); DrawHints(true); }
        else if (currentPage == SettingsPage.LockSettings) { DrawLockSettings(); DrawHints(true); }
        else if (currentPage == SettingsPage.SystemValueEditor) {
            if(editorTarget>=SystemValueTarget.LockMinutes) DrawLockSettings(); else DrawSystemSettings();
            DrawSystemValueEditor();
        }
        else if (currentPage == SettingsPage.Prize) DrawPrize();
        else if (currentPage == SettingsPage.ProbabilityDetails) DrawProbabilityDetails();
        else if (currentPage == SettingsPage.Advanced) { DrawAdvanced(); DrawHints(true); }
        else if (currentPage == SettingsPage.LockReport) DrawLockReport();
    }

    private void DrawTitle()
    {
        if(currentPage==SettingsPage.Audio) { DrawColored(new Rect(465,108,112,28),"音量设置",valueStyle,Color.white); return; }
        if(currentPage==SettingsPage.SingleMenu || currentPage==SettingsPage.MaintenanceConfirm ||
           (currentPage==SettingsPage.SystemPassword && !authForReport) || currentPage==SettingsPage.DataView) {
            DrawColored(new Rect(90,64,450,30),currentPage==SettingsPage.DataView?"数据查看":"单机设置",valueStyle,Color.white); return;
        }
        if(currentPage==SettingsPage.Prize || currentPage==SettingsPage.ProbabilityDetails || currentPage==SettingsPage.Advanced) {
            DrawColored(new Rect(90,64,450,30),currentPage==SettingsPage.Advanced?"硬件设置":currentPage==SettingsPage.Prize?"出奖设置":"理论概率详情",valueStyle,Color.white); return;
        }
        if (currentPage == SettingsPage.LockReport || currentPage == SettingsPage.ReportConfirm ||
            (currentPage == SettingsPage.SystemPassword && authForReport)) {
            DrawColored(new Rect(492,108,86,28),"报账",valueStyle,Color.white);
            return;
        }
        if(currentPage==SettingsPage.DataView) {
            DrawColored(new Rect(465,108,112,28),"数据查看",valueStyle,Color.white);
            return;
        }
        string title = "参数调整";
        if (currentPage == SettingsPage.Root) title = "品种选择";
        else if (currentPage == SettingsPage.BranchMenu) title = "分机设置";
        else if (currentPage == SettingsPage.SystemSettings || currentPage == SettingsPage.SystemValueEditor || currentPage == SettingsPage.LockSettings) title = "系统设置";
        else if (currentPage == SettingsPage.LinkTimes) title = "联机时间";
        else if (currentPage == SettingsPage.BranchAccount || currentPage == SettingsPage.SingleAccount) title = "查帐";
        bool account = currentPage == SettingsPage.BranchAccount || currentPage == SettingsPage.SingleAccount;
        DrawShadow(new Rect(account ? 504 : 456, 108, account ? 64 : 112, 28), title, valueStyle);
        if (currentPage == SettingsPage.SingleParameters1 || currentPage == SettingsPage.SingleParameters2)
            DrawShadow(new Rect(566, 106, 20, 30), currentPage == SettingsPage.SingleParameters1 ? "1" : "2", titleNumberStyle);
    }

    private void DrawRoot()
    {
        float[] rows = { 132, 163, 194, 225, 256, 287 };
        for (int i = 0; i < RootItems.Length; i++)
        {
            Rect pill = new Rect(120, rows[i], i == 5 ? 80 : 112, 24);
            SmoothArtwork.DrawTexture(pill, i == selectedRow ? selectedPillTexture : idlePillTexture);
            DrawShadow(pill, RootItems[i], menuStyle);
            if (i == selectedRow) DrawCursor(85, rows[i]);
        }
        DrawArrow(new Rect(358, rows[0] + 4, 8, 14), leftArrowTexture);
        DrawArrow(new Rect(486, rows[0] + 4, 8, 14), rightArrowTexture);
        DrawColored(new Rect(370, rows[0] - 1, 112, 24), machineMode == 0 ? "单机" : "分机", valueStyle, Cyan());
        DrawArrow(new Rect(358, rows[4]+4,8,14),leftArrowTexture);
        DrawArrow(new Rect(486, rows[4]+4,8,14),rightArrowTexture);
        DrawColored(new Rect(370,rows[4]-1,112,24),singleSource==0?"摇杆":"按键",valueStyle,Cyan());
    }

    private void DrawPlainMenu(string[] labels, float firstY, float step, float width)
    {
        for (int i = 0; i < labels.Length; i++)
        {
            float y = firstY + i * step;
            Rect pill = new Rect(120, y, labels[i] == "【退出】" ? 80 : width, 24);
            SmoothArtwork.DrawTexture(pill, i == selectedRow ? selectedPillTexture : idlePillTexture);
            DrawShadow(pill, labels[i], menuStyle);
            if (i == selectedRow) DrawCursor(85, y);
        }
    }

    private void DrawSingleMenu()
    {
        for (int i = 0; i < SingleItems.Length; i++)
        {
            float row = 108 + (i%5) * 45;
            float x=120+(i/5)*260;
            Rect pill = new Rect(x, row, 150, 28);
            SmoothArtwork.DrawTexture(pill, i == selectedRow ? selectedPillTexture : idlePillTexture);
            DrawShadow(pill, SingleItems[i], hintStyle);
            if (i == selectedRow) DrawCursor(x-35, row);
        }
    }

    private void DrawParameters(string[] labels, int adjustableRows)
    {
        // Keep the first adjustable row below the title.
        // The nine-row page uses the original compact spacing so all actions
        // still fit above the navigation hints.
        float firstY = labels.Length >= 9 ? 138 : 139;
        float step = labels.Length >= 9 ? 20 : 26;
        for (int i = 0; i < labels.Length; i++)
        {
            float y = firstY + i * step;
            Rect pill = new Rect(112, y, 128, 20);
            SmoothArtwork.DrawTexture(pill, (i & 1) == 0 ? idlePillTexture : selectedPillTexture);
            DrawShadow(pill, labels[i], smallStyle);
            if (i == selectedRow) DrawCursor(77, y);
            if (i < adjustableRows)
            {
                bool selected = i == selectedRow;
                bool readOnly=HostSettingsReadOnly && !(currentPage==SettingsPage.BranchParameters && i==0);
                bool oddsRow=currentPage==SettingsPage.SingleParameters2 && i==1;
                DrawColored(new Rect(oddsRow?278:350, y - 1, oddsRow?280:150, 22), GetParameterValue(currentPage, i), smallStyle, readOnly?Color.gray:selected ? Cyan() : Color.white);
                if (selected && !readOnly && HasAdjustment(currentPage, i))
                {
                    DrawArrow(new Rect(oddsRow?264:340, y + 3, 8, 14), leftArrowTexture);
                    DrawArrow(new Rect(oddsRow?564:502, y + 3, 8, 14), rightArrowTexture);
                }
            }
        }
    }

    private string GetParameterValue(SettingsPage page, int row)
    {
        if((page==SettingsPage.BranchParameters && row==1) || (page==SettingsPage.SingleParameters2 && row==0)) return "进入调整";
        if (page == SettingsPage.BranchParameters)
        {
            if (row == 0) return branchNumber + "号";
            if (row == 1) return branchVolume + "级";
            if (row == 2) return AcceptorTypes[branchType];
        }
        else if (page == SettingsPage.SingleParameters1)
        {
            if (row == 0) return "1币" + CoinPoints[coinPointIndex] + "分";
            if (row == 1) return Difficulties[difficultyIndex];
            if (row == 2) return "1币" + ticketCoins + "票";
            if (row == 3) return lionMaxBet+"分";
            if (row == 4) return otherMaxBet+"分";
            if (row == 5) return MinimumBets[minimumBetIndex] + "分";
        }
        else if (page == SettingsPage.SingleParameters2)
        {
            if (row == 0) return singleVolume + "级";
            if (row == 1) return OddsProfiles.Labels[multiplierIndex];
            if (row == 2) return AcceptorTypes[singleType];
        }
        return string.Empty;
    }

    private void DrawBranchAccount()
    {
        DrawLiveAccount();
    }

    private void DrawSingleAccount()
    {
        DrawLiveAccount();
    }

    private void DrawAccountColumn(float x, int first, string[] values)
    {
        for (int row = 0; row < 7; row++)
        {
            int index = first + row;
            float y = 142 + row * 23;
            Rect pill = new Rect(x, y, 110, 21);
            SmoothArtwork.DrawTexture(pill, (row & 1) == 0 ? idlePillTexture : selectedPillTexture);
            DrawShadow(pill, AccountLabels[index], hintStyle);
            Rect number = new Rect(x + 112, y, 130, 21);
            var style = new GUIStyle(smallStyle);
            style.clipping = TextClipping.Clip;
            while (style.fontSize > 1 && style.CalcSize(new GUIContent(values[index])).x > number.width)
                style.fontSize--;
            DrawColored(number, values[index], style, Color.white);
        }
    }

    private void DrawAccountExit(float y)
    {
        Rect pill = new Rect(430, y, 96, 22);
        SmoothArtwork.DrawTexture(pill, idlePillTexture);
        DrawShadow(pill, "【退出】", menuStyle);
        DrawCursor(392, y);
        DrawShadow(new Rect(235, 327, 120, 16), "[开始]确定", hintStyle);
    }

    private void DrawReport()
    {
        DrawColored(new Rect(345, 184, 190, 24), "你确定要报帐吗？", menuStyle, new Color32(255, 115, 134, 255));
        DrawChoice(new Rect(374, 211, 48, 24), "是", reportYes);
        DrawChoice(new Rect(444, 211, 48, 24), "否", !reportYes);
        DrawShadow(new Rect(342, 252, 190, 18), "[左右][CD]移动", hintStyle);
        DrawShadow(new Rect(342, 272, 150, 18), "[开始]确定", hintStyle);
    }

    private void DrawChoice(Rect rect, string text, bool selected)
    {
        if (selected)
        {
            DrawColorRect(new Rect(rect.x - 2, rect.y - 2, rect.width + 4, rect.height + 4), new Color32(246, 55, 90, 255));
            DrawColorRect(rect, new Color32(0, 78, 117, 255));
        }
        DrawColored(rect, text, valueStyle, selected ? Cyan() : Color.white);
    }

    private void DrawPassword()
    {
        Rect panel = new Rect(288, 154, 200, 136);
        if (passwordPanelArtwork != null) SmoothArtwork.DrawTexture(panel, passwordPanelArtwork);
        else DrawColorRect(panel, new Color32(102, 67, 48, 255));
        DrawColored(new Rect(304, 160, 168, 20), passwordError ? "密码错误，请重新输入" : "请输入系统密码", hintStyle, Color.white);
        DrawColorRect(new Rect(318, 184, 140, 20), new Color32(239, 238, 222, 255));
        float spacing = passwordDigits.Length == 8 ? 16f : 20f;
        float startX = passwordDigits.Length == 8 ? 323f : 327f;
        for (int i = 0; i < passwordDigits.Length; i++)
        {
            Rect digit = new Rect(startX + i * spacing, 184, spacing, 20);
            if (passwordDigitTouched[i])
                DrawColored(digit, passwordDigits[i].ToString(), hintStyle, i == passwordCursor ? Cyan() : Color.black);
        }
        DrawColored(new Rect(270, 184, 24, 20), "◀", valueStyle, new Color32(49, 101, 255, 255));
        DrawColored(new Rect(300, 210, 180, 17), "1. [左右][CD]移动光标", hintStyle, Color.white);
        DrawColored(new Rect(300, 227, 180, 17), "2. [上下][AB]改变数字", hintStyle, Color.white);
        DrawColored(new Rect(300, 244, 180, 17), "3. [开始]确定", hintStyle, Color.white);
        DrawColored(new Rect(300, 261, 180, 17), "4. [取消]取消", hintStyle, Color.white);
    }

    private void DrawSystemSettings()
    {
        float[] rows = { 119, 148, 177, 206, 235, 264, 293 };
        for (int i = 0; i < SystemItems.Length; i++)
        {
            Rect pill = new Rect(120, rows[i], 96, 22);
            SmoothArtwork.DrawTexture(pill, i == selectedRow ? selectedPillTexture : idlePillTexture);
            DrawShadow(pill, SystemItems[i], hintStyle);
            if (i == selectedRow) DrawCursor(85, rows[i]);
        }

        DrawSystemValue(0, Device!=null && Device.HasLockState ? Device.Lock.Total + "分钟" : "读取中", false, rows[0]);
        DrawSystemValue(2, Device!=null && !string.IsNullOrEmpty(Device.RegisteredNumber)?Device.RegisteredNumber:systemMachineNumber.ToString(), false, rows[2]);
        DrawSystemValue(3, systemFormula.ToString("D8"), false, rows[3]);
    }

    private void DrawLockSettings()
    {
        string[] values = { new[]{"关闭","运行时间","盈利币数"}[lockModeDraft],
            lockMinutesDraft + "分钟", lockCoinsDraft + "币", "", "" };
        for(int i=0;i<LockItems.Length;i++) {
            float y=132+i*39;
            Rect pill=new Rect(120,y,100,24);
            SmoothArtwork.DrawTexture(pill,i==selectedRow?selectedPillTexture:idlePillTexture);
            DrawShadow(pill,LockItems[i],hintStyle);
            if(i==selectedRow) DrawCursor(85,y);
            if(i<3) DrawColored(new Rect(340,y,170,24),values[i],smallStyle,i==selectedRow?Cyan():Color.white);
        }
        if(Device!=null && Device.HasLockState) {
            string progress=lockModeDraft==1 ? "本周期: "+Device.Lock.Cycle+"分钟" :
                lockModeDraft==2 ? "本周期: "+Device.Lock.GainCoins+"币" : "";
            DrawColored(new Rect(255,113,250,18),progress,hintStyle,Color.white);
        }
    }

    private void DrawSystemValue(int row, string value, bool adjustable, float y)
    {
        bool selected = selectedRow == row;
        DrawColored(new Rect(350, y - 1, 150, 22), value, smallStyle, selected ? Cyan() : Color.white);
        if (adjustable && selected)
        {
            DrawArrow(new Rect(340, y + 3, 8, 14), leftArrowTexture);
            DrawArrow(new Rect(502, y + 3, 8, 14), rightArrowTexture);
        }
    }

    private void DrawSystemValueEditor()
    {
        Rect panel = new Rect(288, 154, 200, 136);
        if (passwordPanelArtwork != null) SmoothArtwork.DrawTexture(panel, passwordPanelArtwork);
        else DrawColorRect(panel, new Color32(102, 67, 48, 255));
        string prompt = editorTarget == SystemValueTarget.MachineNumber ? "请输入机台号码" :
            editorTarget == SystemValueTarget.Formula ? "请输入计算公式" :
            editorTarget == SystemValueTarget.Password ? "请输入系统密码" :
            editorTarget == SystemValueTarget.LockMinutes ? "请输入打码时间" : "请输入盈利币数";
        DrawColored(new Rect(304, 160, 168, 20), prompt, hintStyle, Color.white);
        DrawColorRect(new Rect(318, 184, 140, 20), new Color32(239, 238, 222, 255));
        float spacing = editorDigitCount == 8 ? 16f : 20f;
        float startX = editorDigitCount == 8 ? 323f : 327f;
        for (int i = 0; i < editorDigitCount; i++)
        {
            Rect digit = new Rect(startX + i * spacing, 184, spacing, 20);
            DrawColored(digit, editorDigits[i].ToString(), hintStyle, i == editorCursor ? Cyan() : Color.black);
        }
        DrawColored(new Rect(270, 184, 24, 20), "◀", valueStyle, new Color32(49, 101, 255, 255));
        DrawColored(new Rect(300, 210, 180, 17), "1. [左右][CD]移动光标", hintStyle, Color.white);
        DrawColored(new Rect(300, 227, 180, 17), "2. [上下][AB]改变数字", hintStyle, Color.white);
        DrawColored(new Rect(300, 244, 180, 17), "3. [开始]确定", hintStyle, Color.white);
        DrawColored(new Rect(300, 261, 180, 17), "4. [取消]取消", hintStyle, Color.white);
    }

    private void DrawHints(bool modify)
    {
        DrawShadow(new Rect(113, 327, 136, 16), "[上下][AB]移动", hintStyle);
        if (modify) DrawShadow(new Rect(265, 327, 136, 16), "[左右][CD]修改", hintStyle);
        DrawShadow(new Rect(modify ? 421 : 285, 327, 90, 16), "[开始]确定", hintStyle);
    }

    private void DrawCursor(float x, float y)
    {
        if (cursorArtwork != null) SmoothArtwork.DrawTexture(new Rect(x, y + 3, 32, 16), cursorArtwork);
        else DrawShadow(new Rect(x + 3, y - 1, 28, 24), "▶", menuStyle);
    }
    private static Color Cyan() { return new Color32(44, 239, 242, 255); }
    private static void DrawArrow(Rect rect, Texture2D texture) { SmoothArtwork.DrawTexture(rect, texture); }
    private static void DrawColored(Rect rect, string text, GUIStyle style, Color color)
    {
        Color old = GUI.color; GUI.color = color; GUI.Label(rect, text, style); GUI.color = old;
    }
    private void DrawShadow(Rect rect, string text, GUIStyle style)
    {
        DrawColored(new Rect(rect.x + 1, rect.y + 1, rect.width, rect.height), text, style, new Color32(126, 0, 126, 255));
        DrawColored(rect, text, style, Color.white);
    }
    private void DrawColorRect(Rect rect, Color color)
    {
        Color old = GUI.color; GUI.color = color; SmoothArtwork.DrawTexture(rect, whiteTexture); GUI.color = old;
    }

    private void EnsureArtwork()
    {
        if (whiteTexture != null) return;
        whiteTexture = CreateSolid(2, 2, Color.white);
        backgroundTexture = new Texture2D(8, 480, TextureFormat.RGBA32, false);
        backgroundTexture.filterMode = FilterMode.Point; backgroundTexture.wrapMode = TextureWrapMode.Clamp;
        for (int y = 0; y < backgroundTexture.height; y++)
        {
            float distance = Mathf.Abs(y - 240f) / 240f;
            Color color = Color.Lerp(new Color32(4, 35, 112, 255), new Color32(0, 12, 53, 255), distance);
            for (int x = 0; x < backgroundTexture.width; x++) backgroundTexture.SetPixel(x, y, color);
        }
        backgroundTexture.Apply(false, true);
        panelTexture = CreatePanel();
        idlePillTexture = CreatePill(new Color32(0, 89, 112, 255), new Color32(0, 182, 189, 255));
        selectedPillTexture = CreatePill(new Color32(111, 41, 137, 255), new Color32(223, 82, 226, 255));
        leftArrowTexture = CreateArrow(false); rightArrowTexture = CreateArrow(true);
        menuStyle = CreateStyle(17); valueStyle = CreateStyle(18); titleNumberStyle = CreateStyle(24);
        hintStyle = CreateStyle(12); smallStyle = CreateStyle(15);
    }

    private GUIStyle CreateStyle(int size)
    {
        GUIStyle style = new GUIStyle(GUI.skin.label);
        style.font = uiFont; style.fontSize = size; style.fontStyle = FontStyle.Bold;
        style.alignment = TextAnchor.MiddleCenter; style.clipping = TextClipping.Overflow;
        style.normal.textColor = Color.white; return style;
    }
    private static Texture2D CreateSolid(int width, int height, Color color)
    {
        Texture2D texture = new Texture2D(width, height, TextureFormat.RGBA32, false);
        Color[] pixels = new Color[width * height]; for (int i = 0; i < pixels.Length; i++) pixels[i] = color;
        texture.SetPixels(pixels); texture.Apply(false, true); return texture;
    }
    private static Texture2D CreatePanel()
    {
        Texture2D texture = new Texture2D(8, 64, TextureFormat.RGBA32, false);
        texture.filterMode = FilterMode.Point; texture.wrapMode = TextureWrapMode.Repeat;
        for (int y = 0; y < 64; y++)
        {
            Color c = Color.Lerp(new Color32(5, 111, 188, 255), new Color32(1, 70, 150, 255), y / 63f);
            if ((y % 8) == 0) c = new Color32(22, 128, 197, 255);
            for (int x = 0; x < 8; x++) texture.SetPixel(x, y, c);
        }
        texture.Apply(false, true); return texture;
    }
    private static Texture2D CreatePill(Color center, Color edge)
    {
        const int width = 128, height = 24; const float radius = 11;
        Texture2D texture = new Texture2D(width, height, TextureFormat.RGBA32, false);
        texture.filterMode = FilterMode.Point;
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++)
        {
            float dx = x < radius ? radius - x : (x > width - radius - 1 ? x - (width - radius - 1) : 0);
            float dy = y < radius ? radius - y : (y > height - radius - 1 ? y - (height - radius - 1) : 0);
            float d = Mathf.Sqrt(dx * dx + dy * dy);
            texture.SetPixel(x, y, d > radius ? Color.clear : (d > radius - 2 ? edge : center));
        }
        texture.Apply(false, true); return texture;
    }
    private static Texture2D CreateArrow(bool right)
    {
        Texture2D texture = new Texture2D(8, 14, TextureFormat.RGBA32, false); texture.filterMode = FilterMode.Point;
        for (int y = 0; y < 14; y++)
        {
            int extent = y < 7 ? y : 13 - y;
            for (int x = 0; x < 8; x++)
            {
                bool inside = right ? x <= extent : x >= 7 - extent;
                texture.SetPixel(x, y, inside ? (Color)new Color32(250, 41, 50, 255) : Color.clear);
            }
        }
        texture.Apply(false, true); return texture;
    }

    private void OnDestroy()
    {
        UnbindDevice();
        DestroyTexture(whiteTexture); DestroyTexture(backgroundTexture); DestroyTexture(panelTexture);
        DestroyTexture(idlePillTexture); DestroyTexture(selectedPillTexture);
        DestroyTexture(leftArrowTexture); DestroyTexture(rightArrowTexture);
    }
    private static void DestroyTexture(Texture2D texture) { if (texture != null) Destroy(texture); }
}

