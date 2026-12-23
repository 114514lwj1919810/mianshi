using System;
using UnityEditor;
using UnityEngine;

public static class HistoryArtworkTests
{
    private static void Check(bool ok,string reason) { if(!ok) throw new Exception(reason); }
    public static void Run()
    {
        var source=AssetDatabase.LoadAssetAtPath<Texture2D>("Assets/Art/RecoveredOriginal/Source/ui_history_panel.png");
        var occupied=AnimalRaceUI.CreateUnnumberedHistoryPanel(source);
        Check(occupied!=null,"Original 120x272 numbered panel must be readable");
        try {
            Color32[] original=source.GetPixels32(),clean=occupied.GetPixels32();
            int[] changed=new int[10];
            for(int y=0;y<272;y++) for(int x=0;x<120;x++) {
                int at=(271-y)*120+x;
                if(original[at].Equals(clean[at])) continue;
                int col=x<60?0:1,row=y/54;
                Check(row<5,"Outer frame must be untouched");
                int dx=x-31-col*57,dy=y-27-row*54;
                Check(dx*dx+dy*dy<=324 && clean[at].Equals(new Color32(182,182,182,255)),
                    "Only glyph art inside the disc may change");
                changed[row*2+col]++;
            }
            for(int i=0;i<10;i++) {
                Check(changed[i]>100,"All 10 slots must have their original labels hidden behind occupied portraits");
                Rect cell=AnimalRaceUI.GetHistoryIconBounds(i),slid=AnimalRaceUI.GetHistoryIconBounds(i,-160f);
                Check(Mathf.Approximately(cell.x-slid.x,160f) && cell.y==slid.y &&
                    cell.width==slid.width && cell.height==slid.height,"History slide only changes x");
            }
        } finally { UnityEngine.Object.DestroyImmediate(occupied); }
        var smooth=SmoothArtwork.Resolve(source) as Texture2D;
        Check(smooth!=null && smooth.isReadable && smooth.width==480 && smooth.height==1088,
            "History panel must use the 4x smoothed artwork");
        var pixels=smooth.GetPixels32();
        Check(pixels[0].a==0 && pixels[479].a==0 && pixels[1087*480].a==0 && pixels[pixels.Length-1].a==0,
            "All black corner backing must be transparent");
        Check(pixels[(1087-1076)*480+240].Equals(new Color32(46,27,8,255)) &&
            pixels[1047*480].Equals(new Color32(46,27,8,255)), "Keep the original brown outer rim");
        bool feathered=false;
        foreach(Color32 pixel in pixels) if(pixel.a>0 && pixel.a<255 && pixel.r>pixel.g && pixel.g>pixel.b) {
            feathered=true; break;
        }
        Check(feathered,"Brown edge must have antialiased coverage");
        var smoothOccupied=AnimalRaceUI.CreateUnnumberedHistoryPanel(smooth);
        Check(smoothOccupied!=null && smoothOccupied.width==smooth.width,"Filled slots must use matching smoothing");
        UnityEngine.Object.DestroyImmediate(smoothOccupied);
        Debug.Log("HISTORY_ARTWORK_TESTS_PASSED original numbered panel, ten occupied masks, unchanged slot geometry");
    }
}
