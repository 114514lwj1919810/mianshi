using System;
using System.IO;
using UnityEngine;

public static class SerialAutoPortBuild
{
    public static void BuildAndroid()
    {
        var parser = new GameProtocolParser();
        ProtocolMessage message;
        string error;
        string fixture = Path.Combine(Application.dataPath, "AnimalRace/Tests/protocol-fixtures.txt");
        string snapshot = File.ReadAllLines(fixture)[2];
        if (!parser.TryParse(snapshot, out message, out error) || !(message is FullStateMessage))
            throw new Exception("Serial probe cannot read the GD32 snapshot: " + error);
        if (parser.TryParse("F:s=1,p=IDLE", out message, out error) && message is FullStateMessage)
            throw new Exception("Serial probe would accept a truncated snapshot");
        RK3128Build.BuildGd32SynchronizedApk(Path.GetFullPath("Builds/AnimalRace_GD32_V32_AutoSerial.apk"));
    }
}
