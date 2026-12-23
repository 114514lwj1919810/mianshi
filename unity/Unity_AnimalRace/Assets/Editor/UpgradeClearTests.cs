using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;

public static class UpgradeClearTests
{
    private static void Check(bool ok,string why){if(!ok)throw new Exception(why);}
    public static void Run()
    {
        const string uid="EFEFEFEFEFEFEFEFEFEFEFEF";
        string[] keys={"AnimalRace.WinnerHistory.v2","AnimalRace.WinnerHistory.v1","AnimalRace.UpgradeDevice","AnimalRace.UpgradeClear."+uid};
        var saved=new Dictionary<string,string>();foreach(string key in keys) {if(PlayerPrefs.HasKey(key))saved[key]=PlayerPrefs.GetString(key);PlayerPrefs.DeleteKey(key);}
        var go=new GameObject("UpgradeAccountClearTests");
        try {
            var display=go.AddComponent<DisplayStateController>();
            var record=typeof(DisplayStateController).GetMethod("RecordWinner",BindingFlags.Instance|BindingFlags.NonPublic);
            record.Invoke(display,new object[]{101U,1});Check(display.WinnerHistory[0]==1,"Initial history");
            Check(display.ProcessRawLine("UC:v=1,uid="+uid+",e=100"),"Upgrade clear token accepted");
            Check(Array.TrueForAll(display.WinnerHistory,x=>x==0),"Upgrade clears complete history");
            record.Invoke(display,new object[]{102U,2});
            Check(display.ProcessRawLine("UC:v=1,uid="+uid+",e=100") && display.WinnerHistory[0]==2,"Duplicate snapshot/reconnect does not re-clear");
            display.Machine.Reset();
            Check(display.ProcessRawLine("UC:v=1,uid="+uid+",e=100") && display.WinnerHistory[0]==2,"Client reset retains durable upgrade token");
            Check(display.ProcessRawLine("UC:v=1,uid="+uid+",e=99") && display.WinnerHistory[0]==2,"Old upgrade packet ignored");
            Check(!display.ProcessRawLine("UC:v=1,uid=BAD,e=200") && display.WinnerHistory[0]==2,"Malformed token has no clearing side effect");
            Check(display.ProcessRawLine("UC:v=1,uid="+uid+",e=101") && Array.TrueForAll(display.WinnerHistory,x=>x==0),"Next real upgrade clears again");
        } finally {
            UnityEngine.Object.DestroyImmediate(go);
            foreach(string key in keys){if(saved.ContainsKey(key))PlayerPrefs.SetString(key,saved[key]);else PlayerPrefs.DeleteKey(key);}PlayerPrefs.Save();
        }
        Debug.Log("UPGRADE_CLEAR_TESTS_PASSED durable per-device release, complete history clear, ordinary reconnect/client reset preserved, stale/malformed rejection");
    }
}
