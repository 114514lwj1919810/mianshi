public sealed class LinkedPresentationClock
{
    private float previous, offset;
    private bool initialized, wasPaused;

    public float Sample(float now, bool paused)
    {
        if (!initialized) { initialized = true; previous = now; }
        if (wasPaused && now > previous) offset += now - previous;
        previous = now;
        wasPaused = paused;
        return now - offset;
    }
}
