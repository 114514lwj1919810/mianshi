using System;
using UnityEngine;

public static class CollectionReadyTests
{
    public static void Run()
    {
        if(ResultDisplay.IsAudioCompletionReady(false,false,999f)) throw new Exception("Wait until winner call finishes");
        if(!ResultDisplay.IsAudioCompletionReady(true,false,0f)) throw new Exception("Ordinary collection must unlock immediately after audio");
        if(ResultDisplay.IsAudioCompletionReady(true,true,JackpotPresentation.RainEndSeconds-.001f)) throw new Exception("Do not cut off bonus rain");
        if(!ResultDisplay.IsAudioCompletionReady(true,true,JackpotPresentation.RainEndSeconds)) throw new Exception("Bonus collection unlocks when presentation finishes");
        Debug.Log("COLLECTION_READY_TESTS_PASSED no extra ordinary hold, winner call gate, bonus natural drain preserved");
    }
}
