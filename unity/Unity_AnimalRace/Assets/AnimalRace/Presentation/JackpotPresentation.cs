using System;
using UnityEngine;
public static class JackpotPresentation
{
    public const float IntroSeconds=15.024f,RollSeconds=5.04f,TransferSeconds=0f;
    public const float ReelChangesPerSecond=20f;
    public const float CoinLifetime=1.65f,EndHoldSeconds=3f;
    public const float RainEndSeconds=RollSeconds+CoinLifetime,ResultSeconds=RainEndSeconds+EndHoldSeconds;
    public const float ChaseStart=1.2f,ChaseFrom=800f,ChaseTo=-160f,LionLeadFraction=.45f;
    public const float BallDiameter=70f;
    public const float CoinEmitterLeft=160f,CoinEmitterRight=480f;
    public const int CoinCount=95;
    public static float CoinAge(int index,float elapsed) {
        return Mathf.Repeat(elapsed-index*CoinLifetime/CoinCount,CoinLifetime);
    }
    public static float DrainingCoinAge(int index,float elapsed) {
        // A negative age means this slot hasn't emitted its first coin yet.
        float firstAge=elapsed-index*CoinLifetime/CoinCount;
        if(firstAge<-.000001f) return -1f;
        if(firstAge<CoinLifetime) return Mathf.Max(0f,firstAge);
        if(elapsed<RollSeconds) return CoinAge(index,elapsed);
        return CoinAge(index,RollSeconds)+(elapsed-RollSeconds);
    }
    public static float SpeedRatio { get { return 3f*(1f-LionLeadFraction); } }
    public static float LionPassSeconds { get { return (ChaseFrom-ChaseTo)/LionSpeed; } }
    public static float LionSpeed { get { return 840f/2.88f; } }
    public static float FollowerSpeed { get { return LionSpeed/SpeedRatio; } }
    public static float FollowersStart { get { return ChaseStart+LionLeadFraction*LionPassSeconds; } }
    public static float LionExit { get { return ChaseStart+LionPassSeconds; } }
    public static float LionReturn { get { return FollowersStart+(ChaseFrom-ChaseTo)/FollowerSpeed; } }
    public static float FollowersReturn { get { return LionReturn+LionLeadFraction*LionPassSeconds; } }
    public static Rect FireworkBounds(int index) { return new Rect(-10f+index*165f,230f+(index%2)*12f,190f,245f); }
    public static string Digits(int value,float elapsed) {
        char[] target=value.ToString("D6").ToCharArray(),text="000000".ToCharArray();
        float slot=RollSeconds/6f;
        for(int i=0;i<6;i++) {
            float start=(5-i)*slot;
            if(elapsed>=start+slot) text[i]=target[i];
            else if(elapsed>=start) text[i]=(char)('0'+((int)((elapsed-start)*ReelChangesPerSecond)+3)%10);
        }
        return new string(text);
    }
    public static int VisualWin(int total,int bonus,float elapsed) {
        return elapsed<RollSeconds?Math.Max(0,total-bonus):total;
    }
    public static float ChaseX(int animal,float elapsed,out bool right) {
        right=elapsed>=(animal==1?LionReturn:FollowersReturn);
        if(animal==1) {
            if(elapsed<ChaseStart) return ChaseFrom+1f;
            if(right) return ChaseTo+(elapsed-LionReturn)*LionSpeed;
            if(elapsed>LionExit) return ChaseTo-1f;
            return ChaseFrom-(elapsed-ChaseStart)*LionSpeed;
        }
        if(elapsed<FollowersStart) return ChaseFrom+1f;
        if(right) return ChaseTo+(elapsed-FollowersReturn)*FollowerSpeed;
        if(elapsed>=LionReturn) return ChaseTo-1f;
        return ChaseFrom-(elapsed-FollowersStart)*FollowerSpeed;
    }
}

