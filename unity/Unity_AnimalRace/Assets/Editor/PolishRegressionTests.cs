using System;
using System.IO;
using System.Reflection;
using UnityEditor.SceneManagement;
using UnityEngine;

public static class PolishRegressionTests
{
    static void Check(bool ok,string reason) { if(!ok) throw new Exception(reason); }
    public static void Verify()
    {
        EditorSceneManager.OpenScene("Assets/Scenes/SampleScene.unity");
        var ui=UnityEngine.Object.FindObjectOfType<AnimalRaceUI>();
        var state=ui.DisplayController;
        var animation=ui.AnimationController;
        for(uint round=1;round<=3;round++) {
            for(int phase=1;phase<=4;phase++) {
                Check(state.ProcessRawLine("N:v=1,mode=1,id=1,connected=1,conflict=0,phase="+phase+
                    ",round="+round+",left=1500,seed="+(phase*12345)+",members=3,duration=15000"),"Network cue state");
                Check(ui.GetActiveSceneIndex()==(int)((round-1)%3),"No scene switch after READY");
            }
            animation.BeginRace(round,round,1,15000,2);
            Check(animation.ActiveCourseScene==ui.GetActiveSceneIndex(),"Race uses the already visible scene");
        }
        for(int i=0;i<24;i++) Check(ui.finishSheetLeadingUv[i]>=0f && ui.finishSheetLeadingUv[i]<1f,"Measured runner nose");
        var settings=UnityEngine.Object.FindObjectOfType<SettingsDisplay>();
        settings.DisplayController=state;
        string snapshot=File.ReadAllLines("Assets/AnimalRace/Tests/protocol-fixtures.txt")[0];
        Check(state.Machine.Process(snapshot),"Schema6 actual MCU defaults");
        var type=typeof(SettingsDisplay);
        type.GetMethod("LoadValues",BindingFlags.Instance|BindingFlags.NonPublic).Invoke(settings,null);
        type.GetField("selectedRow",BindingFlags.Instance|BindingFlags.NonPublic).SetValue(settings,1);
        type.GetMethod("AdjustLinkTimes",BindingFlags.Instance|BindingFlags.NonPublic).Invoke(settings,new object[]{1});
        int[] draft=(int[])type.GetField("draft",BindingFlags.Instance|BindingFlags.NonPublic).GetValue(settings);
        Check(draft[16]==1500 && draft[0]==15500,"Race time editable; retired READY is not editable");
        Debug.Log("POLISH_REGRESSION_TESTS_PASSED scene lock, nose measurements, linked time settings");
    }
}
