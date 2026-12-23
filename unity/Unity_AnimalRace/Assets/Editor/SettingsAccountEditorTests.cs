#if UNITY_EDITOR
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using UnityEditor;
using UnityEngine;

public static class SettingsAccountEditorTests
{
    private const BindingFlags StaticPrivate = BindingFlags.Static | BindingFlags.NonPublic;

    private static void Check(bool condition, string message)
    {
        if (!condition) throw new Exception("Settings account: " + message);
    }

    private static string[] Values<T>(IDictionary<string, T> account, bool settings = true,
        MachineSettingsClient.LockInfo state = null)
    {
        var method = typeof(SettingsDisplay).GetMethod("BuildAccountValues", StaticPrivate);
        Check(method != null, "Staged SettingsDisplay.Device.cs must be integrated first");
        return (string[])method.MakeGenericMethod(typeof(T)).Invoke(null,
            new object[] { account, settings, 7, 123, state });
    }

    [MenuItem("AnimalRace/Tests/Settings Account")]
    public static void Run()
    {
        string[] expectedLabels = {
            "全部总盈利", "上次总盈利", "本次实际利润", "上分", "投币", "总玩入", "剩余运行时间",
            "线号", "机台号码", "彩票", "下分", "退币", "总玩出", "报码次数"
        };
        var labels = (string[])typeof(SettingsDisplay).GetField("AccountLabels", StaticPrivate).GetValue(null);
        Check(string.Join("|", labels) == string.Join("|", expectedLabels), "Two columns, seven ordered rows");

        // These are parsed G-frame amounts in coins, not the transmitted integer cents.
        var account = new Dictionary<string, decimal> {
            { "profit_total", -123.45m }, { "profit_prior", -100m }, { "profit_current", -23.45m },
            { "service_in_coins", 10.25m }, { "service_out_coins", 3.75m },
            { "coin_in", 91m }, { "coin_out", 48m }, { "cycle_coin_in", 2m }, { "cycle_coin_out", 1m },
            { "bets", 123456m }, { "committed", 98765m }, { "tickets", 8m }, { "reports", 12m },
            { "service_in", 1025m }, { "service_out", 375m }, { "in_value", 9100m }, { "out_value", 4800m }
        };
        var timed = new MachineSettingsClient.LockInfo { Mode = 1, Interval = 120, Cycle = 35 };
        var values = Values(account, true, timed);
        string[] expected = {
            "-123.45币", "-100币", "-23.45币", "10.25币", "2枚", "123456分", "85分钟",
            "7", "123", "8张", "3.75币", "1枚", "98765分", "12次"
        };
        Check(string.Join("|", values) == string.Join("|", expected), "Exact MCU fields and units, never ratio or cycle substitutions");
        Check(account["service_in"] == 1025m && account["service_out"] == 375m, "Legacy point totals stay unchanged");

        CultureInfo oldCulture = CultureInfo.CurrentCulture;
        try
        {
            CultureInfo.CurrentCulture = new CultureInfo("fr-FR");
            Check(Values(account)[0] == "-123.45币", "Stable decimal formatting across locales");
            account["profit_current"] = 0.0000000000000000000000000001m;
            Check(Values(account)[2] == "0币", "Money display is limited to two decimal places; MCU retains exact units");
            account["profit_current"] = decimal.MinValue;
            Check(Values(account)[2] == "-79228162514264337593543950335币", "Full signed decimal range");
        }
        finally { CultureInfo.CurrentCulture = oldCulture; }

        foreach (string key in new[] { "profit_prior", "profit_current", "profit_total", "service_in_coins", "service_out_coins" })
            account.Remove(key);
        values = Values(account);
        foreach (int index in new[] { 0, 1, 2, 3, 10 })
            Check(values[index] == "--", "Old snapshot without G must not fabricate a value at " + index);
        account["profit_total"] = 0m;
        Check(Values(account)[0] == "0币", "Received zero differs from an absent key");
        account.Remove("tickets");
        account.Remove("reports");
        Check(Values(account)[9] == "--" && Values(account)[13] == "--", "Missing optional counters do not throw");

        values = Values<decimal>(null, false);
        foreach (string value in values) Check(value == "--", "No invented device defaults");
        Check(Values<decimal>(null, true)[7] == "7", "IDs can arrive before accounting");
        Check(Values(account, false)[7] == "--" && Values(account, false)[8] == "--", "Unsynced IDs are not drafts");
        Check(Values(account, true, new MachineSettingsClient.LockInfo { Mode = 0 })[6] == "未启用", "Disabled timer");
        Check(Values(account, true, new MachineSettingsClient.LockInfo { Mode = 2, Interval = 120, Cycle = 35 })[6] == "--", "Profit mode cannot predict runtime");
        timed.Cycle = 120;
        Check(Values(account, true, timed)[6] == "0分钟", "Exact timer boundary");
        timed.Cycle = uint.MaxValue;
        Check(Values(account, true, timed)[6] == "0分钟", "No unsigned underflow");
        Check(Values(new Dictionary<string, ulong> { { "cycle_coin_in", 91UL } })[4] == "91枚", "Legacy dictionary compatibility");

        CheckSource();
        Debug.Log("SETTINGS_ACCOUNT_TESTS_PASSED: order, MCU amounts, decimal, absent G, units, IDs, lock time, font paths");
    }

    private static void CheckSource()
    {
        string source = null;
        foreach (string guid in AssetDatabase.FindAssets("SettingsDisplay t:MonoScript"))
        {
            string path = AssetDatabase.GUIDToAssetPath(guid);
            if (Path.GetFileName(path) == "SettingsDisplay.cs") source = File.ReadAllText(path);
        }
        Check(source != null, "SettingsDisplay source available");
        Check(!source.Contains("DrawCrop("), "No bitmap text entry point remains");
        Check(source.Contains("style.font = uiFont") && source.Contains("private GUIStyle CreateStyle(int size)"), "One existing font factory");
        Check(!source.Contains("new Font(") && !source.Contains("CreateDynamicFontFromOSFont"), "No replacement font introduced");
        Check(source.Contains("SmoothArtwork.DrawTexture(pill,") && source.Contains("cursorArtwork);"), "Preserve strips and cursor artwork");
        Check(source.Contains("142 + row * 23") && source.Contains("new Rect(x + 112, y, 130, 21)"), "Stable account layout");
        Check(142 + 6 * 23 + 21 < 310 && 334 + 112 + 130 <= 582, "Rows stay above exit and within panel");
    }
}
#endif
