using Latticewake.Game.Presentation3D;

namespace Latticewake.Game.Windowing;

/// <summary>
/// One SDL touch-device coordinate paired with its stable touch and finger
/// identities. SDL supplies coordinates normalized to the OS surface; this
/// type deliberately has no simulation or window handle.
/// </summary>
public readonly record struct WindowTouchSample(long TouchId, long FingerId, float X, float Y);

/// <summary>
/// Bounded, presentation-only recognizer for SDL finger events. It converts
/// SDL's normalized surface coordinates into the active letterboxed viewport
/// before recognizing a completed gesture. It never creates player commands:
/// callers may only route the resulting semantic gesture through the existing
/// window action boundary.
/// </summary>
public sealed class WindowTouchGestureRecognizer
{
    private const int MaximumActiveTouches = 8;
    private const float MinimumSwipeDistance = 0.12F;
    private const float MaximumTapDistance = 0.04F;
    private readonly Dictionary<TouchIdentity, TouchTrack> activeTouches = new();

    /// <summary>Begins a new touch only when it starts inside the active content viewport.</summary>
    public bool TryBegin(WindowTouchSample sample, D4ViewportLayout viewport)
    {
        var identity = new TouchIdentity(sample.TouchId, sample.FingerId);
        if (activeTouches.ContainsKey(identity) || activeTouches.Count >= MaximumActiveTouches ||
            !TryNormalizeToViewport(sample, viewport, out TouchPoint point))
        {
            return false;
        }

        activeTouches.Add(identity, new TouchTrack(point));
        return true;
    }

    /// <summary>
    /// Updates a tracked finger. Leaving the content viewport cancels that
    /// finger: letterbox/pillarbox space cannot manufacture a gameplay action.
    /// </summary>
    public bool TryUpdate(WindowTouchSample sample, D4ViewportLayout viewport)
    {
        var identity = new TouchIdentity(sample.TouchId, sample.FingerId);
        if (!activeTouches.ContainsKey(identity))
        {
            return false;
        }

        if (!TryNormalizeToViewport(sample, viewport, out TouchPoint point))
        {
            activeTouches.Remove(identity);
            return false;
        }

        TouchTrack track = activeTouches[identity];
        track.Current = point;
        activeTouches[identity] = track;
        return true;
    }

    /// <summary>
    /// Finishes a tracked finger and produces at most one bounded semantic
    /// gesture. Invalid completion coordinates cancel the finger without an
    /// action; unknown fingers are inert.
    /// </summary>
    public bool TryComplete(WindowTouchSample sample, D4ViewportLayout viewport, out WindowTouchGesture gesture)
    {
        gesture = default;
        var identity = new TouchIdentity(sample.TouchId, sample.FingerId);
        if (!activeTouches.Remove(identity, out TouchTrack track) ||
            !TryNormalizeToViewport(sample, viewport, out TouchPoint completion))
        {
            return false;
        }

        float deltaX = completion.X - track.Start.X;
        float deltaY = completion.Y - track.Start.Y;
        float absoluteX = MathF.Abs(deltaX);
        float absoluteY = MathF.Abs(deltaY);
        if (MathF.Max(absoluteX, absoluteY) >= MinimumSwipeDistance)
        {
            gesture = absoluteX >= absoluteY
                ? deltaX < 0.0F ? WindowTouchGesture.SwipeLeft : WindowTouchGesture.SwipeRight
                : deltaY < 0.0F ? WindowTouchGesture.SwipeUp : WindowTouchGesture.SwipeDown;
            return true;
        }

        if (MathF.Max(absoluteX, absoluteY) > MaximumTapDistance)
        {
            return false;
        }

        // The two explicit tap regions keep Q and D reachable without hidden
        // gesture vocabulary. Their boundary is in content coordinates, so it
        // remains stable across resize, high-DPI, and letterboxing.
        gesture = track.Start.X < 0.5F
            ? WindowTouchGesture.PrimaryTap
            : WindowTouchGesture.SecondaryTap;
        return true;
    }

    /// <summary>Cancels one physical finger without producing an action.</summary>
    public bool Cancel(long touchId, long fingerId) => activeTouches.Remove(new TouchIdentity(touchId, fingerId));

    /// <summary>Cancels all physical fingers on close/dispose or an input lifecycle reset.</summary>
    public void CancelAll() => activeTouches.Clear();

    /// <summary>Visible for bounded-input diagnostics; no simulation state is represented here.</summary>
    public int ActiveTouchCount => activeTouches.Count;

    private static bool TryNormalizeToViewport(WindowTouchSample sample, D4ViewportLayout viewport, out TouchPoint point)
    {
        point = default;
        D4ViewportRectangle destination = viewport.Destination;
        if (!float.IsFinite(sample.X) || !float.IsFinite(sample.Y) || sample.X < 0.0F || sample.X > 1.0F ||
            sample.Y < 0.0F || sample.Y > 1.0F || viewport.DrawableWidth <= 0 || viewport.DrawableHeight <= 0 ||
            destination.IsEmpty)
        {
            return false;
        }

        double pixelX = sample.X * viewport.DrawableWidth;
        double pixelY = sample.Y * viewport.DrawableHeight;
        double right = destination.X + destination.Width;
        double bottom = destination.Y + destination.Height;
        if (pixelX < destination.X || pixelX > right || pixelY < destination.Y || pixelY > bottom)
        {
            return false;
        }

        float normalizedX = (float)((pixelX - destination.X) / destination.Width);
        float normalizedY = (float)((pixelY - destination.Y) / destination.Height);
        if (!float.IsFinite(normalizedX) || !float.IsFinite(normalizedY))
        {
            return false;
        }

        point = new TouchPoint(Math.Clamp(normalizedX, 0.0F, 1.0F), Math.Clamp(normalizedY, 0.0F, 1.0F));
        return true;
    }

    private readonly record struct TouchIdentity(long TouchId, long FingerId);

    private readonly record struct TouchPoint(float X, float Y);

    private struct TouchTrack
    {
        internal TouchTrack(TouchPoint start)
        {
            Start = start;
            Current = start;
        }

        internal TouchPoint Start;
        internal TouchPoint Current;
    }
}
