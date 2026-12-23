using System;
using System.Collections.Generic;
using System.Globalization;

// V3.2 management frames are independent of animation sequence numbers.
public sealed class MachineSettingsClient
{
    public sealed class LockInfo
    {
        public bool StorageReady, Locked;
        public uint Interval, Cycle, Total, Mode, ProfitCoins, GainCoins, Revision, H1, H2, H3, H4, H6;
        public long H5;
    }
    public const int Count = 44;
    public sealed class ReportInfo {
        public uint Request,Minutes,Count,Check,Algorithm;
        public int Mode;
        public string Number;
        public decimal Total,Current;
    }
    public ReportInfo Report { get; private set; }
    public string RegisteredNumber { get; private set; }
    public string FirmwareVersion { get; private set; }
    public string UpgradeUid { get; private set; }
    public uint UpgradeRelease { get; private set; }
    private bool reportRefreshPending;
    private uint reportSnapshotRequest;
    public void NewReportSnapshot()
    {
        if(pending!=null && pending.StartsWith("REPORT_GET:",StringComparison.Ordinal)) pending=null;
        Report=null; reportSnapshotRequest=0; reportRefreshPending=true;
    }
    public readonly int[] Values = new int[Count];
    public readonly int[] AudioVolumes = new int[4];
    public bool HasAudio { get; private set; }
    public bool AudioStorageReady { get; private set; }
    public uint AudioRevision { get; private set; }
    public event Action AudioChanged;
    public Dictionary<string, decimal> Account = new Dictionary<string, decimal>();
    private decimal[] profitValues;
    private uint profitReport;
    private uint profitFlags;
    private decimal[] sensorCoins;
    private decimal[] periodCoins;
    private static readonly string[] ProfitKeys={"profit_prior","profit_current","profit_total","service_in_coins","service_out_coins"};
    public int AccountMode { get; private set; } = -1;
    private int requestedAccountMode=-1,profitMode=-1;
    public void SelectAccount(int mode)
    {
        requestedAccountMode=mode; AccountMode=-1; profitMode=-1;
        HasAccount=false; Account.Clear(); profitValues=null; sensorCoins=periodCoins=null;
        if(Send!=null) Send("ACCOUNT_GET:mode="+mode.ToString(CultureInfo.InvariantCulture));
    }
    private void MergeProfit()
    {
        if(profitValues==null || !HasAccount || AccountMode!=profitMode || Account["reports"]!=profitReport) return;
        Account["profit_flags"]=profitFlags;
        if(sensorCoins!=null) { Account["coin_in"]=sensorCoins[0]; Account["coin_out"]=sensorCoins[1]; }
        if(periodCoins!=null) { Account["cycle_coin_in"]=periodCoins[0]; Account["cycle_coin_out"]=periodCoins[1]; }
        for(int i=0;i<ProfitKeys.Length;i++) {
            bool unknown=(profitFlags&1U)!=0U && (i==0 || i==2) || (profitFlags&2U)!=0U && i==1;
            if(unknown) Account.Remove(ProfitKeys[i]); else Account[ProfitKeys[i]]=profitValues[i];
        }
    }
    public readonly ulong[] AnimalWins = new ulong[6];
    public readonly ulong[] AnimalBets = new ulong[6];
    public readonly ulong[] AnimalAwards = new ulong[6];
    public readonly ulong[] RewardStats = new ulong[6];
    public readonly ulong[] OutcomeCounts = new ulong[11];
    public ulong DoublePaid { get; private set; }
    public readonly Dictionary<int, ElevenOutcomeTable> Tables = new Dictionary<int, ElevenOutcomeTable>();
    public bool HasOutcomeStatistics { get; private set; }
    public bool HasStatistics { get; private set; }
    private byte statisticsParts;
    public bool HasSettings { get; private set; }
    public bool HasAccount { get; private set; }
    public bool StorageReady { get; private set; }
    public bool HasLockState { get; private set; }
    public LockInfo Lock { get; private set; }
    public uint Revision { get; private set; }
    public int SettingsSchema { get; private set; }
    public int CurrentTableId { get { return SettingsSchema>=7?OddsProfiles.ConfigId(Values):Values[6]/100; } }
    public string Error { get; private set; }
    public bool Busy { get { return pending != null; } }
    public event Action SettingsChanged;
    public event Action<uint, string> Result;
    public event Action<string> MenuKey;
    public event Action<bool> ServiceState;
    public event Action Disconnected;
    public event Action LockChanged;
    public Func<string, bool> Send;
    private uint nextRequest = (uint)(DateTime.UtcNow.Ticks & 0x7fffffff);
    private uint pendingId;
    private string pending;
    private double sentAt;
    private int attempts;
    private static readonly string[] AccountKeys = { "coin_in", "coin_out", "in_value", "out_value", "committed", "bets", "rounds", "jackpots", "tickets", "seconds", "reports", "report_in", "report_out", "report_in_value", "report_out_value", "pace", "big_debt", "credit", "win", "pending" };

    public void Reset()
    {
        ResetNetworkLedger();
        Report=null; RegisteredNumber=null; FirmwareVersion=null; UpgradeUid=null; UpgradeRelease=0; reportSnapshotRequest=0; reportRefreshPending=false;
        HasSettings = HasAccount = StorageReady = HasLockState = false;
        HasAudio=AudioStorageReady=false; AudioRevision=0;
        HasStatistics=false; statisticsParts=0; Tables.Clear(); HasOutcomeStatistics=false;
        Lock = null;
        pending = null; Error = "等待设备同步";
        Revision=0;
        profitValues=null; sensorCoins=periodCoins=null; Account.Clear();
        requestedAccountMode=AccountMode=profitMode=-1;
        if (Disconnected != null) Disconnected();
    }
    public uint Request(string command, string suffix)
    {
        if (Busy) { Error = "正在等待设备确认"; return 0; }
        if (++nextRequest == 0) nextRequest = 1;
        string line = command + ":req=" + nextRequest.ToString(CultureInfo.InvariantCulture) + suffix;
        if (Send == null || !Send(line)) { Error = "设备未连接"; return 0; }
        pendingId = nextRequest; pending = line; attempts = 1; sentAt = Now(); Error = "等待设备确认";
        return pendingId;
    }
    public uint Apply(int[] values, uint revision)
    {
        if (!HasSettings || !StorageReady || !Validate(values) || (SettingsSchema==8 && values[33]>1000)) { Error = "设备参数或存储未就绪"; return 0; }
        string[] parts = new string[Count];
        for (int i = 0; i < Count; i++) parts[i] = values[i].ToString(CultureInfo.InvariantCulture);
        return Request("SETTINGS_APPLY", ",schema="+(SettingsSchema>=8?8:SettingsSchema>=7?7:6)+",base_rev=" + revision + ",values=" + string.Join("|", parts));
    }
    public uint ApplyAudio(int[] levels,uint revision)
    {
        if(!HasAudio || !AudioStorageReady || levels==null || levels.Length!=4) { Error="音量参数未就绪"; return 0; }
        foreach(int level in levels) if(level<0 || level>100) { Error="音量超出范围"; return 0; }
        return Request("VSET",",v=1,base="+revision+",m="+levels[0]+",b="+levels[1]+",n="+levels[2]+",e="+levels[3]);
    }
    public void Tick()
    {
        if(reportRefreshPending && pending==null && Send!=null) {
            uint id=Request("REPORT_GET","");
            if(id!=0) { reportSnapshotRequest=id; reportRefreshPending=false; }
        }
        if (pending == null || Now() - sentAt < 2) return;
        sentAt = Now();
        if (attempts++ >= 4) {
            uint id = pendingId; bool lockCode=pending.StartsWith("LOCK_CODE:",StringComparison.Ordinal) || pending.StartsWith("REPORT_CODE:",StringComparison.Ordinal);
            bool lockConfig=pending.StartsWith("LOCK_CONFIG:",StringComparison.Ordinal);
            pending = null; Error = lockCode ? "解码确认超时，请查询打码状态" : "确认超时，请重新读取设备参数";
            if (Send != null) Send(lockCode || lockConfig ? "LOCK_GET" : "SETTINGS_GET");
            if(HasAudio && Send!=null) Send("VGET");
            if (Result != null) Result(id, "TIMEOUT");
        } else if (Send != null) Send(pending);
    }
    private static double Now() { return DateTime.UtcNow.Ticks / (double)TimeSpan.TicksPerSecond; }
    public static bool IsFrame(string line)
    {
        return line != null && (line.StartsWith("SETTINGS_SNAPSHOT:", StringComparison.Ordinal) ||
            line.StartsWith("ACCOUNT_SNAPSHOT:", StringComparison.Ordinal) || line.StartsWith("CONTROL_RESULT:", StringComparison.Ordinal) ||
            line.StartsWith("MENU_KEY:", StringComparison.Ordinal) || line.StartsWith("SERVICE_STATE:", StringComparison.Ordinal) ||
            line.StartsWith("A:", StringComparison.Ordinal) || line.StartsWith("D:", StringComparison.Ordinal) ||
            line.StartsWith("Z:", StringComparison.Ordinal) || line.StartsWith("Q:", StringComparison.Ordinal) || line.StartsWith("E:", StringComparison.Ordinal) ||
            line.StartsWith("L:", StringComparison.Ordinal) || line.StartsWith("V:", StringComparison.Ordinal) || line.StartsWith("G:",StringComparison.Ordinal) ||
            line.StartsWith("P:",StringComparison.Ordinal) || line.StartsWith("I:",StringComparison.Ordinal) || line.StartsWith("FW:",StringComparison.Ordinal) || line.StartsWith("UC:",StringComparison.Ordinal));
    }
    private static ulong Unsigned(Dictionary<string, string> f, string key)
    {
        string text; ulong n;
        if (!f.TryGetValue(key, out text) || !ulong.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out n))
            throw new FormatException("Missing or invalid " + key);
        return n;
    }
    public sealed class Station
    {
        public int Status;
        public ulong Bet, Award, Bonus, Combos, Hits;
        public readonly ulong[] Wins=new ulong[6],Bets=new ulong[6],Awards=new ulong[6];
    }
    private Station[] pendingNetwork,network;
    private uint networkGeneration,networkRound;
    private int nextPart;
    private double networkTime;
    public Station[] Network { get { return Now()-networkTime<4.0?network:null; } }
    public void ResetNetworkLedger() { pendingNetwork=network=null; nextPart=0; networkTime=0; }
    private bool ReadNetwork(Dictionary<string,string> f)
    {
        if(f.Count!=6 || Unsigned(f,"v")!=1) throw new FormatException("Network schema");
        uint generation=checked((uint)Unsigned(f,"g")),round=checked((uint)Unsigned(f,"r"));
        int part=checked((int)Unsigned(f,"i")),status=checked((int)Unsigned(f,"s"));
        if(part>=24 || status>4) throw new FormatException("Network range");
        string[] cells=f["d"].Split('|');
        if(cells.Length!=(part<8?5:9)) throw new FormatException("Network row size");
        ulong[] data=Array.ConvertAll(cells,x=>ulong.Parse(x,NumberStyles.None,CultureInfo.InvariantCulture));
        if(part==0) {
            pendingNetwork=new Station[8]; nextPart=0;
            networkGeneration=generation; networkRound=round;
        }
        // Discard partial batches; the master repeats absolute snapshots, not deltas.
        if(pendingNetwork==null || generation!=networkGeneration || round!=networkRound || part!=nextPart) return true;
        int index=part%8;
        if(part<8) pendingNetwork[index]=new Station { Status=status,Bet=data[0],Award=data[1],Bonus=data[2],Combos=data[3],Hits=data[4] };
        else {
            Station n=pendingNetwork[index];
            if(n.Status!=status) n.Status=1;
            for(int i=0;i<3;i++) {
                int a=part<16?i:i+3;
                n.Wins[a]=data[3*i]; n.Bets[a]=data[3*i+1]; n.Awards[a]=data[3*i+2];
            }
        }
        if(++nextPart==24) {
            network=pendingNetwork; pendingNetwork=null; networkTime=Now();
        }
        return true;
    }
    public bool Process(string line)
    {
        try {
            if (string.IsNullOrEmpty(line) || line.Length > 1024 || line.IndexOf(':')<=0) throw new FormatException("Invalid frame");
            int colon = line.IndexOf(':'); string command = line.Substring(0, colon);
            var fields = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (string pair in line.Substring(colon + 1).TrimEnd('\r', '\n').Split(',')) {
                int equals = pair.IndexOf('=');
                if (equals <= 0 || equals == pair.Length - 1) throw new FormatException("Invalid field");
                fields.Add(pair.Substring(0, equals), pair.Substring(equals + 1));
            }
            if(command=="Z") return ReadNetwork(fields);
            if(command=="UC") {
                string uid=fields["uid"]; uint release=checked((uint)Unsigned(fields,"e"));
                if(fields.Count!=3 || Unsigned(fields,"v")!=1 || uid.Length!=24 || release==0) throw new FormatException("Invalid upgrade reset token");
                foreach(char c in uid) if(!(c>='0' && c<='9' || c>='A' && c<='F')) throw new FormatException("Invalid upgrade device");
                UpgradeUid=uid; UpgradeRelease=release; return true;
            }
            if(command=="FW") {
                string release=fields["gd"];
                if(fields.Count!=2 || Unsigned(fields,"v")!=1 || release.Length!=8) throw new FormatException("Invalid firmware version");
                foreach(char digit in release) if(digit<'0' || digit>'9') throw new FormatException("Invalid firmware version");
                FirmwareVersion=release; return true;
            }
            if(command=="I" || command=="P") {
                ulong version=Unsigned(fields,"v");
                if(version!=1 && (command!="P" || version!=2)) throw new FormatException("Unsupported report schema");
                string number=fields["id"];
                if(number.Length<1 || number.Length>8) throw new FormatException("Invalid registered number");
                foreach(char digit in number) if(digit<'0' || digit>'9') throw new FormatException("Invalid registered number");
                if(command=="I") {
                    if(fields.Count!=2) throw new FormatException("Invalid identity frame");
                    RegisteredNumber=number; return true;
                }
                uint algorithm=version==2?checked((uint)Unsigned(fields,"alg")):0U;
                if(fields.Count!=(version==2?10:9) || (version==2 && algorithm!=2)) throw new FormatException("Invalid report frame");
                uint request=checked((uint)Unsigned(fields,"q"));
                if(request==0 || request!=reportSnapshotRequest) return true;
                int mode=checked((int)Unsigned(fields,"m"));
                uint check=checked((uint)Unsigned(fields,"k"));
                long total,current;
                if(mode>1 || check>=100000000U ||
                   !long.TryParse(fields["a"],NumberStyles.AllowLeadingSign,CultureInfo.InvariantCulture,out total) ||
                   !long.TryParse(fields["c"],NumberStyles.AllowLeadingSign,CultureInfo.InvariantCulture,out current))
                    throw new FormatException("Invalid report values");
                var report=new ReportInfo {Request=request,Mode=mode,Number=number,Check=check,Algorithm=algorithm,
                    Minutes=checked((uint)Unsigned(fields,"t")),Count=checked((uint)Unsigned(fields,"n")),
                    Total=total/100m,Current=current/100m};
                Report=report; RegisteredNumber=number;
                if(pending!=null && pendingId==request) { pending=null; Error=string.Empty; }
                return true;
            }
            if(command=="G") {
                int mode=fields.ContainsKey("m")?checked((int)Unsigned(fields,"m")):-1;
                if(mode>1) throw new FormatException("Invalid account mode");
                if(requestedAccountMode>=0 && mode!=requestedAccountMode) return true;
                ulong version=Unsigned(fields,"v");
                if(fields.Count<3 || fields.Count>8 || (version!=1 && version!=2)) throw new FormatException("Unsupported profit schema");
                decimal unit=version==1?100m:25200m;
                if(version==2 && Unsigned(fields,"u")!=25200) throw new FormatException("Invalid profit unit");
                foreach(string key in fields.Keys) if(Array.IndexOf(new[]{"v","m","r","u","d","k","c","p"},key)<0) throw new FormatException("Unknown profit field");
                uint report=checked((uint)Unsigned(fields,"r"));
                uint flags=fields.ContainsKey("k")?checked((uint)Unsigned(fields,"k")):0U;
                if(flags>7U) throw new FormatException("Invalid profit migration flags");
                string[] parts=fields["d"].Split('|');
                if(parts.Length!=5) throw new FormatException("Incomplete profit account");
                var values=new decimal[5];
                var rawAmounts=new decimal[5];
                for(int i=0;i<5;i++) {
                    long cents;
                    if(!long.TryParse(parts[i],NumberStyles.AllowLeadingSign,CultureInfo.InvariantCulture,out cents)) throw new FormatException("Invalid profit amount");
                    rawAmounts[i]=cents;values[i]=cents/unit;
                }
                if(rawAmounts[0]+rawAmounts[1]!=rawAmounts[2] || rawAmounts[3]<0 || rawAmounts[4]<0) throw new FormatException("Inconsistent profit account");
                decimal[] sensors=null;
                if(fields.ContainsKey("c")) {
                    string[] counts=fields["c"].Split('|');
                    if(counts.Length!=2) throw new FormatException("Incomplete sensor counts");
                    sensors=new decimal[2];
                    for(int i=0;i<2;i++) {
                        ulong count;
                        if(!ulong.TryParse(counts[i],NumberStyles.None,CultureInfo.InvariantCulture,out count)) throw new FormatException("Invalid sensor count");
                        sensors[i]=count;
                    }
                }
                decimal[] period=null;
                if(fields.ContainsKey("p")) {
                    string[] counts=fields["p"].Split('|');
                    if(counts.Length!=2) throw new FormatException("Incomplete period counts");
                    period=new decimal[2];
                    for(int i=0;i<2;i++) {
                        ulong count;
                        if(!ulong.TryParse(counts[i],NumberStyles.None,CultureInfo.InvariantCulture,out count)) throw new FormatException("Invalid period count");
                        period[i]=count;
                    }
                    if(rawAmounts[3]+period[0]*unit-period[1]*unit-rawAmounts[4]!=rawAmounts[1]) throw new FormatException("Period profit mismatch");
                }
                profitMode=mode; profitValues=values; profitReport=report; profitFlags=flags; sensorCoins=sensors; periodCoins=period; MergeProfit(); return true;
            }
            if(command=="V") {
                if(fields.Count!=7 || Unsigned(fields,"v")!=1 || Unsigned(fields,"rev")==0 ||
                   Unsigned(fields,"rev")>uint.MaxValue || Unsigned(fields,"storage")>1) throw new FormatException("Invalid audio settings");
                string[] keys={"m","b","n","e"}; var levels=new int[4];
                for(int i=0;i<4;i++) { ulong value=Unsigned(fields,keys[i]); if(value>100) throw new FormatException("Invalid volume"); levels[i]=(int)value; }
                Array.Copy(levels,AudioVolumes,4); AudioRevision=(uint)Unsigned(fields,"rev");
                AudioStorageReady=Unsigned(fields,"storage")==1; HasAudio=true;
                if(AudioChanged!=null) AudioChanged(); return true;
            }
            if (command == "L") {
                if (Unsigned(fields,"v")!=1) throw new FormatException("Unsupported lock schema");
                ulong storage=Unsigned(fields,"storage"), locked=Unsigned(fields,"locked");
                if (storage>1 || locked>1) throw new FormatException("Invalid lock state");
                string[] h=fields["h"].Split('|');
                if (h.Length!=6) throw new FormatException("Incomplete lock challenge");
                var info=new LockInfo();
                info.StorageReady=storage==1; info.Locked=locked==1;
                info.Interval=checked((uint)Unsigned(fields,"interval"));
                info.Cycle=checked((uint)Unsigned(fields,"cycle"));
                info.Total=checked((uint)Unsigned(fields,"total"));
                info.Mode=fields.ContainsKey("mode") ? checked((uint)Unsigned(fields,"mode")) : (info.Interval==0 ? 0U : 1U);
                info.ProfitCoins=fields.ContainsKey("coins") ? checked((uint)Unsigned(fields,"coins")) : 0U;
                info.GainCoins=fields.ContainsKey("gain") ? checked((uint)Unsigned(fields,"gain")) : 0U;
                info.Revision=fields.ContainsKey("rev") ? checked((uint)Unsigned(fields,"rev")) : 0U;
                if(info.Mode>2 || info.Interval>1000000 || info.ProfitCoins>1000000) throw new FormatException("Invalid lock configuration");
                if (!uint.TryParse(h[0],NumberStyles.None,CultureInfo.InvariantCulture,out info.H1) ||
                    !uint.TryParse(h[1],NumberStyles.None,CultureInfo.InvariantCulture,out info.H2) ||
                    !uint.TryParse(h[2],NumberStyles.None,CultureInfo.InvariantCulture,out info.H3) ||
                    !uint.TryParse(h[3],NumberStyles.None,CultureInfo.InvariantCulture,out info.H4) ||
                    !long.TryParse(h[4],NumberStyles.AllowLeadingSign,CultureInfo.InvariantCulture,out info.H5) ||
                    !uint.TryParse(h[5],NumberStyles.None,CultureInfo.InvariantCulture,out info.H6))
                    throw new FormatException("Invalid lock challenge");
                if (info.Locked && (info.H4<10000000U || info.H4>=40000000U || info.H6==0))
                    throw new FormatException("Invalid lock check");
                Lock=info; HasLockState=true;
                if (LockChanged!=null) LockChanged();
                return true;
            }
            if(command=="Q") {
                ulong schema=Unsigned(fields,"v");
                if(schema!=1 && schema!=2) throw new FormatException("Unsupported table schema");
                int id=checked((int)Unsigned(fields,"id")), version=checked((int)Unsigned(fields,"ver"));
                string[] items=fields["w"].Split('|');
                if(items.Length!=11) throw new FormatException("Expected eleven weights");
                var weights=new uint[11];
                for(int i=0;i<11;i++) weights[i]=uint.Parse(items[i],CultureInfo.InvariantCulture);
                int[] odds=null;
                if(schema==2) {
                    string[] cells=fields["o"].Split('|'); if(cells.Length!=6 || (version<4 || version>7)) throw new FormatException("Invalid odds table");
                    odds=new int[6]; for(int i=0;i<6;i++) odds[i]=int.Parse(cells[i],CultureInfo.InvariantCulture);
                }
                var table=new ElevenOutcomeTable(id,version,weights,checked((uint)Unsigned(fields,"crc")),odds);
                Tables[id]=table;
                if(SettingsChanged!=null) SettingsChanged();
                return true;
            }
            if(command=="E") {
                if(Unsigned(fields,"v")!=1) throw new FormatException("Unsupported outcome statistics");
                string[] items=fields["d"].Split('|');
                if(items.Length!=11) throw new FormatException("Expected eleven counters");
                var counts=new ulong[11];
                for(int i=0;i<11;i++) counts[i]=ulong.Parse(items[i],CultureInfo.InvariantCulture);
                ulong paid=Unsigned(fields,"paid");
                Array.Copy(counts,OutcomeCounts,11); DoublePaid=paid; HasOutcomeStatistics=true;
                return true;
            }
            if (command == "D") {
                if(Unsigned(fields,"v")!=1) throw new FormatException("Unsupported statistics schema");
                ulong page=Unsigned(fields,"p");
                string[] parts=fields["d"].Split('|');
                if(page<2 && parts.Length==9) {
                    for(int i=0;i<3;i++) {
                        int index=(int)page*3+i;
                        AnimalWins[index]=ulong.Parse(parts[i*3],CultureInfo.InvariantCulture);
                        AnimalBets[index]=ulong.Parse(parts[i*3+1],CultureInfo.InvariantCulture);
                        AnimalAwards[index]=ulong.Parse(parts[i*3+2],CultureInfo.InvariantCulture);
                    }
                } else if(page==2 && parts.Length==6) {
                    for(int i=0;i<6;i++) RewardStats[i]=ulong.Parse(parts[i],CultureInfo.InvariantCulture);
                } else throw new FormatException("Incomplete statistics");
                statisticsParts|=(byte)(1<<(int)page);
                HasStatistics=statisticsParts==7;
                return true;
            }
            if (command == "A") {
                int mode=fields.ContainsKey("m")?checked((int)Unsigned(fields,"m")):-1;
                if(mode>1) throw new FormatException("Invalid account mode");
                if(requestedAccountMode>=0 && mode!=requestedAccountMode) return true;
                if (Unsigned(fields,"v")!=1) throw new FormatException("Unsupported account schema");
                string[] values=fields["d"].Split('|');
                if (values.Length!=AccountKeys.Length) throw new FormatException("Incomplete account");
                string serviceIn=fields.ContainsKey("service_in")?fields["service_in"]:"0",serviceOut=fields.ContainsKey("service_out")?fields["service_out"]:"0";
                fields=new Dictionary<string,string>();
                fields.Add("_mode",mode.ToString(CultureInfo.InvariantCulture));
                fields.Add("service_in",serviceIn); fields.Add("service_out",serviceOut);
                for(int i=0;i<values.Length;i++) fields.Add(AccountKeys[i],values[i]);
                command="ACCOUNT_SNAPSHOT";
            }
            if (command == "SETTINGS_SNAPSHOT") {
                int schema=checked((int)Unsigned(fields,"schema"));
                if(schema!=6 && schema!=7 && schema!=8) throw new FormatException("Unsupported settings schema");
                uint rev = checked((uint)Unsigned(fields, "rev"));
                ulong storage = Unsigned(fields, "storage"); if (storage > 1) throw new FormatException("Invalid storage state");
                string[] parts = fields["values"].Split('|'); if (parts.Length != Count) throw new FormatException("Incomplete settings");
                var values = new int[Count];
                for (int i = 0; i < Count; i++) if (!int.TryParse(parts[i], NumberStyles.None, CultureInfo.InvariantCulture, out values[i])) throw new FormatException("Invalid setting");
                if (!Validate(values) || (schema==8 && values[33]>1000)) throw new FormatException("Settings outside schema limits");
                Array.Copy(values, Values, Count); Revision = rev; StorageReady = storage == 1; HasSettings = true;
                SettingsSchema=schema;
                Error = StorageReady ? string.Empty : "设备存储未就绪";
                if (SettingsChanged != null) SettingsChanged();
            } else if (command == "ACCOUNT_SNAPSHOT") {
                var account = new Dictionary<string, decimal>();
                foreach (string key in AccountKeys)
                    account.Add(key, Unsigned(fields, key));
                account["service_in"]=fields.ContainsKey("service_in")?Unsigned(fields,"service_in"):0UL;
                account["service_out"]=fields.ContainsKey("service_out")?Unsigned(fields,"service_out"):0UL;
                int mode=fields.ContainsKey("_mode")?int.Parse(fields["_mode"],CultureInfo.InvariantCulture):-1;
                if(requestedAccountMode>=0 && mode!=requestedAccountMode) return true;
                AccountMode=mode; Account = account; HasAccount = true; MergeProfit();
            } else if (command == "CONTROL_RESULT") {
                uint id = checked((uint)Unsigned(fields, "req")); string status = fields["status"];
                if(Unsigned(fields,"rev")>uint.MaxValue || Array.IndexOf(new[]{"OK","STORAGE_ERROR","INVALID_VALUE","BALANCE_NOT_EMPTY","BUSY","AUTH_REQUIRED","CONFLICT","INVALID_CODE","NOT_LOCKED","HOST_ONLY","ACCOUNT_OVERFLOW","RNG_ERROR","READ_ONLY","IDENTITY_ERROR","ACCOUNT_ERROR","REPORT_EXPIRED"},status)<0)
                    throw new FormatException("Invalid control result");
                if (pending == null || id != pendingId) return true;
                if(status=="STORAGE_ERROR" && pending.StartsWith("REPORT_CODE:",StringComparison.Ordinal)) {
                    Error="报账保存未完成，正在重试";return true;
                }
                pending = null; Error = status == "OK" ? string.Empty : Translate(status);
                if (Result != null) Result(id, status);
            } else if (command == "MENU_KEY") {
                string key = fields["key"];
                if (Array.IndexOf(new[] { "UP", "DOWN", "LEFT", "RIGHT", "CONFIRM", "BACK", "NONE", "REPORT" }, key) < 0) throw new FormatException("Invalid menu key");
                if (MenuKey != null) MenuKey(key);
            } else if (command == "SERVICE_STATE") {
                ulong open = Unsigned(fields, "open"); if (open > 1) throw new FormatException("Invalid service state");
                if (ServiceState != null) ServiceState(open == 1);
            } else return false;
            return true;
        } catch (Exception e) {
            if (!(e is FormatException) && !(e is OverflowException) && !(e is ArgumentException) && !(e is KeyNotFoundException)) throw;
            Error = "设备数据无效: " + e.Message; return false;
        }
    }
    public static bool Validate(int[] v)
    {
        if (v == null || v.Length != Count) return false;
        int[] low = {5000,1000,1,1,100,1,9000,24,24,8,6,3,3,0,1,0,1,0,4,1,1,1,0,1,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0};
        int[] high = {60000,10000,100,100,60000,1000,9800,24,24,8,6,3,3,16,99999999,1,5,100,4,10000,10000,99,1,8,16,1,1,1,1,99900,99999999,99999999,1000000,1000,19,255,255,0,0,0,0,0,0,0};
        low[2]=10; high[3]=50; high[21]=100;
        low[37]=5; high[37]=120;
        low[17]=1; high[17]=30;
        low[16]=1500; high[16]=10000; low[33]=0; high[33]=10000;
        low[18]=0; high[18]=6;
        for(int i=7;i<13;i++) { low[i]=1; high[i]=99; }
        for(int i=0;i<Count;i++) if(v[i]<low[i] || v[i]>high[i]) return false;
        return OddsProfiles.ConfigId(v)!=0 && v[16]%100==0 && v[33]%100==0 && v[2]>=10 && v[2]<=100 && v[2]%10==0 &&
            Array.IndexOf(new[]{1,10,50},v[3])>=0 && v[21]<=100 &&
            (v[35]<20 || v[35]==255) && (v[36]<16 || v[36]==255) &&
            ((v[35]==255)==(v[36]==255)) && v[34]!=v[35];
    }

    public static string Translate(string status)
    {
        switch (status) {
        case "STORAGE_ERROR": return "EEPROM保存失败";
        case "READ_ONLY": return "机台号由登记信息确定";
        case "IDENTITY_ERROR": return "机台号未登记或身份信息异常";
        case "ACCOUNT_ERROR": return "账目数据未就绪";
        case "ACCOUNT_OVERFLOW": return "账目数值超出范围，未执行报账";
        case "INVALID_VALUE": return "参数组合无效";
        case "BALANCE_NOT_EMPTY": return "余额清空后才能修改币值";
        case "BUSY": return "请等待本局结束";
        case "HOST_ONLY": return "此参数跟随主机，分机只能修改机号";
        case "AUTH_REQUIRED": return "请先验证系统密码";
        case "CONFLICT": return "参数已变化，请重新读取";
        case "INVALID_CODE": return "解码值错误";
        case "REPORT_EXPIRED": return "上报数据已变化，请重新上报新数据";
        case "NOT_LOCKED": return "设备当前未打码";
        default: return status;
        }
    }
}
