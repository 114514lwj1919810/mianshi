using System;

public static class OddsProfiles
{
    public static readonly int[] Rates={9800,9600,9500,9200,9000};
    public static readonly int[][] Odds={
        new[]{24,15,10,6,3,3},new[]{24,15,12,10,4,2},new[]{24,24,12,8,4,2},
        new[]{24,24,8,6,3,3},new[]{24,12,12,6,3,3},new[]{24,20,12,6,5,2}};
    public static readonly string[] Labels={"全部倍数随机","24 / 15 / 10 / 6 / 3 / 3",
        "24 / 15 / 12 / 10 / 4 / 2","24 / 24 / 12 / 8 / 4 / 2",
        "24 / 24 / 8 / 6 / 3 / 3","24 / 12 / 12 / 6 / 3 / 3","24 / 20 / 12 / 6 / 5 / 2"};
    public static int ConfigId(int[] values)
    {
        int d=Array.IndexOf(Rates,values[6]); if(d<0) return 0;
        for(int p=0;p<6;p++) {
            bool same=true;
            for(int i=0;i<6;i++) if(values[7+i]!=Odds[p][i]) same=false;
            if(same && (values[18]==0 || values[18]==p+1)) return 100+d*6+p;
        }
        return 0;
    }
    public static void Apply(int[] values,int mode)
    {
        if(mode<0 || mode>6) throw new ArgumentOutOfRangeException("mode");
        if(mode>0) Array.Copy(Odds[mode-1],0,values,7,6);
        values[18]=mode;
    }
}
