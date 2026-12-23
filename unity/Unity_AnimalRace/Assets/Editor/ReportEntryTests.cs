using System;
using System.Globalization;
using System.Reflection;
using UnityEngine;

public static class ReportEntryTests
{
    private static void Check(bool ok,string why){if(!ok)throw new Exception(why);}
    public static void Run()
    {
        var go=new GameObject("ReportV2InputTests");
        try {
            var display=go.AddComponent<DisplayStateController>();
            var menu=go.AddComponent<SettingsDisplay>();menu.DisplayController=display;
            typeof(SettingsDisplay).GetMethod("BindDevice",BindingFlags.Instance|BindingFlags.NonPublic).Invoke(menu,null);
            var c=display.Machine;string sent=null;c.Send=line=>{sent=line;return true;};
            menu.OpenReportConfirmation();c.Tick();
            uint q=uint.Parse(sent.Substring("REPORT_GET:req=".Length),CultureInfo.InvariantCulture);
            Check(c.Process("P:v=2,alg=2,q="+q+",m=0,t=100000,id=143003,a=123456,c=-1050,n=7,k=00001234"),"Manual report V2");
            var submit=typeof(SettingsDisplay).GetMethod("SubmitLockCode",BindingFlags.Instance|BindingFlags.NonPublic);
            submit.Invoke(menu,null);
            Check(sent.StartsWith("REPORT_CODE:req=") && sent.Contains(",q="+q+",value=00000000"),"Unlocked manual page uses snapshot-bound verification");
            uint req=uint.Parse(sent.Substring(16).Split(',')[0],CultureInfo.InvariantCulture);
            c.NewReportSnapshot();Check(c.Busy,"Page refresh cannot cancel a financial submission");
            Check(c.Process("CONTROL_RESULT:req="+req+",status=REPORT_EXPIRED,rev=1"),"Expired challenge response");
            c.Tick();uint fresh=uint.Parse(sent.Substring("REPORT_GET:req=".Length),CultureInfo.InvariantCulture);
            Check(fresh!=q && c.Report==null,"Expired report obtains new complete snapshot");
            Check(c.Process("P:v=2,alg=2,q="+fresh+",m=0,t=100001,id=143003,a=123456,c=-1050,n=7,k=00001235"),"Fresh challenge");
            submit.Invoke(menu,null);req=uint.Parse(sent.Substring(16).Split(',')[0],CultureInfo.InvariantCulture);
            Check(c.Process("CONTROL_RESULT:req="+req+",status=STORAGE_ERROR,rev=1") && c.Busy,"Transient storage failure retains exact financial request for idempotent retry");
            Check(c.Process("CONTROL_RESULT:req="+req+",status=OK,rev=1") && menu.CurrentMenuName=="SingleMenu","Manual completion exits to menu after MCU ACK");
        } finally {UnityEngine.Object.DestroyImmediate(go);}
        Debug.Log("REPORT_ENTRY_V2_TESTS_PASSED unlocked code entry, snapshot binding, expired refresh, financial request retention and MCU confirmation");
    }
}
