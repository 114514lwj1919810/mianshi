using System.IO;
using UnityEditor;
using UnityEngine;

public static class PromptArtworkBuild
{
    public static void Prepare()
    {
        Directory.CreateDirectory("Assets/Resources/IsolatedPrompts");
        Cut("Assets/Art/RecoveredOriginal/Source/ui_bet_prompt.png","button",6,32);
        Cut("Assets/Resources/PayoutFaultAtlas.png","fault",7,18);
        Verify("Assets/Art/RecoveredOriginal/Source/ui_bet_prompt.png","button",6,32);
        Verify("Assets/Resources/PayoutFaultAtlas.png","fault",7,18);
        bool report=false;
        var client=new MachineSettingsClient();client.MenuKey+=key=>report=key=="REPORT";
        if(!client.Process("MENU_KEY:key=REPORT") || !report) throw new System.Exception("Report hold key protocol");
        Debug.Log("PROMPT_ISOLATION_TESTS_PASSED six exact buttons, seven exact fault lines and report hold command");
    }
    private static void Verify(string path,string prefix,int rows,int height)
    {
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        source.LoadImage(File.ReadAllBytes(path));
        for(int row=0;row<rows;row++) {
            var result=new Texture2D(2,2,TextureFormat.RGBA32,false);
            result.LoadImage(File.ReadAllBytes("Assets/Resources/IsolatedPrompts/"+prefix+row+".png"));
            Color[] expected=source.GetPixels(0,source.height-(row+1)*height,source.width,height),actual=result.GetPixels();
            if(result.width!=source.width || result.height!=height) throw new System.Exception("Prompt dimensions");
            for(int i=0;i<expected.Length;i++) {
                if(expected[i].r==0 && expected[i].g==0 && expected[i].b==0) expected[i].a=0;
                if(expected[i]!=actual[i]) throw new System.Exception("Prompt crop changed source pixels");
            }
            Object.DestroyImmediate(result);
        }
        Object.DestroyImmediate(source);
    }
    private static void Cut(string path,string prefix,int rows,int height)
    {
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        source.LoadImage(File.ReadAllBytes(path));
        for(int row=0;row<rows;row++) {
            Color[] pixels=source.GetPixels(0,source.height-(row+1)*height,source.width,height);
            for(int i=0;i<pixels.Length;i++) if(pixels[i].r==0 && pixels[i].g==0 && pixels[i].b==0) pixels[i].a=0;
            var cut=new Texture2D(source.width,height,TextureFormat.RGBA32,false);
            cut.SetPixels(pixels);cut.Apply();
            string output="Assets/Resources/IsolatedPrompts/"+prefix+row+".png";
            File.WriteAllBytes(output,cut.EncodeToPNG());
            AssetDatabase.ImportAsset(output,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(output);
            importer.mipmapEnabled=false;importer.npotScale=TextureImporterNPOTScale.None;
            importer.wrapMode=TextureWrapMode.Clamp;importer.filterMode=FilterMode.Bilinear;
            importer.alphaIsTransparency=true;importer.textureCompression=TextureImporterCompression.Uncompressed;
            importer.SaveAndReimport();
            Object.DestroyImmediate(cut);
        }
        Object.DestroyImmediate(source);
    }
}
