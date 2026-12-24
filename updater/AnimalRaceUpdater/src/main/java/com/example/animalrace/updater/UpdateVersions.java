package com.example.animalrace.updater;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class UpdateVersions {
    private UpdateVersions() {}
    static boolean needsApk(int card,int installed) { return card>installed; }

    // Unity stores confirmed boot releases by chip UID, not by APK version.
    static long confirmedRelease(String xml) {
        Matcher device=Pattern.compile("<string name=\"AnimalRace\\.UpgradeDevice\">([0-9a-fA-F]{24})</string>").matcher(xml);
        if(!device.find()) return 0;
        String uid=device.group(1);
        if(device.find()) return 0;
        Matcher value=Pattern.compile("<string name=\"AnimalRace\\.UpgradeClear\\."+uid+"\">([0-9]{1,10})</string>").matcher(xml);
        if(!value.find()) return 0;
        long release=Long.parseLong(value.group(1));
        return value.find() || release>0xffffffffL ? 0 : release;
    }
}
