using System;
using UnityEngine;
public static class CabinetDetailTests
{
    static void Check(bool value,string why){if(!value)throw new Exception(why);}
    public static void Run()
    {
        Check(AnimalRaceUI.ConnectionBarBounds.center.x==640f,"Connection bar horizontally centered");
        for(int i=0;i<10;i++) {
            Rect a=AnimalRaceUI.GetHistoryIconBounds(i);
            if(i%2==0){Rect b=AnimalRaceUI.GetHistoryIconBounds(i+1);Check(a.y==b.y && a.x<b.x,"History row-major pairs");}
            if(i>1)Check(a.y>AnimalRaceUI.GetHistoryIconBounds(i-2).y,"History advances down each row");
        }
        Check(AnimalRaceUI.JackpotBetBoxPalette(.99f)==0 && AnimalRaceUI.JackpotBetBoxPalette(1f)==1 && AnimalRaceUI.JackpotBetBoxPalette(2f)==0,"All opening plates blue/green once each second");
        bool right;
        for(int id=1;id<=6;id++) {
            float x=JackpotPresentation.ChaseX(id,JackpotPresentation.IntroSeconds,out right);
            Check(right && x-AnimalRaceUI.GetRacerBoundsSize(id).x*.5f>640f,"Every returning animal is fully offscreen before intro completes");
        }
        var client=new MachineSettingsClient();
        string[] values=new string[20];for(int i=0;i<20;i++)values[i]="0";
        Check(client.Process("A:v=1,d="+string.Join("|",values)),"Legacy account remains supported");
        Check(client.Process("G:v=2,r=0,u=25200,d=0|84000|84000|84000|0,k=0,c=0|0,p=0|0"),"Exact one-third coin schema accepted");
        Check(client.Account["profit_current"]==84000m/25200m,"Do not round service coin fractions in accounting");
        Check(!client.Process("G:v=2,r=0,u=100,d=0|0|0|0|0,k=0,c=0|0,p=0|0"),"Reject wrong ledger unit");
        Debug.Log("CABINET_DETAIL_TESTS_PASSED loading, row-major history, opening flash, fully offscreen, exact fractional coin schema");
    }
}
