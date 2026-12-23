using System;
using UnityEngine;

public sealed class AnimalRaceAnimationController : MonoBehaviour
{
    public const float FinishPosition01 = RaceCourseGeometry.CourseLength /
        (RaceCourseGeometry.StartWorldX - RaceCourseGeometry.EndWorldX);
    public const float FinishHoldSeconds = 1.5f;

    public event Action RaceCompleted;
    [SerializeField]
    private DisplayStateController displayController;

    [SerializeField]
    private AndroidSerialService serialService;

    private readonly float[] positions = new float[AnimalCatalog.Count];
    private RacePresentationPlan presentation;
    private readonly RaceObstaclePose[] obstaclePoses = new RaceObstaclePose[AnimalCatalog.Count];
    private int activeCourseScene = -1;
    [NonSerialized] public int ObstacleSceneIndexOverride = -1;
    [NonSerialized] public float VisualPreviewProgress = -1f;
    private uint activeSequence = uint.MaxValue;
    private uint activeRound;
    private int activeWinner;
    private int activePartner;
    private float raceStartedAt;
    private float jackpotIntroStartedAt;
    private bool jackpotIntro;
    private float PresentationTime { get { return displayController!=null?displayController.PresentationTime:Time.unscaledTime; } }
    public bool IsJackpotIntro { get { return jackpotIntro && IsRunning && PresentationTime<raceStartedAt; } }
    public float JackpotIntroElapsed { get { return Mathf.Max(0,PresentationTime-jackpotIntroStartedAt); } }
    private float raceMotionDurationSeconds = 1f;
    private bool finishHoldActive;
    private float finishHoldStartedAt;
    private bool finishSceneLocked;
    private bool raceOverSent;
    private bool raceCompletionNotified;
    private bool pausedByOverlay;
    private float pausedAt;
    private bool activeDemo;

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

    public bool IsRunning { get; private set; }
    public bool IsFinishHoldActive { get { return finishHoldActive; } }
    public bool IsFinishSceneLocked { get { return finishSceneLocked; } }
    public float FinishHoldElapsedSeconds
    {
        get
        {
            return finishHoldActive
                ? Mathf.Max(0f, PresentationTime - finishHoldStartedAt)
                : 0f;
        }
    }
    public float FinishSceneElapsedSeconds
    {
        get
        {
            return finishSceneLocked
                ? Mathf.Max(0f, PresentationTime - finishHoldStartedAt)
                : 0f;
        }
    }
    public bool RaceOverSent { get { return raceOverSent; } }
    public float Progress01 { get; private set; }
    public int ActiveCourseScene { get { return activeCourseScene; } }
    public bool HasObstacleCourse { get { return activeCourseScene >= 0; } }
    public RacePresentationPlan Presentation { get { return presentation; } }
    public RaceCourseLayout Course { get { return presentation == null ? RaceCourseLayout.Default : presentation.Course; } }
    public float CameraLeft
    {
        get
        {
            if (!IsRunning && !finishHoldActive && !finishSceneLocked && VisualPreviewProgress < 0f)
            {
                return Course.InitialCameraLeft;
            }

            // The camera follows the configured race clock, while the animals keep
            // their own seeded pace and can move ahead of or behind the camera.
            float elapsed = VisualPreviewProgress >= 0f
                ? VisualPreviewProgress * Course.Duration
                : Mathf.Clamp(PresentationTime - raceStartedAt, 0f, Course.Duration);
            if(IsJackpotIntro) return Course.InitialCameraLeft;
            return Course.GetCameraLeft(elapsed);
        }
    }
    public float GetWorldX(int animalId)
    {
        return presentation == null ? Course.StartWorldX + RaceCourseLayout.GetStartOffset(animalId)
            : GetObstaclePose(animalId).Foot.x;
    }

    public RaceObstaclePose GetObstaclePose(int animalId)
    {
        return AnimalCatalog.IsValidId(animalId) ? obstaclePoses[animalId - 1] : new RaceObstaclePose();
    }

    private void Awake()
    {
        Application.targetFrameRate=60;
        if (displayController == null)
        {
            displayController = FindObjectOfType<DisplayStateController>();
        }

        if (serialService == null)
        {
            serialService = FindObjectOfType<AndroidSerialService>();
        }

        ResetToStart();
    }

    private void Update()
    {
        if (displayController == null)
        {
            return;
        }
        if(displayController.GameplayPaused) return;

        if (displayController.CurrentPage == DisplayPage.Setting &&
            (IsRunning || finishHoldActive))
        {
            if (!pausedByOverlay)
            {
                pausedByOverlay = true;
                pausedAt = PresentationTime;
            }
            return;
        }

        if (displayController.CurrentPage == DisplayPage.Race)
        {
            if(activeNetworkRound!=0U && displayController.Network.Mode && displayController.Network.Phase==4 &&
               displayController.Network.Round==activeNetworkRound && displayController.Network.Connected)
                raceStartedAt=Mathf.MoveTowards(raceStartedAt,displayController.Network.ScheduledAt-Time.unscaledTime+PresentationTime+(activePartner>0?JackpotPresentation.IntroSeconds:0f),Time.unscaledDeltaTime*.05f);
            if (pausedByOverlay)
            {
                float pausedDuration = PresentationTime - pausedAt;
                raceStartedAt += pausedDuration;
                if (finishHoldActive)
                {
                    finishHoldStartedAt += pausedDuration;
                }
                pausedByOverlay = false;
            }
            if (activeSequence != displayController.CurrentSequence ||
                activeWinner != displayController.WinnerId || activePartner != displayController.PartnerId)
            {
                BeginRace(
                    displayController.CurrentSequence,
                    displayController.CurrentRound,
                    displayController.WinnerId,
                    displayController.RaceDurationMilliseconds,
                    displayController.PartnerId);
            }

            if (finishHoldActive)
            {
                TryCompleteFinishHold(PresentationTime - finishHoldStartedAt);
                return;
            }

            if (IsRunning)
            {
                if (VisualPreviewProgress >= 0f)
                {
                    Evaluate(VisualPreviewProgress);
                    return;
                }
                if(!activeDemo && displayController.AudioTimelineEnabled) {
                    if(IsJackpotIntro && !introAudioSent) introAudioSent=displayController.SendAudioEvent(1,0);
                    if(PresentationTime>=raceStartedAt && !fireworksAudioEnded) fireworksAudioEnded=displayController.SendAudioEvent(2,0);
                    if(PresentationTime>=raceStartedAt && !runAudioSent) runAudioSent=displayController.SendAudioEvent(3,0);
                }
                if(IsJackpotIntro || PresentationTime<raceStartedAt) return;
                float elapsed = PresentationTime - raceStartedAt;
                float progress = Mathf.Clamp01(elapsed / raceMotionDurationSeconds);
                if (!finishAudioSent && !activeDemo && elapsed >= raceMotionDurationSeconds)
                    finishAudioSent = displayController.SendMachineCommand(
                        "AUDIO_RACE_OVER:seq=" + activeSequence + ",round=" + activeRound);
                Evaluate(progress);
                if (progress >= 1f && !TryFinishWhenWinnerCrosses())
                {
                    FinishRace();
                }
            }
        }
        else if (displayController.CurrentPage == DisplayPage.Idle ||
                 displayController.CurrentPage == DisplayPage.Betting ||
                 displayController.CurrentPage == DisplayPage.Loading)
        {
            if (IsRunning || activeSequence != uint.MaxValue)
            {
                ResetToStart();
            }
        }
    }

    public float GetPosition01(int animalId)
    {
        return AnimalCatalog.IsValidId(animalId) ? positions[animalId - 1] : 0f;
    }

    public void BeginRace(uint sequence, uint round, int winnerId, int durationMilliseconds)
    {
        BeginRace(sequence, round, winnerId, durationMilliseconds, 0);
    }

    private readonly int[] audioPropCues=new int[6];
    private readonly bool[] audioPropClosed=new bool[6];
    private uint activeNetworkRound;
    private bool finishAudioSent;
    private bool introAudioSent,fireworksAudioEnded,runAudioSent;

    public void BeginRace(uint sequence, uint round, int winnerId, int durationMilliseconds, int partnerId)
    {
        System.Array.Clear(audioPropCues,0,audioPropCues.Length);
        System.Array.Clear(audioPropClosed,0,audioPropClosed.Length);
        finishAudioSent = false; introAudioSent=fireworksAudioEnded=runAudioSent=false;
        activeSequence = sequence;
        activeRound = round;
        activeWinner = winnerId;
        activePartner = partnerId;
        activeDemo = displayController != null && displayController.IsStandbyDemo;
        float totalDurationSeconds = Mathf.Max(0.25f, durationMilliseconds / 1000f);
        bool linked=displayController!=null && displayController.Network.Mode && displayController.Network.Phase==4 && displayController.Network.Participating;
        if(linked) totalDurationSeconds=displayController.Network.Duration/1000f;
        raceMotionDurationSeconds = totalDurationSeconds;
        raceStartedAt = PresentationTime;
        if(linked) raceStartedAt=displayController.Network.ScheduledAt-Time.unscaledTime+PresentationTime;
        float introSeconds=displayController!=null?displayController.RaceIntroMilliseconds/1000f:JackpotPresentation.IntroSeconds;
        jackpotIntro=!activeDemo && partnerId>0 && introSeconds>0;
        jackpotIntroStartedAt=linked?raceStartedAt:raceStartedAt-(JackpotPresentation.IntroSeconds-introSeconds);
        if(!activeDemo && partnerId>0) raceStartedAt+=linked?JackpotPresentation.IntroSeconds:introSeconds;
        activeNetworkRound=linked?displayController.Network.Round:0U;
        finishHoldActive = false;
        finishHoldStartedAt = 0f;
        finishSceneLocked = false;
        raceOverSent = false;
        raceCompletionNotified = false;
        pausedByOverlay = false;
        IsRunning = true;
        activeCourseScene = -1;
        AnimalRaceUI ui = GetComponent<AnimalRaceUI>();
        if (ObstacleSceneIndexOverride >= 0)
            activeCourseScene = Mathf.Clamp(ObstacleSceneIndexOverride, 0, 2);
        else if (ui != null && ui.HasObstacleArtwork)
            activeCourseScene = ui.GetActiveSceneIndex();
        if(linked) activeCourseScene=(int)((displayController.Network.Round-1U)%3U);
        presentation = new RacePresentationPlan(new RacePresentationRequest(winnerId,
            activeCourseScene, raceMotionDurationSeconds, linked?displayController.Network.Seed:RacePresentationPlan.CreateSeed(sequence, round), partnerId));
        Evaluate(0f);
    }

    public void Evaluate(float progress)
    {
        float clamped = Mathf.Clamp01(progress);
        Progress01 = clamped;
        for (int animalId = 1; animalId <= AnimalCatalog.Count; animalId++)
        {
            int index = animalId - 1;
            if (presentation != null)
            {
                obstaclePoses[index] = presentation.Sample(animalId, clamped * raceMotionDurationSeconds);
                positions[index] = Course.ToPosition01(obstaclePoses[index].Foot.x);
                int cue=obstaclePoses[index].PropAudioCue;
                int window=obstaclePoses[index].PropAudioWindowMs;
                if (IsRunning && !activeDemo && cue>0 && !audioPropClosed[index] && serialService != null &&
                    (cue>audioPropCues[index] || window==0) &&
                    serialService.SendText("PROP_AUDIO:"+activeSequence+","+activeRound+","+animalId+","+cue+","+window+"\r\n")) {
                    audioPropCues[index]=cue;
                    if(window==0) audioPropClosed[index]=true;
                }
            }
            else
                positions[index] = EvaluatePosition(animalId, activeWinner, clamped);
        }
    }

    public static float GetCourseFinishPosition(int animalId, int winnerId, uint sequence, uint round)
    {
        return RacePresentationPlan.GetFinishPosition(animalId, winnerId, sequence, round);
    }

    public static float EvaluatePosition(int animalId, int winnerId, float progress)
    {
        return RacePresentationPlan.EvaluatePreviewPosition(animalId, winnerId, progress);
    }

    public void FinishRace()
    {
        IsRunning = false;
        finishHoldActive = false;
        finishSceneLocked = false;

        NotifyRaceCompleted();

        if (displayController != null)
        {
            displayController.CompleteRacePresentation(activeRound);
        }
    }

    private void NotifyRaceCompleted()
    {
        if (raceCompletionNotified)
        {
            return;
        }

        raceCompletionNotified = true;

        Action completed = RaceCompleted;
        if (completed != null)
        {
            completed();
        }

        if (!raceOverSent && serialService != null)
        {
            raceOverSent = serialService.SendText(
                (activeDemo ? "DEMO_RACE_OVER:seq=" : "RACE_OVER:seq=") +
                activeSequence + ",round=" + activeRound + "\r\n");
        }

    }

    public bool TryFinishWhenWinnerCrosses()
    {
        float finishContact = AnimalCatalog.IsValidId(activeWinner)
            ? Course.ToPosition01(RaceCourseGeometry.GetFinishContactWorldX(activeWinner))
            : 1f;
        if (!IsRunning || finishHoldActive || !AnimalCatalog.IsValidId(activeWinner) ||
            positions[activeWinner - 1] < finishContact - 0.001f / Course.ProgressSpan ||
            (AnimalCatalog.IsValidId(activePartner) && positions[activePartner - 1] <
                Course.ToPosition01(RaceCourseGeometry.GetFinishContactWorldX(activePartner)) - 0.001f / Course.ProgressSpan))
        {
            return false;
        }

        positions[activeWinner - 1] = finishContact;
        if (AnimalCatalog.IsValidId(activePartner))
            positions[activePartner - 1] = Course.ToPosition01(RaceCourseGeometry.GetFinishContactWorldX(activePartner));

        finishHoldActive = true;
        finishHoldStartedAt = PresentationTime;
        finishSceneLocked = true;
        IsRunning = false;
        if(!finishAudioSent && !activeDemo && displayController!=null)
            finishAudioSent=displayController.SendMachineCommand("AUDIO_RACE_OVER:seq="+activeSequence+",round="+activeRound);
        NotifyRaceCompleted();
        return true;
    }

    public bool TryCompleteFinishHold(float elapsedSeconds)
    {
        if (!finishHoldActive || elapsedSeconds < FinishHoldSeconds)
        {
            return false;
        }

        finishHoldActive = false;
        if (displayController != null)
        {
            displayController.CompleteRacePresentation(activeRound);
        }
        return true;
    }

    public void ResetToStart()
    {
        for (int index = 0; index < positions.Length; index++)
        {
            positions[index] = 0f;
            obstaclePoses[index] = new RaceObstaclePose { Foot = new Vector2(RaceCourseGeometry.StartWorldX,
                RaceCourseGeometry.GetLaneFootBaseline(index + 1)),
                BallWorldX = RaceObstacleTimeline.GetInitialBallWorldX(index + 1) };
        }

        activeCourseScene = -1;
        presentation = null;

        activeSequence = uint.MaxValue;
        activeRound = 0;
        activeWinner = 0;
        activePartner = 0;
        Progress01 = 0f;
        IsRunning = false;
        raceOverSent = false;
        raceCompletionNotified = false;
        finishHoldActive = false;
        finishHoldStartedAt = 0f;
        finishSceneLocked = false;
        pausedByOverlay = false;
        activeDemo = false;
    }
}
