package com.example.animalrace.updater;

import java.io.File;

public final class UpdateVersionsTest {
    public static void main(String[] args) throws Exception {
        String uid="312545413435371536594750";
        String device="<string name=\"AnimalRace.UpgradeDevice\">"+uid+"</string>";
        String prefix="<string name=\"AnimalRace.UpgradeClear."+uid+"\">";
        long card=new UartFirmware(new File(args[0])).release();
        String entry=prefix+card+"</string>";
        if(card==0 || UpdateVersions.confirmedRelease(device+"\n"+entry)!=card ||
           UpdateVersions.confirmedRelease(entry.replace(uid,"665A4541343537193659474E")+device)!=0 ||
           UpdateVersions.confirmedRelease(device+prefix+"4294967296</string>")!=0 ||
           UpdateVersions.confirmedRelease(device+entry+entry)!=0 ||
           UpdateVersions.confirmedRelease("")!=0 ||
           UpdateVersions.confirmedRelease(device+entry)==new UartFirmware(new File(args[1])).release())
            throw new AssertionError("Board release detection");
        if(UpdateVersions.needsApk(12140001,12140001) || UpdateVersions.needsApk(12090003,12140001)
           || !UpdateVersions.needsApk(12140001,12090003)) throw new AssertionError("APK versions");
        System.out.println("PASS same/changed firmware, missing/invalid/other UID, same/older/newer APK");
    }
}
