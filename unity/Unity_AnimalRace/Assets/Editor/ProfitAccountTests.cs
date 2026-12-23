using System;
using UnityEngine;

public static class ProfitAccountTests
{
    static void Check(bool value,string why) { if(!value) throw new Exception(why); }
    public static void Run()
    {
        var client=new MachineSettingsClient();
        string[] fields=new string[20]; for(int i=0;i<20;i++) fields[i]="0";
        fields[0]="139"; fields[1]="112"; fields[4]="13680"; fields[5]="19260"; fields[10]="4";
        string account="A:v=1,d="+string.Join("|",fields)+",service_in=27700,service_out=800";
        Check(client.Process("G:v=1,r=4,d=-14100|271700|257600|277000|8000"),"Profit page before account");
        Check(client.Process(account),"Existing account wire remains compatible");
        Check(client.Account["profit_prior"]==-141m && client.Account["profit_current"]==2717m && client.Account["profit_total"]==2576m,"Signed money and exact cents");
        Check(client.Account["coin_in"]==139m && client.Account["service_in_coins"]==2770m && client.Account["service_in"]==27700m,"Physical coins and service credits stay separate");
        Check(client.Process(account) && client.Account["profit_total"]==2576m,"Repeated account does not discard profit page");
        Check(!client.Process("G:v=1,r=4,d=0|100|200|0|0") && client.Account["profit_total"]==2576m,"Reject inconsistent totals atomically");
        Check(!client.Process("G:v=2,r=4,d=0|0|0|0|0"),"Reject unknown schema");
        fields[10]="5";
        Check(client.Process("A:v=1,d="+string.Join("|",fields)) && !client.Account.ContainsKey("profit_total"),"New report waits for matching profit page");
        Check(client.Process("G:v=1,r=5,d=257600|0|257600|277000|8000") && client.Account["profit_current"]==0m,"Successful report rolls current into prior exactly once");
        Check(client.Process("G:v=1,r=5,k=1,d=0|100|100|0|0") && !client.Account.ContainsKey("profit_prior") && client.Account["profit_current"]==1m,"Unavailable pre-upgrade coin conversion must not be invented");
        Check(client.Process("G:v=1,r=5,k=0,c=200|123,d=0|7700|7700|0|0") && client.Account["coin_in"]==200m && client.Account["coin_out"]==123m,"Physical sensor totals include pulses outside successful gameplay transactions");
        Check(client.Process("G:v=1,r=5,k=0,c=200|123,p=139|112,d=-14100|271700|257600|277000|8000") && client.Account["cycle_coin_in"]==139m && client.Account["profit_current"]==2717m,"Photo equation uses this report period, not lifetime counters");
        Check(!client.Process("G:v=1,r=5,k=0,c=200|123,p=139|111,d=-14100|271700|257600|277000|8000"),"Reject mismatched period equation");
        client.Reset();
        Check(!client.HasAccount && client.Account.Count==0,"Disconnect clears prior device profit");
        Debug.Log("PROFIT_ACCOUNT_TESTS_PASSED signed cents, separate physical/service totals, report rollover, version mismatch");
    }
}
