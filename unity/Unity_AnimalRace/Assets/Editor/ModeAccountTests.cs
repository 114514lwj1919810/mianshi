using System;
using UnityEngine;

public static class ModeAccountTests
{
    private static void Check(bool ok,string why) { if(!ok) throw new Exception(why); }
    private static string A(int mode,int count)
    {
        string[] values=new string[20]; for(int i=0;i<20;i++) values[i]="0";
        values[0]=count.ToString();
        return "A:v=1,m="+mode+",d="+string.Join("|",values)+",service_in=0,service_out=0";
    }
    private static string G(int mode,int count)
    {
        return "G:v=2,m="+mode+",r=0,u=25200,d=0|"+(count*25200)+"|"+(count*25200)+"|0|0,k=0,c="+count+"|0,p="+count+"|0";
    }
    public static void Run()
    {
        var c=new MachineSettingsClient(); string sent=null; c.Send=line=>{sent=line;return true;};
        c.SelectAccount(0); Check(sent=="ACCOUNT_GET:mode=0" && !c.HasAccount,"Single account request");
        Check(c.Process(G(1,9)) && c.Process(A(1,9)) && !c.HasAccount,"Ignore stale linked frames");
        Check(c.Process(A(0,3)) && c.Process(G(0,3)),"Single frames");
        Check(c.AccountMode==0 && c.Account["coin_in"]==3 && c.Account["profit_total"]==3,"Single amount");
        c.SelectAccount(1); Check(!c.HasAccount && c.Account.Count==0,"No stale totals on page switch");
        Check(c.Process(G(1,7)) && c.Process(A(0,3)) && !c.HasAccount,"Old A cannot merge new G");
        Check(c.Process(A(1,7)) && c.Account["profit_total"]==7,"Matching mode only");
        c.Reset(); Check(!c.HasAccount && c.AccountMode==-1,"Reconnect resets account scope");
        Debug.Log("MODE_ACCOUNT_UI_TESTS_PASSED scoped requests, stale-mode rejection, independent A/G merge and reconnect");
    }
}
