using UnityEngine;
public sealed partial class AnimalRaceUI
{
    private Texture2D jackpotFireworks,jackpotCoin,jackpotBall,jackpotLion;
    private readonly Texture2D[] jackpotRide=new Texture2D[2],coinsCropped=new Texture2D[2],ballsCropped=new Texture2D[2];
    private void LoadJackpotArtwork() {
        if(jackpotFireworks!=null) return;
        jackpotFireworks=Resources.Load<Texture2D>("JackpotOriginal/fireworks");
        jackpotCoin=Resources.Load<Texture2D>("JackpotOriginal/coins");
        jackpotBall=Resources.Load<Texture2D>("JackpotOriginal/balls");
        jackpotLion=Resources.Load<Texture2D>("JackpotOriginal/lion");
        for(int i=0;i<2;i++) {
            jackpotRide[i]=Resources.Load<Texture2D>("JackpotOriginal/lion_ride"+i);
            coinsCropped[i]=Resources.Load<Texture2D>("JackpotOriginal/coin"+i);
            ballsCropped[i]=Resources.Load<Texture2D>("JackpotOriginal/ball"+i);
        }
    }
    private static void Atlas(Texture2D texture,Rect rect,int frame,int columns,int rows,bool mirror=false) {
        if(texture!=null) SmoothArtwork.DrawTextureWithTexCoords(rect,texture,new Rect(((frame%columns)+(mirror?1:0))/(float)columns,
            1f-(frame/columns+1)/(float)rows,(mirror?-1f:1f)/columns,1f/rows),true);
    }
    private void DrawJackpotIntro(float elapsed) {
        LoadJackpotArtwork(); if(elapsed<0 || elapsed>JackpotPresentation.IntroSeconds) return;
        GUI.BeginClip(new Rect(0,31,640,390));
        for(int animal=1;animal<=6;animal++) {
            bool right; float x=JackpotPresentation.ChaseX(animal,elapsed,out right);
            if(elapsed<1.2f || x< -160 || x>800) continue;
            Vector2 size=GetRacerBoundsSize(animal); float foot=GetLaneFootBaseline(animal)-31;
            if(animal==1) {
                // Keep the leader in the middle of the picture, at race scale.
                float ballTop=240f-31f-JackpotPresentation.BallDiameter*.5f;
                Rect ball=new Rect(x-JackpotPresentation.BallDiameter*.5f,ballTop,JackpotPresentation.BallDiameter,JackpotPresentation.BallDiameter);
                int frame=(int)(elapsed*5f)%2;
                Atlas(ballsCropped[frame],ball,0,1,1,right);
                Texture2D actions=GetAnimalTexture(animalObstacleSheets,1);
                Texture2D run=GetAnimalTexture(animalRunSheets,1);
                if(actions!=null && run!=null) {
                    // Same fixed action cells and pixel scale as the castle obstacle.
                    float scale=Mathf.Min(size.x/(run.width/4f),size.y/run.height);
                    float width=actions.width*.5f*scale,height=actions.height/3f*scale;
                    Atlas(actions,new Rect(x-width*.5f,ballTop-height+RecoveredFramePadding*scale,width,height),4+frame,2,3,right);
                }
            } else {
                Texture2D run=GetAnimalTexture(animalRunSheets,animal);
                if(run!=null) Atlas(run,new Rect(x-size.x*.5f,foot-size.y,size.x,size.y),AnimalRunFrames.Sample(elapsed*8.5f),4,1,right);
            }
        }
        GUI.EndClip();
    }
    private void DrawJackpotIntroFireworks(float elapsed)
    {
        LoadJackpotArtwork();
        GUI.BeginClip(new Rect(0,0,640,480));
        for(int i=0;i<4;i++) Atlas(jackpotFireworks,JackpotPresentation.FireworkBounds(i),
            elapsed<.8f?Mathf.Min(9,(int)(elapsed*12f)):9+(int)(elapsed*8f)%2,6,2);
        GUI.EndClip();
    }
    private void DrawJackpotPayout() {
        if(displayController.CurrentPage!=DisplayPage.Result || !displayController.BonusActive) return;
        if(displayController.AudioTimelineEnabled && displayController.AudioStage<2) return;
        LoadJackpotArtwork(); float elapsed=displayController.BonusElapsed;
        if(elapsed>=JackpotPresentation.RainEndSeconds) return;
        GUI.BeginClip(new Rect(0,0,640,480));
        for(int i=0;i<JackpotPresentation.CoinCount;i++) {
            uint seed=unchecked((uint)i*1103515245U+displayController.CurrentRound*12345U+17U);
            uint noise=seed^(seed>>11); noise*=2246822519U; noise^=noise>>13;
            float age=JackpotPresentation.DrainingCoinAge(i,elapsed);
            if(age<0f || age>=JackpotPresentation.CoinLifetime) continue;
            float direction=((noise>>18)%2001-1000f)/1000f;
            float origin=320f+((noise>>7)%2001-1000f)/100f;
            float spread=Mathf.Lerp(160f,300f,Mathf.Clamp01(age/1.3f));
            float x=origin+direction*spread;
            float y=-45+age*(190+(noise>>8)%120)+age*age*110;
            float width=28+((noise>>17)%17);
            Texture2D coin=coinsCropped[(int)(age*12+i)%2];
            if(coin!=null) Atlas(coin,new Rect(x,y,width*coin.width/coin.height,width),0,1,1);
        }
        GUI.EndClip();
    }
}

