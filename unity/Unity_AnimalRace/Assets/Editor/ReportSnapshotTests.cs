using System;
using System.Globalization;
using System.Reflection;
using UnityEngine;

public static class ReportSnapshotTests
{
    private static void Check(bool ok,string why) { if(!ok) throw new Exception(why); }
    private static string Frame(uint q,uint check)
    { return "P:v=2,alg=2,q="+q+",m=1,t=100000,id=143003,a=123456,c=-1050,n=7,k="+check.ToString("D8"); }
    public static void Run()
    {
        var c=new MachineSettingsClient(); string sent=null; c.Send=line=>{sent=line; return true;};
        c.NewReportSnapshot(); c.Tick();
        Check(sent!=null && sent.StartsWith("REPORT_GET:req=") && c.Busy,"Snapshot request queues normally");
        uint first=uint.Parse(sent.Substring("REPORT_GET:req=".Length),CultureInfo.InvariantCulture);
        Check(c.Process(Frame(first+1,1234)) && c.Report==null,"Stale snapshot ignored");
        Check(c.Process(Frame(first,1234)) && !c.Busy && c.Report.Number=="143003","Snapshot acknowledges its request");
        Check(c.Report.Total==1234.56m && c.Report.Current==-10.50m && c.Report.Count==7,"Signed total/current amounts");
        Check(c.Report.Algorithm==2U,"V2 reports explicitly select matching phone formula");
        var format=typeof(SettingsDisplay).GetMethod("BuildReportValues",BindingFlags.Static|BindingFlags.NonPublic);
        var text=(string[])format.Invoke(null,new object[]{c.Report});
        Check(string.Join("|",text)=="100000分钟|143003|1234.56币|-10.50币|7|00001234","Six reported values, no duplicate profit");
        c.Tick(); Check(c.Report.Check==1234,"No periodic nonce rotation while reporting");
        c.NewReportSnapshot(); c.Tick();
        uint second=uint.Parse(sent.Substring("REPORT_GET:req=".Length),CultureInfo.InvariantCulture);
        Check(second!=first && c.Report==null,"New entry gets a fresh request");
        Check(c.Process(Frame(first,1234)) && c.Report==null,"Old entry cannot replace new page");
        Check(c.Process(Frame(second,5678)) && c.Report.Check==5678,"Fresh nonce accepted");
        c.NewReportSnapshot(); c.Tick();
        uint abandoned=uint.Parse(sent.Substring("REPORT_GET:req=".Length),CultureInfo.InvariantCulture);
        c.NewReportSnapshot(); c.Tick();
        uint replacement=uint.Parse(sent.Substring("REPORT_GET:req=".Length),CultureInfo.InvariantCulture);
        Check(replacement!=abandoned && c.Process(Frame(abandoned,1111)) && c.Report==null,"Reentry cancels only stale read request");
        Check(c.Process(Frame(replacement,2222)) && c.Report.Check==2222,"Reentry does not wait for old read timeout");
        Check(c.Process("I:v=1,id=000021") && c.RegisteredNumber=="000021","Registered leading zeros retained");
        Check(!c.Process("I:v=1,id=143-003"),"Hyphens must be removed by MCU identity parser");
        c.Reset(); Check(c.Report==null && c.RegisteredNumber==null,"No stale data after reconnect");
        Debug.Log("REPORT_SNAPSHOT_TESTS_PASSED six fields, signed cents, request matching, frozen nonce and new-entry refresh");
    }
}
