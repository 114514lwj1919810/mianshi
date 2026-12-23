using System;
using System.IO;
using UnityEditor;
using UnityEngine;

public static class PureRanksBuild
{
    static bool Black(Color32 c) { return c.r==0 && c.g==0 && c.b==0; }
    static int Distance(Color32 a,Color32 b) { int r=a.r-b.r,g=a.g-b.g,v=a.b-b.b;return r*r+g*g+v*v; }
    public static void Prepare()
    {
        var image=new Texture2D(2,2,TextureFormat.RGBA32,false);
        var output=new Texture2D(384,864,TextureFormat.RGBA32,false);
        try {
            image.LoadImage(File.ReadAllBytes("Assets/Art/RecoveredOriginal/Source/ui_finish_ranks_original_96x216.png"));
            if(image.width!=96 || image.height!=216) throw new Exception("Unexpected original rank layout");
            var raw=image.GetPixels32();var atlas=new Color32[384*864];
            Color32 brown=new Color32(64,41,7,255),white=new Color32(255,255,255,255);
            Color32[] fills={new Color32(135,225,91,255),new Color32(112,89,255,255),new Color32(255,88,155,255),
                new Color32(86,198,230,255),new Color32(255,53,53,255),new Color32(255,192,0,255)};
            int originalBrown=0;
            for(int row=0;row<6;row++) {
                var left=new Color32[48*36];var right=new Color32[48*36];
                for(int y=0;y<36;y++) for(int x=0;x<48;x++) {
                    int i=y*48+x;Color32 a=raw[(row*36+y)*96+x],b=raw[(row*36+y)*96+x+48];
                    left[i]=Black(a)?new Color32():a;
                    // Right colours and brown border come ONLY from the original right column.
                    // The left column supplies only the extra white outer coverage.
                    if(!Black(b)) {
                        if(left[i].a==0) throw new Exception("Right numeral outside common white frame");
                        right[i]=Distance(b,brown)<=Distance(b,fills[row])?brown:fills[row];
                        if(b.Equals(brown)) { originalBrown++;if(!right[i].Equals(brown)) throw new Exception("Original brown border changed"); }
                    } else right[i]=left[i].a>0?white:new Color32();
                }
                // Repair only the isolated one/two-pixel black pinholes inside white fill.
                for(int y=1;y<35;y++) for(int x=1;x<47;x++) {
                    int i=y*48+x;if(left[i].a!=0) continue;int neighbours=0;
                    foreach(int n in new[]{i-1,i+1,i-48,i+48}) {
                        Color32 c=left[n];if(c.a>0 && Math.Min(c.r,Math.Min(c.g,c.b))>220) neighbours++;
                    }
                    if(neighbours>=3) {left[i]=white;right[i]=white;}
                }
                for(int column=0;column<2;column++) {
                    var cell=column==0?left:right;
                    cell=SmoothArtworkBuild.Scale2x(cell,48,36);
                    cell=SmoothArtworkBuild.Scale2x(cell,96,72);
                    cell=SmoothArtworkBuild.Antialias(cell,192,144);
                    for(int y=0;y<144;y++) for(int x=0;x<192;x++) atlas[(row*144+y)*384+column*192+x]=cell[y*192+x];
                }
            }
            if(originalBrown!=1420) throw new Exception("Original right brown-border count changed");
            // Share coverage at antialiased exterior pixels, never copy left RGB into right.
            for(int y=0;y<864;y++) for(int x=0;x<192;x++) {
                int a=y*384+x,b=a+192;
                Color32 c=atlas[b];c.a=atlas[a].a;atlas[b]=c;
                if(c.a>0 && Black(c)) atlas[b]=new Color32(255,255,255,c.a);
            }
            output.SetPixels32(atlas);output.Apply();
            const string path="Assets/Resources/AvatarFrames/finish_ranks_clean.png";
            File.WriteAllBytes(path,output.EncodeToPNG());AssetDatabase.ImportAsset(path,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(path);
            importer.textureType=TextureImporterType.Default;importer.alphaIsTransparency=true;
            importer.filterMode=FilterMode.Bilinear;importer.wrapMode=TextureWrapMode.Clamp;
            importer.mipmapEnabled=false;importer.npotScale=TextureImporterNPOTScale.None;
            importer.textureCompression=TextureImporterCompression.Uncompressed;importer.maxTextureSize=2048;importer.SaveAndReimport();
            Debug.Log("PURE_RIGHT_RANK_TESTS_PASSED original right fills and 1420 brown-border pixels, shared white coverage, no left RGB overlay");
        } finally { UnityEngine.Object.DestroyImmediate(image);UnityEngine.Object.DestroyImmediate(output); }
    }
}
