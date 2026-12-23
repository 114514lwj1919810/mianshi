using System;
using System.IO;
using UnityEditor;
using UnityEngine;

public static class OriginalRanksBuild
{
    const string Source="Assets/Art/RecoveredOriginal/Source/ui_finish_ranks_original_96x216.png";
    public const string Output="Assets/Resources/AvatarFrames/finish_ranks_clean.png";
    public static void Prepare()
    {
        PrepareTopDigits();
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        var output=new Texture2D(384,864,TextureFormat.RGBA32,false);
        try {
            if(!source.LoadImage(File.ReadAllBytes(Source)) || source.width!=96 || source.height!=216)
                throw new Exception("Original rank atlas must be 96x216");
            var input=source.GetPixels32();var atlas=new Color32[384*864];
            Color32[] brightFills={new Color32(255,235,80,255),new Color32(255,53,53,255),
                new Color32(86,198,230,255),new Color32(255,88,155,255),
                new Color32(112,89,255,255),new Color32(135,225,91,255)};
            int black=0,brown=0;
            for(int row=0;row<6;row++) for(int column=0;column<2;column++) {
                var cell=new Color32[48*36];
                for(int y=0;y<36;y++) for(int x=0;x<48;x++) {
                    Color32 c=input[(row*36+y)*96+x];
                    if(c.r==0 && c.g==0 && c.b==0) { c=new Color32();black++; }
                    else if(c.r<220 && c.r>=c.g && c.g>=c.b && c.r-c.b>35) brown++;
                    cell[y*48+x]=c;
                }
                // Fill only isolated black pinholes enclosed by the white interior.
                // Real numeral holes and the exterior remain transparent.
                var visited=new bool[cell.Length];
                for(int start=0;start<cell.Length;start++) {
                    if(visited[start] || cell[start].a!=0) continue;
                    var queue=new System.Collections.Generic.Queue<int>();
                    var region=new System.Collections.Generic.List<int>();
                    queue.Enqueue(start);visited[start]=true;bool edge=false;int neighbours=0,whiteNeighbours=0;
                    while(queue.Count>0) {
                        int p=queue.Dequeue();region.Add(p);int px=p%48,py=p/48;
                        if(px==0 || px==47 || py==0 || py==35) edge=true;
                        int[] next={p-1,p+1,p-48,p+48};
                        for(int k=0;k<4;k++) {
                            int n=next[k];if(n<0 || n>=cell.Length || (k<2 && n/48!=py)) continue;
                            Color32 c=cell[n];
                            if(c.a==0) { if(!visited[n]) { visited[n]=true;queue.Enqueue(n); } }
                            else { neighbours++;if(Math.Min(c.r,Math.Min(c.g,c.b))>=200) whiteNeighbours++; }
                        }
                    }
                    if(!edge && neighbours>0 && whiteNeighbours*4>=neighbours*3 && region.Count<=4)
                        foreach(int p in region) cell[p]=new Color32(255,255,255,255);
                }
                // Work on each complete 48x36 cell independently: no neighbour bleed.
                cell=SmoothArtworkBuild.Scale2x(cell,48,36);
                cell=SmoothArtworkBuild.Scale2x(cell,96,72);
                // One shared outline and mask: only the pale inner fill flashes.
                // Keep white, gold and dark-brown outlines pixel-identical.
                if(column==1) {
                var eligible=new bool[cell.Length];
                for(int i=0;i<cell.Length;i++) {
                    Color32 c=cell[i];
                    int max=Math.Max(c.r,Math.Max(c.g,c.b)),min=Math.Min(c.r,Math.Min(c.g,c.b));
                    bool yellowFill=row==5 && c.r>235 && c.g>150 && c.g<225 && c.b<40;
                    eligible[i]=c.a>0 && ((max>200 && min>80 && max-min>25) || yellowFill);
                }
                var seen=new bool[cell.Length];
                var largest=new System.Collections.Generic.List<int>();
                for(int start=0;start<cell.Length;start++) {
                    if(seen[start] || !eligible[start]) continue;
                    var region=new System.Collections.Generic.List<int>();
                    var pending=new System.Collections.Generic.Queue<int>();pending.Enqueue(start);seen[start]=true;
                    while(pending.Count>0) {
                        int p=pending.Dequeue();region.Add(p);
                        int[] next={p-1,p+1,p-192,p+192};
                        for(int k=0;k<4;k++) {
                            int n=next[k];if(n<0 || n>=cell.Length || (k<2 && n/192!=p/192)) continue;
                            if(!seen[n] && eligible[n]) { seen[n]=true;pending.Enqueue(n); }
                        }
                    }
                    if(region.Count>largest.Count) largest=region;
                }
                foreach(int p in largest) { Color32 fill=brightFills[5-row];fill.a=cell[p].a;cell[p]=fill; }
                }
                cell=SmoothArtworkBuild.Antialias(cell,192,144);
                for(int y=0;y<144;y++) for(int x=0;x<192;x++)
                    atlas[(row*144+y)*384+column*192+x]=cell[y*192+x];
            }
            if(brown==0 || black==0) throw new Exception("Original border palette missing");
            for(int y=0;y<864;y++) for(int x=0;x<192;x++) {
                Color32 normal=atlas[y*384+x];
                int max=Math.Max(normal.r,Math.Max(normal.g,normal.b)),min=Math.Min(normal.r,Math.Min(normal.g,normal.b));
                // Protect antialiased outline pixels too, not just solid white.
                if(min>225 || max<200 || max-min<20) atlas[y*384+x+192]=normal;
                if(normal.a!=atlas[y*384+x+192].a)
                    throw new Exception("Flashing frame changes numeral size or silhouette");
            }
            foreach(Color32 c in atlas) if(c.a>0 && c.r==0 && c.g==0 && c.b==0)
                throw new Exception("Opaque pure-black residue in rank atlas");
            output.SetPixels32(atlas);output.Apply();File.WriteAllBytes(Output,output.EncodeToPNG());
            AssetDatabase.ImportAsset(Output,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(Output);
            importer.textureType=TextureImporterType.Default;importer.alphaIsTransparency=true;
            importer.filterMode=FilterMode.Bilinear;importer.wrapMode=TextureWrapMode.Clamp;
            importer.mipmapEnabled=false;importer.npotScale=TextureImporterNPOTScale.None;
            importer.textureCompression=TextureImporterCompression.Uncompressed;importer.maxTextureSize=2048;
            importer.SaveAndReimport();
            Debug.Log("WHITE_FRAME_RANK_TESTS_PASSED identical white outlines and silhouettes, original palette, no pure black");
        } finally { UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(output); }
    }
    public static void PrepareTopDigits()
    {
        const string path="Assets/Resources/SmoothedArtwork/ui_top_digits.png";
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        var output=new Texture2D(960,128,TextureFormat.RGBA32,false);
        try {
            if(!source.LoadImage(File.ReadAllBytes("Assets/Art/RecoveredOriginal/Source/ui_top_digits_user_240x32.png")) ||
               source.width!=240 || source.height!=32) throw new Exception("Top reference must be 240x32");
            var input=source.GetPixels32();var atlas=new Color32[960*128];int brown=0;
            for(int digit=0;digit<10;digit++) {
                var cell=new Color32[24*32];
                for(int y=0;y<32;y++) for(int x=0;x<24;x++) {
                    Color32 c=input[y*240+digit*24+x];
                    if(c.r==0 && c.g==0 && c.b==0) c=new Color32();
                    if(c.a>0 && c.r==52 && c.g==14 && c.b==6) brown++;
                    cell[y*24+x]=c;
                }
                cell=SmoothArtworkBuild.Scale2x(cell,24,32);
                cell=SmoothArtworkBuild.Scale2x(cell,48,64);
                cell=SmoothArtworkBuild.Antialias(cell,96,128);
                for(int y=0;y<128;y++) for(int x=0;x<96;x++) atlas[y*960+digit*96+x]=cell[y*96+x];
            }
            if(brown!=2000) throw new Exception("Top digit original brown outline not preserved");
            foreach(Color32 c in atlas) if(c.a>0 && c.r==0 && c.g==0 && c.b==0)
                throw new Exception("Opaque black in top digit atlas");
            output.SetPixels32(atlas);output.Apply();File.WriteAllBytes(path,output.EncodeToPNG());
            AssetDatabase.ImportAsset(path,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(path);
            importer.textureType=TextureImporterType.Default;importer.alphaIsTransparency=true;
            importer.filterMode=FilterMode.Bilinear;importer.wrapMode=TextureWrapMode.Clamp;
            importer.mipmapEnabled=false;importer.npotScale=TextureImporterNPOTScale.None;
            importer.textureCompression=TextureImporterCompression.Uncompressed;importer.maxTextureSize=2048;
            importer.SaveAndReimport();
            Debug.Log("TOP_BROWN_DIGITS_TESTS_PASSED ten independent cells, original 52/14/6 border, no opaque black");
        } finally { UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(output); }
    }
}
