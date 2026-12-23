using System;
using System.IO;
using UnityEngine;

public static class RainAndRankTests
{
    static void Check(bool ok,string message) { if(!ok) throw new Exception(message); }
    public static void Run()
    {
        Check(JackpotPresentation.EndHoldSeconds==3f,"Three seconds after bonus finishes");
        for(int i=0;i<JackpotPresentation.CoinCount;i++) {
            float spawn=i*JackpotPresentation.CoinLifetime/JackpotPresentation.CoinCount;
            Check(JackpotPresentation.DrainingCoinAge(i,spawn-.001f)<0f,"No prefilled rain");
            float initial=JackpotPresentation.DrainingCoinAge(i,spawn);
            Check(initial>=0f && initial<.000001f,"Coins enter from above");
            float a=JackpotPresentation.DrainingCoinAge(i,JackpotPresentation.RollSeconds);
            float b=JackpotPresentation.DrainingCoinAge(i,JackpotPresentation.RollSeconds+.1f);
            Check(Mathf.Abs(b-a-.1f)<.0001f,"Existing coins keep falling without resetting");
            Check(JackpotPresentation.DrainingCoinAge(i,JackpotPresentation.RainEndSeconds)>=JackpotPresentation.CoinLifetime-.0001f,"All coins drain naturally");
        }
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        var clean=new Texture2D(2,2,TextureFormat.RGBA32,false);
        try {
            source.LoadImage(File.ReadAllBytes("Assets/Resources/SmoothedArtwork/ui_finish_ranks.png"));
            clean.LoadImage(File.ReadAllBytes("Assets/Resources/AvatarFrames/finish_ranks_clean.png"));
            Check(source.width==clean.width && source.height==clean.height,"Same number atlas dimensions");
            int brown=0;
            foreach(Color32 c in clean.GetPixels32()) {
                Check(c.a==0 || c.r!=0 || c.g!=0 || c.b!=0,"No opaque pure-black remnants");
                if(c.a==255 && c.r<220 && c.r>=c.g && c.g>=c.b && c.r-c.b>35) brown++;
            }
            Check(brown>1000,"Keep original dark-brown borders, not recoloured left-column outlines");
            for(int y=0;y<clean.height;y++) for(int x=0;x<clean.width/2;x++) {
                Color32 a=clean.GetPixel(x,y),b=clean.GetPixel(x+clean.width/2,y);
                Check(a.a==b.a,"Both frames have the same size, position and contour");
                // Only the exterior white frame is shared; original inner colours differ.
                if(a.a>0 && a.a<255 && Math.Min(a.r,Math.Min(a.g,a.b))>235)
                    Check(Math.Min(b.r,Math.Min(b.g,b.b))>225,"Both frames retain white outer antialias coverage");
            }
            for(int row=0;row<6;row++) {
                int differences=0;
                for(int y=row*144;y<(row+1)*144;y++) for(int x=0;x<192;x++)
                    if(!clean.GetPixel(x,y).Equals(clean.GetPixel(x+192,y))) differences++;
                Check(differences>20,"Each numeral changes fill while the white frame stays fixed");
            }
        } finally { UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(clean); }
        Debug.Log("RAIN_AND_RANK_TESTS_PASSED natural drainage, original two-column palette and brown border, no pure black");
    }
}
