using System;
using System.IO;
using UnityEditor;
using UnityEngine;
public static class JackpotArtwork
{
    public static void Prepare() {
        string source=@"E:\game-pro\GD32\run-horse\恢复图片",output="Assets/Resources/JackpotOriginal";
        Directory.CreateDirectory(output);
        string[] indices={"000","013","010","024","037"},names={"fireworks","coins","balls","lion","countdown"};
        for(int i=0;i<indices.Length;i++) {
            string[] files=Directory.GetFiles(source,"图片_"+indices[i]+"_*.png");
            if(files.Length!=1) throw new Exception("Missing original atlas "+indices[i]);
            Texture2D texture=new Texture2D(2,2,TextureFormat.RGBA32,false);
            if(!texture.LoadImage(File.ReadAllBytes(files[0]))) throw new Exception("Invalid PNG");
            Color32[] pixels=texture.GetPixels32();
            for(int p=0;p<pixels.Length;p++) if(pixels[p].r<8 && pixels[p].g<8 && pixels[p].b<8) pixels[p].a=0;
            texture.SetPixels32(pixels);texture.Apply();string asset=output+"/"+names[i]+".png";
            File.WriteAllBytes(asset,texture.EncodeToPNG());UnityEngine.Object.DestroyImmediate(texture);
            AssetDatabase.ImportAsset(asset,ImportAssetOptions.ForceSynchronousImport);
            TextureImporter importer=(TextureImporter)AssetImporter.GetAtPath(asset);
            importer.textureType=TextureImporterType.Default;importer.alphaIsTransparency=true;importer.mipmapEnabled=false;
            importer.filterMode=FilterMode.Point;importer.wrapMode=TextureWrapMode.Clamp;
            importer.textureCompression=TextureImporterCompression.Uncompressed;importer.SaveAndReimport();
        }
        CropCells("Assets/Art/RecoveredOriginal/Processed/Animals/lion_actions.png",output,"lion_ride",2,3,new[]{4,5});
        CropCells(output+"/coins.png",output,"coin",2,1,new[]{0,1});
        CropCells(output+"/balls.png",output,"ball",2,1,new[]{0,1});
        Debug.Log("JACKPOT_ORIGINAL_ARTWORK_READY");
    }
    private static void CropCells(string source,string output,string stem,int columns,int rows,int[] frames) {
        var sheet=new Texture2D(2,2,TextureFormat.RGBA32,false);
        if(!sheet.LoadImage(File.ReadAllBytes(source))) throw new Exception("Invalid atlas "+source);
        Color32[] pixels=sheet.GetPixels32();
        for(int i=0;i<pixels.Length;i++) if(pixels[i].r<8 && pixels[i].g<8 && pixels[i].b<8) pixels[i].a=0;
        sheet.SetPixels32(pixels);sheet.Apply();
        int cw=sheet.width/columns,ch=sheet.height/rows;
        for(int k=0;k<frames.Length;k++) {
            int f=frames[k],ox=(f%columns)*cw,oy=(rows-1-f/columns)*ch;
            int left=cw,right=-1,bottom=ch,top=-1;
            for(int y=0;y<ch;y++) for(int x=0;x<cw;x++) {
                Color c=sheet.GetPixel(ox+x,oy+y);
                if(c.a>.03f && (c.r>.03f || c.g>.03f || c.b>.03f)) {
                    left=Math.Min(left,x);right=Math.Max(right,x);bottom=Math.Min(bottom,y);top=Math.Max(top,y);
                }
            }
            if(right<left) throw new Exception("Empty sprite "+stem+f);
            int width=right-left+1,height=top-bottom+1;
            var crop=new Texture2D(width,height,TextureFormat.RGBA32,false);
            crop.SetPixels(sheet.GetPixels(ox+left,oy+bottom,width,height)); crop.Apply();
            string asset=output+"/"+stem+k+".png"; File.WriteAllBytes(asset,crop.EncodeToPNG());
            UnityEngine.Object.DestroyImmediate(crop); AssetDatabase.ImportAsset(asset,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(asset);
            importer.alphaIsTransparency=true;importer.mipmapEnabled=false;importer.filterMode=FilterMode.Point;
            importer.textureCompression=TextureImporterCompression.Uncompressed;importer.SaveAndReimport();
        }
        UnityEngine.Object.DestroyImmediate(sheet);
    }
}

