using System;
using System.IO;
using UnityEditor;
using UnityEditor.Build.Reporting;
using UnityEngine;

public static class ElevenOutcomeBuild
{
    public static void Verify()
    {
        BetBoxArtworkTests.Run();
        GD32SyncTests.RunBatch();
        JackpotTests.Run();
        LinkedDetailTests.Run();
        AttractFlowTests.Run();
        Audio12KeyTests.Run();
        var client=new MachineSettingsClient();
        foreach(string frame in ElevenSimulatorTables.Frames)
            if(!client.Process(frame)) throw new Exception(client.Error);
        if(client.Tables.Count!=9) throw new Exception("Expected nine candidate tables");
        foreach(var item in client.Tables) {
            decimal equal=0;
            for(int i=0;i<6;i++) equal+=item.Value.Probability(i)*ElevenOutcomeTable.Odds[i];
            if(item.Value.Version!=3 || item.Value.Weights[0]!=0) throw new Exception("Expected fixed V3 two-stage table");
            decimal[] actual={.01m,.032m,.102m,.152m,.352m,.362m};
            for(int i=0;i<6;i++) if(item.Value.Probability(i)!=actual[i]) throw new Exception("Animal aggregate probability mismatch");
            if(equal/6m!=.813m) throw new Exception("Ordinary equal-stake theoretical return mismatch");
        }
        Debug.Log("ELEVEN_OUTCOME_TESTS_PASSED");
    }
    public static void BuildAndroid()
    {
        JackpotArtwork.Prepare();
        Verify();
        string path=Path.GetFullPath("Builds/AnimalRace_Audio12Key_20261126.apk");
        RK3128Build.BuildGd32SynchronizedApk(path);
        Debug.Log("ELEVEN_OUTCOME_APK="+path);
    }
    public static void BuildPc()
    {
        JackpotArtwork.Prepare();
        Verify();
        string path=Path.GetFullPath("Builds/ElevenOutcomePC/AnimalRace.exe");
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        PlayerSettings.defaultIsFullScreen=false;
        PlayerSettings.defaultScreenWidth=1280; PlayerSettings.defaultScreenHeight=720;
        PlayerSettings.displayResolutionDialog=ResolutionDialogSetting.Disabled;
        var report=BuildPipeline.BuildPlayer(new[]{"Assets/Scenes/SampleScene.unity"},path,BuildTarget.StandaloneWindows64,BuildOptions.None);
        if(report.summary.result!=BuildResult.Succeeded) throw new Exception("PC build failed");
    }
}

