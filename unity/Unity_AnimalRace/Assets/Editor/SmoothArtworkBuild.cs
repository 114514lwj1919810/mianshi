using System;
using System.Collections.Generic;
using System.IO;
using UnityEditor;
using UnityEditor.Build.Reporting;
using UnityEngine;

public static class SmoothArtworkBuild
{
    private const string Output = "Assets/Resources/SmoothedArtwork";

    public static void Prepare()
    {
        VerifyFilter();
        AvatarFrameBuild.PrepareAndVerify();
        Directory.CreateDirectory(Output);
        var sources = new List<string>(Directory.GetFiles("Assets/Art/RecoveredOriginal/Processed", "*.png", SearchOption.AllDirectories));
        sources.AddRange(Directory.GetFiles("Assets/Resources/JackpotOriginal", "*.png"));
        var names = new HashSet<string>();
        foreach (string path in sources)
        {
            string name = Path.GetFileNameWithoutExtension(path);
            if (name == "ui_avatar_frames") continue;
            if (!names.Add(name)) throw new Exception("Duplicate smooth asset: " + name);
            Texture2D source = new Texture2D(2, 2, TextureFormat.RGBA32, false);
            if (!source.LoadImage(File.ReadAllBytes(path))) throw new Exception("Invalid artwork " + path);
            int width = source.width, height = source.height;
            Color32[] original = source.GetPixels32();
            Color32[] pixels = original;
            int scale = 1;
            while (Math.Max(width, height) * 2 <= 2048 && scale < 4)
            {
                pixels = Scale2x(pixels, width, height);
                width *= 2; height *= 2; scale *= 2;
            }
            pixels = Antialias(pixels, width, height);
            if (width != source.width * scale || height != source.height * scale)
                throw new Exception("Artwork aspect ratio changed");
            Texture2D texture = new Texture2D(width, height, TextureFormat.RGBA32, false);
            texture.SetPixels32(pixels); texture.Apply();
            string dest = Output + "/" + name + ".png";
            File.WriteAllBytes(dest, texture.EncodeToPNG());
            AssetDatabase.ImportAsset(dest, ImportAssetOptions.ForceSynchronousImport);
            TextureImporter importer = (TextureImporter)AssetImporter.GetAtPath(dest);
            importer.textureType = TextureImporterType.Default;
            importer.alphaIsTransparency = true;
            importer.filterMode = FilterMode.Bilinear;
            importer.wrapMode = TextureWrapMode.Clamp;
            importer.mipmapEnabled = false;
            importer.npotScale = TextureImporterNPOTScale.None;
            importer.textureCompression = TextureImporterCompression.Uncompressed;
            importer.maxTextureSize = Math.Max(width, height) > 2048 ? 4096 : 2048;
            importer.isReadable = name.StartsWith("ui_portraits") || name == "ui_history_panel";
            importer.SaveAndReimport();
            UnityEngine.Object.DestroyImmediate(texture);
            UnityEngine.Object.DestroyImmediate(source);
            Debug.Log("SMOOTH_ART " + name + " scale=" + scale + " size=" + width + "x" + height);
        }
        if (!names.Contains("ui_finish_ranks") || !names.Contains("ui_top_digits") || !names.Contains("ui_bet_digits"))
            throw new Exception("Required number atlases missing");
        Debug.Log("SMOOTH_ART_READY count=" + names.Count);
    }

    // Standard Scale2x corner rules preserve flat colours and thin strokes.
    public static Color32[] Scale2x(Color32[] input, int width, int height)
    {
        Color32[] output = new Color32[width * height * 4];
        for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            Color32 e = input[y * width + x];
            Color32 b = input[Math.Max(0, y - 1) * width + x];
            Color32 h = input[Math.Min(height - 1, y + 1) * width + x];
            Color32 d = input[y * width + Math.Max(0, x - 1)];
            Color32 f = input[y * width + Math.Min(width - 1, x + 1)];
            int p = y * 2 * width * 2 + x * 2;
            bool corner = !Same(b, h) && !Same(d, f);
            output[p] = corner && Same(d, b) ? d : e;
            output[p + 1] = corner && Same(b, f) ? f : e;
            output[p + width * 2] = corner && Same(d, h) ? d : e;
            output[p + width * 2 + 1] = corner && Same(h, f) ? f : e;
        }
        return output;
    }

    private static bool Same(Color32 a, Color32 b)
    {
        return a.a == 0 && b.a == 0 || a.Equals(b);
    }

    public static Color32[] Antialias(Color32[] input, int width, int height)
    {
        Color32[] output = new Color32[input.Length];
        for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            // Premultiplied-alpha coverage avoids dark halos around cutouts.
            int a = 0, r = 0, g = 0, b = 0;
            for (int n = 0; n < 5; n++)
            {
                int nx = n == 3 ? Math.Max(0, x - 1) : n == 4 ? Math.Min(width - 1, x + 1) : x;
                int ny = n == 1 ? Math.Max(0, y - 1) : n == 2 ? Math.Min(height - 1, y + 1) : y;
                Color32 c = input[ny * width + nx];
                int weight = n == 0 ? 12 : 1;
                int coverage = c.a * weight;
                a += coverage; r += c.r * coverage; g += c.g * coverage; b += c.b * coverage;
            }
            output[y * width + x] = a == 0 ? new Color32() :
                new Color32((byte)(r / a), (byte)(g / a), (byte)(b / a), (byte)((a + 8) / 16));
        }
        return output;
    }

    private static void VerifyFilter()
    {
        Color32 red = new Color32(220, 30, 50, 255);
        Color32[] flat = new Color32[9];
        for (int i = 0; i < flat.Length; i++) flat[i] = red;
        foreach (Color32 c in Antialias(Scale2x(flat, 3, 3), 6, 6))
            if (!c.Equals(red)) throw new Exception("Smoothing changed a flat palette");
        Color32[] edge = { red, new Color32(0, 0, 0, 0), red, new Color32(0, 0, 0, 0) };
        bool partial = false;
        foreach (Color32 c in Antialias(Scale2x(edge, 2, 2), 4, 4))
        {
            if (c.a == 0) continue;
            if (c.r != red.r || c.g != red.g || c.b != red.b) throw new Exception("Dark alpha fringe");
            if (c.a < 255) partial = true;
        }
        if (!partial) throw new Exception("No antialiased coverage generated");
        Debug.Log("SMOOTH_FILTER_TESTS_PASSED");
    }

    public static void BuildPc()
    {
        Prepare();
        ElevenOutcomeBuild.Verify();
        string path = Path.GetFullPath("Builds/SmoothedPC/AnimalRace.exe");
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        PlayerSettings.defaultScreenWidth = 1280; PlayerSettings.defaultScreenHeight = 720;
        PlayerSettings.fullScreenMode = FullScreenMode.Windowed;
        PlayerSettings.displayResolutionDialog = ResolutionDialogSetting.Disabled;
        BuildReport report = BuildPipeline.BuildPlayer(new[] { "Assets/Scenes/SampleScene.unity" }, path,
            BuildTarget.StandaloneWindows64, BuildOptions.None);
        if (report.summary.result != BuildResult.Succeeded) throw new Exception("Smooth PC build failed");
    }

    public static void BuildAndroid()
    {
        Prepare();
        ElevenOutcomeBuild.Verify();
        RK3128Build.BuildGd32SynchronizedApk(Path.GetFullPath("Builds/AnimalRace_Smoothed_20261203.apk"));
    }
}
