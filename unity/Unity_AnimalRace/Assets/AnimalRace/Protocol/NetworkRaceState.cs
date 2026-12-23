using System;
using System.Collections.Generic;
using System.Globalization;
using UnityEngine;

public sealed class NetworkRaceState
{
    public bool WarmingUp { get { return Mode && Participating && (Phase==2 || Phase==3); } }
    public float WarmupSince { get; private set; }
    public bool Mode { get; private set; }
    public int Id { get; private set; }
    public int Phase { get; private set; }
    public uint Round { get; private set; }
    public uint Seed { get; private set; }
    public int Duration { get; private set; }
    public int Members { get; private set; }
    public int BonusDisplay { get; private set; }
    public bool Conflict { get; private set; }
    public bool Mismatch { get; private set; }
    public bool Paused { get; private set; }
    private bool connected;
    private float updated=-100f;
    private int reportedLeft;
    public int BonusPreviewMilliseconds(float now)
    {
        float elapsed=Paused?0f:Mathf.Max(0f,now-updated);
        return Mathf.Max(0,reportedLeft-Mathf.FloorToInt(elapsed*1000f));
    }
    public float ScheduledAt { get; private set; }
    public bool Connected { get { return connected && Time.unscaledTime-updated<4f && !Conflict; } }
    public bool Participating { get { return Id>=1 && Id<=8 && (Members&(1<<(Id-1)))!=0; } }
    public string Status {
        get {
            if(Conflict) return "机号或主控冲突";
            if(Mismatch) return "联机参数不一致";
            if(!Connected) return "联机未就绪";
            if(Phase==1) return "下注倒计时 "+Mathf.Max(0,Mathf.CeilToInt(ScheduledAt-Time.unscaledTime))+"秒";
            if(Phase==2 || Phase==3) return "同步本局数据";
            if(Phase==5) return "结算等待";
            return Participating?"联机比赛":"本机未参与本局";
        }
    }
    public bool Process(string raw)
    {
        try {
            if(!raw.StartsWith("N:",StringComparison.Ordinal)) return false;
            var d=new Dictionary<string,string>();
            foreach(string part in raw.Substring(2).Split(',')) { string[] pair=part.Split('='); if(pair.Length!=2 || d.ContainsKey(pair[0])) return false; d.Add(pair[0],pair[1]); }
            Func<string,int> n=k=>int.Parse(d[k],CultureInfo.InvariantCulture);
            int id=n("id"),phase=n("phase"),mode=n("mode"),left=n("left"),duration=n("duration"),members=n("members"),conflict=n("conflict"),conn=n("connected");
            uint round=uint.Parse(d["round"],CultureInfo.InvariantCulture),seed=uint.Parse(d["seed"],CultureInfo.InvariantCulture);
            int mismatch=d.ContainsKey("mismatch")?n("mismatch"):0;
            int paused=d.ContainsKey("paused")?n("paused"):0;
            int bonus=d.ContainsKey("bd")?n("bd"):0;
            if(bonus<0 || bonus>1280500 || bonus%100!=0) return false;
            if(paused<0 || paused>1) return false;
            if(mismatch<0 || mismatch>1) return false;
            if(n("v")!=1 || id<1 || id>8 || phase<0 || phase>6 || mode<0 || mode>1 || duration<5000 || duration>60000 || members<0 || members>255 || conflict<0 || conflict>1 || conn<0 || conn>1) return false;
            if(mode==1 && (phase==2 || phase==3) && (round!=Round || !WarmingUp))
                WarmupSince=Time.unscaledTime;
            Mode=mode==1; Id=id; Phase=phase; Round=round; Seed=seed; Duration=duration;
            Members=members; Conflict=conflict==1; connected=conn==1; updated=Time.unscaledTime;
            Mismatch=mismatch==1;
            Paused=paused==1;
            BonusDisplay=bonus;
            reportedLeft=Mathf.Clamp(left,-120000,120000);
            ScheduledAt=updated+Mathf.Clamp(left,-120000,120000)/1000f;
            return true;
        } catch(Exception) { return false; }
    }
}
