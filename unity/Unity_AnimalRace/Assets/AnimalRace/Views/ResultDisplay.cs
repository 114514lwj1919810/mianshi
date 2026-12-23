using System;
using UnityEngine;

public sealed class ResultDisplay : MonoBehaviour
{
    public const float MaximumResultHoldSeconds = 1.5f;

    public event Action ResultCompleted;
    [SerializeField]
    private DisplayStateController displayController;

    [SerializeField]
    private AndroidSerialService serialService;

    private uint activeSequence = uint.MaxValue;
    private float shownAt;
    private bool completionSent;
    private bool activeDemo;
    private float announcementDoneAt=-1f;
    private float PresentationTime { get { return displayController.PresentationTime; } }

    public DisplayStateController DisplayController
    {
        get { return displayController; }
        set { displayController = value; }
    }

    public AndroidSerialService SerialService
    {
        get { return serialService; }
        set { serialService = value; }
    }

    public bool IsVisible
    {
        get { return displayController != null && displayController.CurrentPage == DisplayPage.Result; }
    }

    public bool CompletionSent { get { return completionSent; } }

    private void Awake()
    {
        if (displayController == null)
        {
            displayController = FindObjectOfType<DisplayStateController>();
        }

        if (serialService == null)
        {
            serialService = FindObjectOfType<AndroidSerialService>();
        }
    }

    private void Update()
    {
        if(displayController!=null && displayController.GameplayPaused) return;
        if (!IsVisible)
        {
            activeSequence = uint.MaxValue;
            return;
        }

        if (activeSequence != displayController.CurrentSequence)
        {
            activeSequence = displayController.CurrentSequence;
            shownAt = PresentationTime;
            completionSent = false;
            activeDemo = displayController.IsStandbyDemo;
            announcementDoneAt=-1f;
        }

        float durationSeconds = GetPresentationDurationSeconds(
            displayController.ResultDurationMilliseconds, activeDemo);
        if(displayController.BonusActive && !activeDemo) durationSeconds=JackpotPresentation.RainEndSeconds;
        bool elapsedReady=PresentationTime-shownAt>=durationSeconds;
        if(displayController.AudioTimelineEnabled && !activeDemo) {
            if(displayController.AudioPresentationDone && announcementDoneAt<0f) announcementDoneAt=PresentationTime;
            elapsedReady=IsAudioCompletionReady(displayController.AudioPresentationDone,
                displayController.BonusActive,displayController.BonusElapsed);
            if(PresentationTime-shownAt>=(displayController.BonusActive?32f:20f)) elapsedReady=true;
        }
        if (!completionSent && elapsedReady)
        {
            completionSent = true;
            uint completedRound = displayController.CurrentRound;
            if (serialService != null)
            {
                serialService.SendText(
                    (activeDemo ? "DEMO_RESULT_OVER:seq=" : "RESULT_OVER:seq=") +
                    displayController.CurrentSequence +
                    ",round=" + displayController.CurrentRound + "\r\n");
            }

            Action completed = ResultCompleted;
            if (completed != null)
            {
                completed();
            }

            displayController.CompleteResultPresentation(completedRound);
        }
    }

    public static bool IsAudioCompletionReady(bool audioDone,bool bonusActive,float bonusElapsed)
    {
        return audioDone && (!bonusActive || bonusElapsed>=JackpotPresentation.RainEndSeconds);
    }

    public static float GetPresentationDurationSeconds(int requestedMilliseconds)
    {
        return GetPresentationDurationSeconds(requestedMilliseconds, false);
    }

    public static float GetPresentationDurationSeconds(int requestedMilliseconds, bool isDemo)
    {
        float requestedSeconds = requestedMilliseconds / 1000f;
        if (isDemo)
        {
            return Mathf.Max(0.25f, requestedSeconds);
        }
        return Mathf.Min(MaximumResultHoldSeconds, Mathf.Max(0.25f, requestedSeconds));
    }

    public string Headline
    {
        get {
            if (displayController == null) return string.Empty;
            return displayController.PartnerId == 0
                ? displayController.WinnerName + "获胜"
                : displayController.WinnerName + "与" + AnimalCatalog.GetName(displayController.PartnerId) + "并列第一";
        }
    }

    public string Detail
    {
        get
        {
            if (displayController == null)
            {
                return string.Empty;
            }

            if (displayController.IsStandbyDemo)
            {
                return "待机演示局（不计分、不结算）";
            }

            return "本局中奖：" + displayController.WinTotalPoints + "积分\n" +
                   (displayController.PartnerId == 0
                       ? "赔率：" + displayController.ResultOdds + "倍\n"
                       : "两只分别按各自倍率结算\n") +
                   "奖励已进入 WIN，尚未加入 CREDIT\n" +
                   "WIN：" + displayController.WinPoints + "  CREDIT：" +
                   displayController.Balance;
        }
    }
}
