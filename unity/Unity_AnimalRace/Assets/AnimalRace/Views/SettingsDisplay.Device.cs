using System;
using System.Collections.Generic;
using System.Globalization;
using UnityEngine;

public sealed partial class SettingsDisplay
{
    private MachineSettingsClient boundDevice;
    private MachineSettingsClient Device { get { return displayController == null ? null : displayController.Machine; } }
    private bool HostSettingsReadOnly { get { return Device!=null && Device.HasSettings && Device.Values[22]==1 && Device.Values[23]>1; } }
    private int[] draft = new int[MachineSettingsClient.Count];
    private uint draftRevision, saveRequest, authRequest, reportRequest, maintenanceRequest, lockRequest, lockConfigRequest;
    private bool saveAccepted, authenticatedHere, reloadOnSnapshot;
    private bool authForReport, reportClearAfterAuth, reportClearInFlight, lockWasActive;
    private bool lockReportOpen;
    private SettingsPage returnPage;
    private int returnRow;
    private string deviceStatus = string.Empty;
    private static readonly int[] AdvancedFields = {5,34,35,36,4};
    private static readonly string[] AdvancedNames = {"退币比例（跟随币分）","投币输入","出币光眼","出币电机","全局押分上限(分)"};
    private static readonly int[] AdvancedMin = {1,0,0,0,100};
    private static readonly int[] AdvancedMax = {1000,19,19,15,60000};
    private static readonly int[] AdvancedStep = {1,1,1,1,100};
    private static readonly int[] LinkTimeFields={37,0,1,-1};
    private static readonly string[] LinkTimeNames={"下注倒计时","比赛时间","结果展示时间","收分等待（固定）"};
    private static readonly int[] LinkTimeMin={5,5000,1000,10};
    private static readonly int[] LinkTimeMax={120,60000,10000,10};
    private static readonly int[] LinkTimeStep={1,500,500,0};
    private void AdjustLinkTimes(int direction)
    {
        if(HostSettingsReadOnly) { deviceStatus="跟随主机，只读"; return; }
        if(selectedRow>=LinkTimeFields.Length) return;
        int row=selectedRow,field=LinkTimeFields[row];
        if(field<0) return;
        draft[field]=Step(draft[field],direction,LinkTimeMin[row],LinkTimeMax[row],LinkTimeStep[row]);
    }
    private void DrawLinkTimes()
    {
        int start=(selectedRow/6)*6;
        for(int i=start;i<Mathf.Min(start+6,LinkTimeFields.Length+2);i++) {
            float y=124+(i-start)*35;
            string label=i<LinkTimeFields.Length?LinkTimeNames[i]:i==LinkTimeFields.Length?"保存并退出":"不保存退出";
            DrawColored(new Rect(115,y,260,24),label,smallStyle,i==selectedRow?Cyan():Color.white);
            if(i<LinkTimeFields.Length) {
                int field=LinkTimeFields[i];
                string value=field<0?"10秒":field==37?draft[field]+"秒":(draft[field]/1000f).ToString("0.0")+"秒";
                DrawColored(new Rect(405,y,175,24),value,smallStyle,HostSettingsReadOnly?Color.gray:i==selectedRow?Cyan():Color.white);
            }
        }
    }

    private void BindDevice()
    {
        if (Device == boundDevice) return;
        UnbindDevice(); boundDevice = Device;
        if (boundDevice == null) return;
        boundDevice.SettingsChanged += DeviceSettings;
        boundDevice.AudioChanged += AudioDeviceSettings;
        boundDevice.Result += DeviceResult;
        boundDevice.ServiceState += DeviceService;
        boundDevice.MenuKey += DeviceKey;
        boundDevice.Disconnected += DeviceDisconnected;
        boundDevice.LockChanged += DeviceLockChanged;
        boundDevice.Send = displayController.SendMachineCommand;
    }
    private void UnbindDevice()
    {
        if (boundDevice == null) return;
        boundDevice.SettingsChanged -= DeviceSettings; boundDevice.Result -= DeviceResult;
        boundDevice.AudioChanged -= AudioDeviceSettings;
        boundDevice.ServiceState -= DeviceService; boundDevice.MenuKey -= DeviceKey;
        boundDevice.Disconnected -= DeviceDisconnected;
        boundDevice.LockChanged -= DeviceLockChanged;
        boundDevice = null;
    }
    private void DeviceDisconnected()
    {
        lockReportOpen=false;
        audioSaveRequest=0; audioAccepted=audioDirty=false;
        saveRequest=authRequest=reportRequest=maintenanceRequest=lockRequest=lockConfigRequest=draftRevision=0;
        saveAccepted=authenticatedHere=reloadOnSnapshot=false;
        authForReport=reportClearAfterAuth=reportClearInFlight=lockWasActive=false;
        maintenanceAction=0; maintenanceYes=false;
        localMenuVisible=false; deviceStatus="waiting";
    }
    private void DeviceService(bool open)
    {
        if (Device!=null && Device.HasLockState && Device.Lock.Locked) return;
        if (open) {
            if (!localMenuVisible) { LoadValues(); Open(SettingsPage.Root, 0); authenticatedHere = false; }
            if (Device != null && Device.Send != null) {
                if (!Device.HasSettings) Device.Send("SETTINGS_GET");
                if (!Device.HasAccount) Device.Send("ACCOUNT_GET");
            }
        } else { localMenuVisible = false; currentPage = SettingsPage.Root; selectedRow = 0; }
    }
    private void DeviceLockChanged()
    {
        if (Device==null || !Device.HasLockState) return;
        if (Device.Lock.Locked) {
            if(!lockWasActive) {lockReportOpen=false;localMenuVisible=true;currentPage=SettingsPage.Root;}
            lockWasActive=true;
            if(!lockReportOpen) return;
            if (currentPage!=SettingsPage.LockReport) {
                Array.Clear(lockDigits,0,lockDigits.Length); lockCursor=0;
                deviceStatus=string.Empty;
            }
            Open(SettingsPage.LockReport,0);
            if(!Device.Lock.StorageReady) deviceStatus="打码记录存储异常";
        } else if (lockWasActive) {
            localMenuVisible=false; currentPage=SettingsPage.Root; selectedRow=0;
            deviceStatus="解码成功";
        }
        if(!Device.Lock.Locked) {lockWasActive=false;lockReportOpen=false;}
    }
    private void LoadLockValues()
    {
        if(Device==null || !Device.HasLockState) return;
        lockModeDraft=(int)Device.Lock.Mode;
        lockMinutesDraft=(int)Device.Lock.Interval;
        lockCoinsDraft=(int)Device.Lock.ProfitCoins;
    }
    private void SaveLockConfig()
    {
        if(Device==null || !Device.HasLockState || !Device.Lock.StorageReady) { deviceStatus="打码记录未就绪"; return; }
        if((lockModeDraft==1 && lockMinutesDraft==0) || (lockModeDraft==2 && lockCoinsDraft==0) ||
           lockMinutesDraft>1000000 || lockCoinsDraft>1000000) { deviceStatus="请输入有效的打码阈值"; return; }
        lockConfigRequest=Device.Request("LOCK_CONFIG",",base_rev="+Device.Lock.Revision+
            ",mode="+lockModeDraft+",minutes="+lockMinutesDraft+",coins="+lockCoinsDraft);
        deviceStatus=lockConfigRequest==0?Device.Error:"正在保存打码设置";
    }
    private void DeviceSettings()
    {
        if(Device==null || !Device.HasSettings) return;
        if(HostSettingsReadOnly && localMenuVisible && saveRequest==0) {
            int localId=branchNumber;
            LoadValues(); branchNumber=localId;
        }
        AudioListener.volume=Device.Values[Device.Values[22]==0?13:24]/16f;
        if(reloadOnSnapshot) { reloadOnSnapshot=false; LoadValues(); }
        if (saveRequest != 0 && saveAccepted && Device.Revision != draftRevision) {
            saveRequest = 0; saveAccepted = false; LoadValues(); deviceStatus = "已保存到设备"; Open(returnPage, returnRow);
        } else if (!localMenuVisible || draftRevision == 0) LoadValues();
    }
    private void DeviceResult(uint id, string status)
    {
        if(AudioDeviceResult(id,status)) return;
        deviceStatus = status == "OK" ? string.Empty : MachineSettingsClient.Translate(status);
        if (id == saveRequest) {
            saveAccepted = status == "OK";
            if (!saveAccepted) { saveRequest = 0; if (status == "CONFLICT" || status == "TIMEOUT" || status == "STORAGE_ERROR") reloadOnSnapshot=true; }
            else DeviceSettings();
        }
        if (id == authRequest) {
            authRequest = 0; passwordError = status != "OK";
            if (!passwordError) {
                authenticatedHere = true;
                if (authForReport) {
                    bool clear=reportClearAfterAuth;
                    authForReport=false;
                    RequestReport(clear);
                } else { Open(SettingsPage.SystemSettings, 0); nextLockRefresh=0f; }
            }
        }
        if (id == reportRequest) {
            reportRequest = 0;
            if(status=="OK") Open(reportClearInFlight?SettingsPage.BranchMenu:SettingsPage.LockReport,
                                   reportClearInFlight?2:0);
        }
        if (maintenanceRequest!=0U && id == maintenanceRequest) {
            maintenanceRequest=0;
            if(status=="OK") {
                if(displayController!=null) displayController.ClearWinnerHistory();
                int row=maintenanceAction==2?8:7;
                deviceStatus=maintenanceAction==2?"已恢复出厂设置":"账目已清除";
                maintenanceAction=0; maintenanceYes=false; authenticatedHere=false; reloadOnSnapshot=true;
                Open(SettingsPage.SingleMenu,row);
            } else deviceStatus=MachineSettingsClient.Translate(status);
        }
        if (id == lockRequest) {
            lockRequest=0;
            deviceStatus=status=="OK"?"报账成功":MachineSettingsClient.Translate(status);
            if(status=="OK") {
                if(Device.HasLockState && Device.Lock.Locked) {localMenuVisible=false;currentPage=SettingsPage.Root;}
                else Open(SettingsPage.SingleMenu,3);
            } else if(status=="REPORT_EXPIRED") {
                Array.Clear(lockDigits,0,lockDigits.Length);lockCursor=0;Device.NewReportSnapshot();
            }
        }
        if (id == lockConfigRequest) {
            lockConfigRequest=0;
            deviceStatus=status=="OK"?"打码设置已保存":MachineSettingsClient.Translate(status);
            if(status=="OK") Open(SettingsPage.SystemSettings,1);
        }
    }
    private void LoadValues()
    {
        if (Device == null || !Device.HasSettings) return;
        draft = (int[])Device.Values.Clone(); draftRevision = Device.Revision;
        machineMode=draft[22]; branchNumber=draft[23]; branchVolume=draft[24]; branchType=draft[25]; branchSource=draft[26];
        coinPointIndex=Array.IndexOf(CoinPoints,draft[2]); difficultyIndex=Array.IndexOf(OddsProfiles.Rates,draft[6]); ticketCoins=draft[21];
        lionMaxBet=draft[19]; otherMaxBet=draft[20]; minimumBetIndex=Array.IndexOf(MinimumBets,draft[3]);
        singleVolume=draft[13]; multiplierIndex=draft[18]; singleType=draft[27]; singleSource=draft[28];
        systemMachineNumber=draft[14]; systemFormula=draft[30]; systemPassword=0;
    }
    private void SaveAndReturn(SettingsPage page, int row)
    {
        if(Device==null || !Device.HasSettings) { deviceStatus="等待设备参数"; return; }
        if(currentPage==SettingsPage.BranchParameters) singleType=branchType;
        else if(currentPage==SettingsPage.SingleParameters2) branchType=singleType;
        if(HostSettingsReadOnly) {
            draft[0]=Device.Values[0]; draft[1]=Device.Values[1]; draft[37]=Device.Values[37];
            minimumBetIndex=Array.IndexOf(MinimumBets,Device.Values[3]);
            branchVolume=Device.Values[24]; branchType=Device.Values[25]; branchSource=Device.Values[26];
        }
        draft[22]=machineMode; draft[23]=branchNumber; draft[24]=branchVolume; draft[25]=branchType; draft[26]=branchSource;
        draft[2]=CoinPoints[coinPointIndex]; draft[21]=ticketCoins;
        draft[19]=lionMaxBet; draft[20]=otherMaxBet; draft[3]=MinimumBets[minimumBetIndex];
        draft[6]=OddsProfiles.Rates[difficultyIndex];
        draft[13]=singleVolume; draft[18]=multiplierIndex; draft[27]=singleType; draft[28]=singleSource;
        draft[14]=systemMachineNumber; draft[30]=systemFormula; draft[31]=systemPassword;
        OddsProfiles.Apply(draft,multiplierIndex);
        if(HostSettingsReadOnly) {
            int id=draft[23],mode=draft[22],input=draft[28];
            draft=(int[])Device.Values.Clone(); draft[23]=id; draft[22]=mode; draft[28]=input; draft[31]=0;
        }
        if(!MachineSettingsClient.Validate(draft)) { deviceStatus="参数组合无效"; return; }
        returnPage=page; returnRow=row; saveAccepted=false;
        saveRequest=Device.Apply(draft,draftRevision);
        deviceStatus=saveRequest==0?Device.Error:"正在保存到设备";
    }
    private void RequestReport(bool clear)
    {
        if(Device==null || !Device.HasAccount) { deviceStatus="等待设备账目"; return; }
        if(!authenticatedHere) {
            authForReport=true; reportClearAfterAuth=clear;
            deviceStatus="报账操作需要系统密码"; OpenSystemPassword(); return;
        }
        reportClearInFlight=clear;
        reportRequest=Device.Request(clear?"ACCOUNT_CLEAR":"ACCOUNT_REPORT",",base_rev="+Device.Account["reports"]);
    }
    private void CancelPasswordEntry()
    {
        bool forReport=authForReport, clear=reportClearAfterAuth;
        authForReport=false;
        if(maintenanceAction!=0) { int row=maintenanceAction==2?8:7; maintenanceAction=0; Open(SettingsPage.SingleMenu,row); }
        else if(forReport) Open(clear?SettingsPage.BranchMenu:SettingsPage.LockReport,clear?2:0);
        else Open(SettingsPage.SingleMenu,4);
    }
    private void BeginMaintenance(int action)
    {
        if(HostSettingsReadOnly) { deviceStatus="跟随主机，只读"; return; }
        maintenanceAction=action; maintenanceYes=false; deviceStatus=string.Empty;
        Open(SettingsPage.MaintenanceConfirm,action==1?7:8);
    }
    private void ConfirmMaintenance()
    {
        if(!maintenanceYes) { CancelMaintenance(); return; }
        if(Device==null || !Device.HasSettings || maintenanceAction==0) return;
        string command=maintenanceAction==1?"ACCOUNT_RESET":"FACTORY_RESET";
        maintenanceRequest=Device.Request(command,",base_rev="+Device.Revision);
        deviceStatus=maintenanceRequest==0?Device.Error:(maintenanceAction==1?"正在清除账目":"正在恢复出厂设置");
    }
    private void CancelMaintenance()
    {
        int row=maintenanceAction==2?8:7;
        maintenanceAction=0; maintenanceYes=false; deviceStatus=string.Empty;
        Open(SettingsPage.SingleMenu,row);
    }
    private void DeviceKey(string key)
    {
        if(key=="REPORT" && Device!=null && Device.HasSettings) {
            lockReportOpen=true; Open(SettingsPage.LockReport,0); return;
        }
        if(Device!=null && Device.HasLockState && Device.Lock.Locked && !lockReportOpen) return;
        if(!ShouldRender || Device==null || !Device.HasSettings || Device.Busy) return;
        if((Device.HasLockState && Device.Lock.Locked) || currentPage==SettingsPage.LockReport) {
            if(key=="UP") ChangeLockDigit(1);
            else if(key=="DOWN") ChangeLockDigit(-1);
            else if(key=="LEFT") MoveLockCursor(-1);
            else if(key=="RIGHT") MoveLockCursor(1);
            else if(key=="CONFIRM") SubmitLockCode();
            else if(key=="BACK" && (!Device.HasLockState || !Device.Lock.Locked)) Open(SettingsPage.SingleMenu,3);
            return;
        }
        if(currentPage==SettingsPage.SystemPassword) {
            if(key=="UP") ChangePasswordDigit(1); else if(key=="DOWN") ChangePasswordDigit(-1);
            else if(key=="LEFT") MovePasswordCursor(-1); else if(key=="RIGHT") MovePasswordCursor(1);
            else if(key=="CONFIRM") ConfirmPassword(); else if(key=="BACK") CancelPasswordEntry();
        } else if(currentPage==SettingsPage.SystemValueEditor) {
            if(key=="UP") ChangeEditorDigit(1); else if(key=="DOWN") ChangeEditorDigit(-1);
            else if(key=="LEFT") editorCursor=Mathf.Max(0,editorCursor-1); else if(key=="RIGHT") editorCursor=Mathf.Min(editorDigitCount-1,editorCursor+1);
            else if(key=="CONFIRM") ConfirmSystemValueEditor(); else if(key=="BACK") ReturnFromValueEditor();
        } else if(currentPage==SettingsPage.ReportConfirm) {
            if(key=="LEFT") reportYes=true; else if(key=="RIGHT") reportYes=false;
            else if(key=="CONFIRM") ConfirmReport(); else if(key=="BACK") Open(SettingsPage.LockReport,0);
        } else if(currentPage==SettingsPage.MaintenanceConfirm) {
            if(key=="LEFT") maintenanceYes=true; else if(key=="RIGHT") maintenanceYes=false;
            else if(key=="CONFIRM") ConfirmMaintenance(); else if(key=="BACK") CancelMaintenance();
        } else if(currentPage==SettingsPage.DataView) {
            if(key=="LEFT" || key=="UP") dataPage=(dataPage+DataPageCount-1)%DataPageCount;
            else if(key=="RIGHT" || key=="DOWN") dataPage=(dataPage+1)%DataPageCount;
            else if(key=="CONFIRM" || key=="BACK") Open(SettingsPage.Root,3);
        } else if(currentPage==SettingsPage.ProbabilityDetails) {
            if(key=="LEFT" || key=="RIGHT" || key=="UP" || key=="DOWN") probabilityPage=1-probabilityPage;
            else if(key=="CONFIRM" || key=="BACK") Open(SettingsPage.Prize,1);
        } else if(currentPage==SettingsPage.LockReport) {
            if(key=="CONFIRM" || key=="BACK") Open(SettingsPage.SingleMenu,3);
        } else {
            if(key=="UP") MoveSelection(-1); else if(key=="DOWN") MoveSelection(1);
            else if(key=="LEFT") SelectAdjustmentDirection(-1); else if(key=="RIGHT") SelectAdjustmentDirection(1);
            else if(key=="CONFIRM") ConfirmSelection(); else if(key=="BACK") NavigateBack();
        }
    }
    private void MoveLockCursor(int direction)
    {
        lockCursor=Mathf.Clamp(lockCursor+direction,0,lockDigits.Length-1);
    }
    private void ChangeLockDigit(int direction)
    {
        lockDigits[lockCursor]=(lockDigits[lockCursor]+direction+10)%10;
        deviceStatus=string.Empty;
    }
    private void SubmitLockCode()
    {
        if(Device==null || Device.Report==null) return;
        if(Device.Report.Algorithm!=2U) {deviceStatus="请先升级GD32报账固件至12070001";return;}
        lockRequest=Device.Request("REPORT_CODE",",q="+Device.Report.Request+",value="+GetDigitsValue(lockDigits,lockDigits.Length).ToString("D8"));
        deviceStatus=lockRequest==0?Device.Error:"正在校验解码值";
    }
    private static string[] BuildReportValues(MachineSettingsClient.ReportInfo r)
    {
        return new[]{r.Minutes.ToString()+"分钟",r.Number,
            r.Total.ToString("0.00",CultureInfo.InvariantCulture)+"币",
            r.Current.ToString("0.00",CultureInfo.InvariantCulture)+"币",
            r.Count.ToString(),r.Check.ToString("D8")};
    }
    private void DrawLockReport()
    {
        if(Device==null || Device.Report==null) {
            DrawColored(new Rect(78,154,450,26),Device==null || string.IsNullOrEmpty(Device.Error)?"waiting":Device.Error,menuStyle,Color.white);
            return;
        }
        var r=Device.Report;
        string[] labels={"时间","机台号","总账","当期账","报账次数","校验码"};
        string[] values=BuildReportValues(r);
        for(int i=0;i<labels.Length;i++) {
            float y=124+i*29;
            DrawColored(new Rect(86,y,118,24),labels[i],smallStyle,Cyan());
            var numberStyle=new GUIStyle(smallStyle);
            while(numberStyle.fontSize>9 && numberStyle.CalcSize(new GUIContent(values[i])).x>330) numberStyle.fontSize--;
            DrawColored(new Rect(222,y,330,24),values[i],numberStyle,Color.white);
        }
        if(r.Algorithm!=2U) {DrawColored(new Rect(78,315,470,25),"需升级GD32至12070001后使用手机解码",hintStyle,Color.white);return;}
        DrawColored(new Rect(78,315,172,25),"输入解码值",menuStyle,Color.white);
        for(int i=0;i<lockDigits.Length;i++) {
            float x=275+i*31;
            DrawColored(new Rect(x,315,30,28),lockDigits[i].ToString(),valueStyle,i==lockCursor?Cyan():Color.white);
            if(i==lockCursor) DrawColorRect(new Rect(x,343,17,2),Cyan());
        }
    }
    private void AdjustAdvanced(int direction)
    {
        if(selectedRow>=AdvancedFields.Length) return;
        if(selectedRow==0) return;
        int field=AdvancedFields[selectedRow], value=draft[field];
        if(field==35 || field==36) {
            if(value==255) value=direction>0?0:AdvancedMax[selectedRow];
            else { value+=direction; if(value<0 || value>AdvancedMax[selectedRow]) value=255; }
            draft[field]=value;
        } else {
            draft[field]=Step(value,direction,AdvancedMin[selectedRow],AdvancedMax[selectedRow],AdvancedStep[selectedRow]);
            if(field>=7 && field<=12) draft[18]=multiplierIndex=0;
        }
    }
    private void DrawAdvanced()
    {
        int start=(selectedRow/6)*6;
        for(int i=start;i<Mathf.Min(start+6,AdvancedFields.Length+2);i++) {
            float y=124+(i-start)*35;
            string label=i<AdvancedFields.Length?AdvancedNames[i]:(i==AdvancedFields.Length?"保存并退出":"不保存退出");
            DrawColored(new Rect(115,y,205,24),label,menuStyle,i==selectedRow?Cyan():Color.white);
            if(i==selectedRow) DrawCursor(80,y);
            if(i>=AdvancedFields.Length) continue;
            int field=AdvancedFields[i],v=draft[field];
            string value=i==0?"1币"+CoinPoints[coinPointIndex]+"分":FormatAdvancedValue(field,v);
            DrawColored(new Rect(355,y,175,24),value,smallStyle,i==selectedRow?Cyan():Color.white);
        }
    }
    private static string FormatAdvancedValue(int field,int value)
    {
        if(field==18) return value==0?"自定义":"第"+value+"组";
        if(field==6) return "设备概率模型";
        if(field==33) return (value/100m).ToString("0.00")+"%";
        if(field==41 || field==42) return value+"%";
        if(field==17 || field==39 || field==40) return value+"局";
        if(field==43) return value+"分";
        if(field==37 || field==17) return value+"秒";
        if(field==38) return value+"币";
        if(field>=34 && field<=36) return value==255?"未配置":(field==36?"OUT":"IN")+(value+1);
        return value.ToString();
    }
    private void DrawDeviceStatus()
    {
        string status=deviceStatus;
        if(Device==null || !Device.HasSettings) status="waiting";
        else if(!Device.StorageReady) status="EEPROM未就绪，无法保存或开始新一局";
        else if(Device.Busy) status="waiting";
        else if(status=="waiting") status=string.Empty;
        if(!string.IsNullOrEmpty(status)) DrawColored(new Rect(72,369,500,24),status,smallStyle,Color.white);
    }
    private void DrawMaintenanceConfirm()
    {
        DrawColorRect(new Rect(238,142,350,170),new Color(0.01f,0.12f,0.27f,0.97f));
        bool linked=Device!=null && Device.HasSettings && Device.Values[22]==1;
        string title=maintenanceAction==1?(linked?"确定清除联机账目？":"确定清除单机账目？"):"确定恢复出厂设置？";
        string detail=maintenanceAction==1
            ?(linked?"主从机联机账目及余额归零\n单机账目保留":"余额及单机账目归零\n联机账目保留")
            :"参数、账目、统计和历史记录将重置，身份不变";
        DrawColored(new Rect(260,164,310,28),title,menuStyle,Cyan());
        DrawColored(new Rect(252,205,325,44),detail,smallStyle,Color.white);
        DrawColored(new Rect(270,266,100,27),"【确定】",menuStyle,maintenanceYes?Cyan():Color.white);
        DrawColored(new Rect(440,266,100,27),"【取消】",menuStyle,!maintenanceYes?Cyan():Color.white);
    }
    public static string FormatAppearanceRate(ulong count,decimal rounds)
    {
        return rounds<=0?"--":((decimal)count*100m/rounds).ToString("0.00")+"%";
    }
    private bool NetworkHost { get { return Device!=null && Device.HasSettings && Device.Values[22]==1 && Device.Values[23]==1; } }
    private int DataPageCount { get { return NetworkHost?8:5; } }
    private static string ReturnRate(decimal bet,decimal award)
    { return bet==0?"--":(100m*award/bet).ToString("0.00")+"%"; }
    private void AccountRow(float y,string[] cells,bool header)
    {
        for(int i=0;i<cells.Length;i++) {
            float width=544f/cells.Length;
            string value=cells[i];
            float size=smallStyle.CalcSize(new GUIContent(value)).x;
            GUIStyle style=smallStyle;
            if(size>width-3 && smallStyle.fontSize>0)
                style=new GUIStyle(smallStyle){fontSize=Mathf.Max(8,(int)(smallStyle.fontSize*(width-3)/size))};
            DrawColored(new Rect(48+i*width,y,width,23),value,style,header?Cyan():Color.white);
        }
    }
    private void DrawNetworkData()
    {
        var rows=Device.Network;
        if(rows==null) { DrawColored(new Rect(70,190,500,28),"联机账目同步中",menuStyle,Cyan()); return; }
        int online=0,waiting=0,offline=0,details=0;
        decimal bet=0,win=0,bonus=0,hits=0,combos=0;
        if(dataPage==6) AccountRow(118,new[]{"机号","累计押分","累计中分","分差","返奖率"},true);
        for(int i=0;i<8;i++) {
            var n=rows[i]; bool ready=n.Status==2 || n.Status==3;
            if(ready) {
                online++; bet+=n.Bet; win+=n.Award;
                if(n.Status==3) { details++; bonus+=n.Bonus; hits+=n.Hits; combos+=n.Combos; }
            } else if(n.Status==4) offline++;
            else if(n.Status==1) waiting++;
            if(dataPage==6) {
                string state=n.Status==4?"离线":n.Status==1?"同步中":"--";
                AccountRow(142+i*24,new[]{(i+1)+"号",ready?n.Bet.ToString():state,ready?n.Award.ToString():"--",
                    ready?((decimal)n.Bet-n.Award).ToString():"--",ready?ReturnRate(n.Bet,n.Award):"--"},false);
            }
        }
        if(dataPage==5) {
            AccountRow(129,new[]{"累计押分","累计中分","押分减中分","实际返奖率"},true);
            AccountRow(160,new[]{bet.ToString(),win.ToString(),(bet-win).ToString(),ReturnRate(bet,win)},false);
            AccountRow(209,new[]{"组合开出（机次）","彩金实付（机次）","累计彩金（分）"},true);
            if(details==online && waiting==0) AccountRow(240,new[]{combos.ToString(),hits.ToString(),bonus.ToString()},false);
            else AccountRow(240,new[]{"明细同步中"},false);
            AccountRow(293,new[]{"在线合计 "+online+" 台　同步中 "+waiting+" 台　离线 "+offline+" 台"},true);
        }
        if(dataPage==7) {
            if(details!=online || waiting!=0) { AccountRow(190,new[]{"动物明细同步中 "+details+"/"+(online+waiting)},true); return; }
            AccountRow(123,new[]{"动物","获胜机次","累计押分","含彩金中分","返奖率"},true);
            for(int a=0;a<6;a++) {
                decimal count=0,b=0,w=0;
                foreach(var n in rows) if(n.Status==3) { count+=n.Wins[a]; b+=n.Bets[a]; w+=n.Awards[a]; }
                if(a==0) w+=bonus;
                AccountRow(155+30*a,new[]{AnimalCatalog.GetName(a+1),count.ToString(),b.ToString(),w.ToString(),ReturnRate(b,w)},false);
            }
        }
    }
    private void DrawDataView()
    {
        if(dataPage>=DataPageCount) dataPage=0;
        if(dataPage>=5) {
            DrawNetworkData();
            string title=dataPage==5?"联机总账":dataPage==6?"各机明细":"联机动物统计";
            AccountRow(343,new[]{(dataPage+1)+"/8　"+title+"（仅已同步在线机台）"},true);
            return;
        }
        if(Device==null || !Device.HasStatistics || !Device.HasAccount) {
            DrawColored(new Rect(82,171,460,28),"waiting",menuStyle,Color.white);
            return;
        }
        ElevenOutcomeTable theory=null;
        if(Device.HasSettings) Device.Tables.TryGetValue(Device.CurrentTableId,out theory);
        if(dataPage==0) {
            string[] headers={"动物","出现次数","出现率","长期概率","累计押分","累计中分"};
            float[] columns={64,132,218,300,386,482};
            for(int col=0;col<headers.Length;col++) DrawColored(new Rect(columns[col],126,col<4?76:96,25),headers[col],smallStyle,Cyan());
            string[] animals={"狮子","大象","大猩猩","斑马","长颈鹿","骆驼"};
            for(int i=0;i<6;i++) {
                float y=161+i*30;
                DrawColored(new Rect(64,y,64,24),animals[i],smallStyle,Color.white);
                DrawColored(new Rect(132,y,80,24),Device.AnimalWins[i].ToString(),smallStyle,Color.white);
                DrawColored(new Rect(218,y,76,24),FormatAppearanceRate(Device.AnimalWins[i],Device.Account["rounds"]),smallStyle,Color.white);
                DrawColored(new Rect(300,y,76,24),theory==null?"--":(theory.Probability(i)*100m).ToString("0.00")+"%",smallStyle,Cyan());
                DrawColored(new Rect(386,y,90,24),Device.AnimalBets[i].ToString(),smallStyle,Color.white);
                DrawColored(new Rect(482,y,96,24),Device.AnimalAwards[i].ToString(),smallStyle,Color.white);
            }
        } else if(dataPage==4) {
            AccountRow(123,new[]{"本机动物","累计押分","含彩金中分","实际返奖率"},true);
            for(int i=0;i<6;i++) {
                decimal award=Device.AnimalAwards[i]+(i==0?(decimal)Device.RewardStats[2]:0m);
                AccountRow(155+30*i,new[]{AnimalCatalog.GetName(i+1),Device.AnimalBets[i].ToString(),award.ToString(),ReturnRate(Device.AnimalBets[i],award)},false);
            }
        } else if(dataPage==1) {
            string[] names={"实体投币","实体吐币","累计押分","累计中分","已玩局数","实际返奖率","开分累计(分)","洗分累计(分)"};
            string[] values={Device.Account["coin_in"].ToString(),Device.Account["coin_out"].ToString(),
                Device.Account["bets"].ToString(),Device.Account["committed"].ToString(),Device.Account["rounds"].ToString(),
                Device.Account["bets"]==0UL?"--":((decimal)Device.Account["committed"]*100m/Device.Account["bets"]).ToString("0.00")+"%",
                Device.Account["service_in"].ToString(),Device.Account["service_out"].ToString()};
            for(int row=0;row<names.Length;row++) {
                float x=74+(row/4)*265,y=150+(row%4)*44;
                DrawColored(new Rect(x,y,150,25),names[row],smallStyle,Cyan());
                DrawColored(new Rect(x+152,y,105,25),values[row],smallStyle,Color.white);
            }
        } else {
            decimal samples=0; foreach(ulong count in Device.OutcomeCounts) samples+=count;
            DrawColored(new Rect(75,118,205,24),"开奖结果",smallStyle,Cyan());
            DrawColored(new Rect(290,118,90,24),"出现次数",smallStyle,Cyan());
            DrawColored(new Rect(390,118,80,24),"实际概率",smallStyle,Cyan());
            DrawColored(new Rect(480,118,95,24),"长期概率",smallStyle,Cyan());
            int first=(dataPage-2)*6;
            for(int row=first;row<Mathf.Min(first+6,11);row++) {
                string name=row<6?AnimalCatalog.GetName(row+1)+"单胜":"狮子＋"+AnimalCatalog.GetName(row-4);
                float y=146+(row-first)*30;
                DrawColored(new Rect(75,y,205,26),name,smallStyle,Cyan());
                DrawColored(new Rect(290,y,90,26),Device.HasOutcomeStatistics?Device.OutcomeCounts[row].ToString():"等待同步",smallStyle,Color.white);
                DrawColored(new Rect(390,y,80,26),Device.HasOutcomeStatistics?FormatAppearanceRate(Device.OutcomeCounts[row],samples):"--",smallStyle,Color.white);
                DrawColored(new Rect(480,y,95,26),theory==null?"--":(theory.OutcomeProbability(row)*100m).ToString("0.00")+"%",smallStyle,Cyan());
            }
        }
        DrawColored(new Rect(100,342,470,23),(dataPage+1)+"/"+DataPageCount+"　累计统计 / "+(theory==null?"等待概率表":"V"+theory.Version),smallStyle,Color.white);
    }

    private static readonly string[] AccountLabels =
    {
        "全部总盈利", "上次总盈利", "本次实际利润", "上分", "投币", "总玩入", "剩余运行时间",
        "线号", "机台号码", "彩票", "下分", "退币", "总玩出", "报码次数"
    };

    // Never substitute coin differences or legacy service point totals for MCU coin amounts.
    private static string AccountAmount<T>(IDictionary<string, T> account, string key, string unit)
    {
        T value;
        if (account == null || !account.TryGetValue(key, out value)) return "--";
        return Convert.ToDecimal(value, CultureInfo.InvariantCulture)
            .ToString("0.##", CultureInfo.InvariantCulture) + unit;
    }

    private static string RemainingRuntime(MachineSettingsClient.LockInfo state)
    {
        if (state == null) return "--";
        if (state.Mode == 0) return "未启用";
        if (state.Mode != 1) return "--";
        uint minutes = state.Cycle >= state.Interval ? 0U : state.Interval - state.Cycle;
        return minutes.ToString(CultureInfo.InvariantCulture) + "分钟";
    }

    private static string[] BuildAccountValues<T>(IDictionary<string, T> account, bool hasSettings,
        int networkId, int machineNumber, MachineSettingsClient.LockInfo lockState)
    {
        return new[]
        {
            AccountAmount(account, "profit_total", "币"),
            AccountAmount(account, "profit_prior", "币"),
            AccountAmount(account, "profit_current", "币"),
            AccountAmount(account, "service_in_coins", "币"),
            AccountAmount(account, "cycle_coin_in", "枚"),
            AccountAmount(account, "bets", "分"),
            RemainingRuntime(lockState),
            hasSettings ? networkId.ToString(CultureInfo.InvariantCulture) : "--",
            hasSettings ? machineNumber.ToString(CultureInfo.InvariantCulture) : "--",
            AccountAmount(account, "tickets", "张"),
            AccountAmount(account, "service_out_coins", "币"),
            AccountAmount(account, "cycle_coin_out", "枚"),
            AccountAmount(account, "committed", "分"),
            AccountAmount(account, "reports", "次")
        };
    }

    private void OpenLiveAccount(SettingsPage page)
    {
        Open(page, 0);
        nextLockRefresh = Time.realtimeSinceStartup + 60f;
        if (Device == null || Device.Send == null) return;
        Device.SelectAccount(page==SettingsPage.BranchAccount?1:0);
        Device.Send("LOCK_GET");
    }

    private void DrawLiveAccount()
    {
        bool settingsReady = Device != null && Device.HasSettings;
        var values = BuildAccountValues(
            Device != null && Device.HasAccount && Device.AccountMode==(currentPage==SettingsPage.BranchAccount?1:0) ? Device.Account : null,
            settingsReady, settingsReady ? Device.Values[23] : 0,
            settingsReady ? Device.Values[14] : 0,
            Device != null && Device.HasLockState ? Device.Lock : null);
        if(Device!=null && !string.IsNullOrEmpty(Device.RegisteredNumber)) values[8]=Device.RegisteredNumber;
        DrawAccountColumn(74, 0, values);
        DrawAccountColumn(334, 7, values);
        DrawAccountExit(310);
    }
}

