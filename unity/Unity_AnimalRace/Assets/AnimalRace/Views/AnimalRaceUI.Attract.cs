using UnityEngine;

public sealed partial class AnimalRaceUI
{
    public static Rect AttractAnimalBounds { get { return new Rect(384f,93f,160f,140f); } }
    public static Rect DemoPromptUv { get { return new Rect(0f,5f/6f,1f,1f/6f); } }
    public static Rect AttractGlyphUv(char letter)
    {
        int column,row;
        if(letter>='A' && letter<='Z') { int i=letter-'A'; column=i/10; row=i%10; }
        else if(letter>='0' && letter<='3') { column=2; row=6+letter-'0'; }
        else if(letter>='4' && letter<='9') { column=3; row=letter-'4'; }
        else return new Rect();
        return new Rect(column*.25f,1f-(row+1)*39f/392f,.25f,39f/392f);
    }
    private bool CanShowAttract()
    {
        return !displayController.Network.Mode && displayController.CurrentPage!=DisplayPage.Fault &&
            displayController.CurrentPage!=DisplayPage.Setting &&
            (settingsDisplay==null || !settingsDisplay.ShouldRender);
    }
    private void DrawAttractPrompts()
    {
        if(!CanShowAttract()) return;
        if(displayController.BetRequiredVisible) return;
        if(displayController.Attract.Phase==1 && originalStartLetters!=null) {
            const string word="CONTINUE";
            for(int i=0;i<word.Length;i++) SmoothArtwork.DrawTextureWithTexCoords(new Rect(154+i*32,216,32,40),originalStartLetters,AttractGlyphUv(word[i]),true);
            string digits=displayController.Attract.ContinueSeconds.ToString();
            for(int i=0;i<digits.Length;i++) SmoothArtwork.DrawTextureWithTexCoords(new Rect(430+(2-digits.Length+i)*28,216,28,40),originalStartLetters,AttractGlyphUv(digits[i]),true);
        } else if(displayController.IsStandbyDemo && originalBetPrompt!=null &&
                  AttractPresentationState.DemoPromptVisible(Time.unscaledTime)) {
            GUI.DrawTexture(new Rect(224,286,192,48),Resources.Load<Texture2D>("IsolatedPrompts/button0"));
        }
    }
}
