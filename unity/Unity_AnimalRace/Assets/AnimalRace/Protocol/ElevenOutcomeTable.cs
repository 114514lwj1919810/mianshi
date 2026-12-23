using System;

// Tables are received from GD32; the display never invents device parameters.
public sealed class ElevenOutcomeTable
{
    public readonly int Id, Version;
    public readonly uint[] Weights;
    public readonly uint Crc;
    public static readonly int[] Odds={24,24,8,6,3,3};
    public readonly int[] ProfileOdds;
    public static int Mask(int result) { return result<6?1<<result:1|(1<<(result-5)); }
    public ElevenOutcomeTable(int id,int version,uint[] weights,uint crc,int[] profileOdds=null)
    {
        if(!((version>=4 && version<=7)?id>=100 && id<130:id>=90 && id<=98 && version>=1 && version<=3) || weights==null || weights.Length!=11) throw new FormatException("Invalid table identity");
        ProfileOdds=(int[])(profileOdds??Odds).Clone();
        if(ProfileOdds.Length!=6) throw new FormatException("Invalid odds length");
        if(version>=4) for(int i=0;i<6;i++) if(ProfileOdds[i]!=OddsProfiles.Odds[(id-100)%6][i]) throw new FormatException("Profile odds mismatch");
        ulong total=0;
        for(int i=0;i<weights.Length;i++) { if(weights[i]==0 && !(version>=2 && i==0)) throw new FormatException("Zero candidate weight"); total+=weights[i]; }
        if(version>=2 && version<5 && weights[0]!=0) throw new FormatException("Lion single disabled");
        if(version>=5 && weights[0]!=2250) throw new FormatException("Lion single weight mismatch");
        if(version==3) {
            uint[] expected={0,30000,100000,150000,350000,360000,2000,2000,2000,2000,2000};
            for(int i=0;i<expected.Length;i++) if(weights[i]!=expected[i]) throw new FormatException("V3 two-stage weights mismatch");
        }
        if(total!=1000000) throw new FormatException("Invalid total weight");
        if(version>=4) {
            for(int i=6;i<11;i++) if(weights[i]!=(version==7?5481:version>=5?5262:2001)) throw new FormatException("Partner weights mismatch");
            decimal award=0;
            for(int i=0;i<11;i++) for(int a=0;a<6;a++) if((Mask(i)&(1<<a))!=0) award+=weights[i]*(ProfileOdds[a]+(a==0 && i>=6?8:0));
            if(award!=OddsProfiles.Rates[(id-100)/6]*600m) throw new FormatException("Equal stake RTP mismatch");
        }
        Id=id; Version=version; Weights=(uint[])weights.Clone(); Crc=crc;
        if(ComputeCrc(id,version,weights,ProfileOdds)!=crc) throw new FormatException("Table CRC mismatch");
    }
    public static uint ComputeCrc(int id,int version,uint[] weights,int[] profileOdds=null)
    {
        uint computed=0xffffffff;
        computed=Word(computed,(uint)id); computed=Word(computed,(uint)version);
        foreach(int odd in profileOdds??Odds) computed=Word(computed,(uint)odd);
        foreach(uint w in weights) computed=Word(computed,w);
        computed=Word(computed,1000000)^0xffffffff;
        return computed;
    }
    private static uint Word(uint crc,uint value)
    {
        for(int i=0;i<4;i++) { crc^=value&255; value>>=8;
            for(int b=0;b<8;b++) crc=(crc>>1)^((crc&1)!=0?0xedb88320U:0U); }
        return crc;
    }
    public const int InitialPpm=5000, StepPpm=4000, CapPpm=180000;
    public static int ComboPpm(int misses) { return Math.Min(CapPpm,InitialPpm+StepPpm*Math.Max(0,misses-20)); }
    // Nominal table entries are rounded. Report the renewal-process average.
    private static readonly decimal ComboRate=ComputeComboRate();
    private static decimal ComputeComboRate()
    {
        decimal mean=0m,survival=1m;
        for(int k=0;ComboPpm(k)<CapPpm;k++) {
            mean+=survival;
            survival*=1m-ComboPpm(k)/1000000m;
        }
        return 1m/(mean+survival*1000000m/CapPpm);
    }
    public decimal OutcomeProbability(int outcome)
    {
        if(Version<5) return Weights[outcome]/1000000m;
        decimal rate=Version==5?1m/38.000291m:Version==6?1m/38.000857302943174m:ComboRate;
        return outcome>=6?rate/5m:(1m-rate)*Weights[outcome]/(1000000m-5m*Weights[6]);
    }
    public decimal SingleReturn(int animal)
    {
        decimal p=Probability(animal);
        return p*ProfileOdds[animal]+(animal==0 && Version>=4?8m*(p-OutcomeProbability(0)):0m);
    }
    public decimal Probability(int animal)
    {
        decimal p=0m;
        for(int i=0;i<11;i++) if((Mask(i)&(1<<animal))!=0) p+=OutcomeProbability(i);
        return p;
    }
    public string ResultName(int outcome)
    { return outcome<6?AnimalCatalog.GetName(outcome+1)+"单胜":"狮子＋"+AnimalCatalog.GetName(outcome-4); }
}

