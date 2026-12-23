using System;
using System.IO;
using UnityEngine;
using UnityEditor;
using UnityEditor.Build.Reporting;

public static class BetBoxArtworkTests
{
    public static void Run()
    {
        VerifyAtlas("Assets/Art/RecoveredOriginal/Processed/ui_bet_boxes.png", 1);
        VerifyAtlas("Assets/Resources/SmoothedArtwork/ui_bet_boxes.png", 4);
        Debug.Log("BET_BOX_OUTLINE_TESTS_PASSED normal/selected 94px cells, four intact edges");
    }

    private static void VerifyAtlas(string path, int scale)
    {
        Texture2D source = new Texture2D(2, 2, TextureFormat.RGBA32, false);
        try
        {
            if (!source.LoadImage(File.ReadAllBytes(path))) throw new Exception("Missing bet box atlas");
            if (source.width != 384 * scale || source.height != 32 * scale)
                throw new Exception("Unexpected bet box atlas dimensions");
            for (int state = 0; state < 2; state++)
            {
                Rect uv = AnimalRaceUI.GetRecoveredBetBoxUv(state != 0);
                int x0 = Mathf.RoundToInt(uv.xMin * source.width);
                int x1 = Mathf.RoundToInt(uv.xMax * source.width) - 1;
                if (x0 != state * 94 * scale || x1 != (state + 1) * 94 * scale - 1 || uv.yMin != 0f || uv.yMax != 1f)
                    throw new Exception("Bet box crop removes outline or samples adjacent state");
                int midX = (x0 + x1) / 2, midY = source.height / 2;
                RequireOutline(source.GetPixel(x0, midY));
                RequireOutline(source.GetPixel(x1, midY));
                RequireOutline(source.GetPixel(midX, 0));
                RequireOutline(source.GetPixel(midX, source.height - 1));
                Color centre = source.GetPixel(midX, midY);
                if (state == 0 && !(centre.b > centre.r && centre.g > centre.r)) throw new Exception("Normal box not blue");
                if (state == 1 && !(centre.g > centre.r && centre.g > centre.b)) throw new Exception("Selected box not green");
            }
        }
        finally { UnityEngine.Object.DestroyImmediate(source); }
    }

    private static void RequireOutline(Color c)
    {
        if (c.a < .9f || c.r > .25f || c.g > .2f || c.b > .15f)
            throw new Exception("Bet box outline missing or contaminated by fill");
    }

    public static void BuildPreview()
    {
        ElevenOutcomeBuild.Verify();
        string path = Path.GetFullPath("Builds/BetBoxPreview/AnimalRace.exe");
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        PlayerSettings.defaultScreenWidth = 1280; PlayerSettings.defaultScreenHeight = 720;
        PlayerSettings.fullScreenMode = FullScreenMode.Windowed;
        BuildReport report = BuildPipeline.BuildPlayer(new[] { "Assets/Scenes/SampleScene.unity" }, path,
            BuildTarget.StandaloneWindows64, BuildOptions.None);
        if (report.summary.result != BuildResult.Succeeded) throw new Exception("Bet box preview build failed");
    }
}
