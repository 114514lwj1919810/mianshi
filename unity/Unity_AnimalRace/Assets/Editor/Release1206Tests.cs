using System;
using UnityEngine;

public static class Release1206Tests
{
    private static void Check(bool ok,string reason) { if(!ok) throw new Exception(reason); }
    public static void Run()
    {
        var client=new MachineSettingsClient();
        Check(client.FirmwareVersion==null,"Old firmware must not pretend to be upgraded");
        Check(MachineSettingsClient.IsFrame("FW:v=1,gd=12060001") && client.Process("FW:v=1,gd=12060001"),"Firmware frame accepted");
        Check(client.FirmwareVersion=="12060001","Actual MCU release");
        Check(!client.Process("FW:v=1,gd=1206000x"),"Reject malformed release");
        client.Reset(); Check(client.FirmwareVersion==null,"Clear stale version on disconnect");
        var icon=new Rect(10,20,48,48);
        Check(AnimalRaceUI.GetHistoryPortraitBounds(icon,5).width>48,"History giraffe enlarged");
        Check(AnimalRaceUI.GetHistoryPortraitBounds(icon,6).width<48,"History camel reduced");
        Check(AnimalRaceUI.GetHistoryPortraitBounds(icon,1).center.y==icon.center.y+2,"History lion lowered");
        Check(AnimalRaceUI.GetHistoryPortraitBounds(icon,2).center.y==icon.center.y+2,"History elephant lowered");
        Check(AnimalRaceUI.GetHistoryPortraitBounds(icon,3)==icon,"Other histories unchanged");
        Debug.Log("RELEASE_12060001_TESTS_PASSED actual GD version, disconnect reset and history geometry");
    }
}
