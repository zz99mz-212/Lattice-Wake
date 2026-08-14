using Latticewake.Game.Presentation3D;

namespace Latticewake.Game.Windowing;

/// <summary>
/// Bounded, display-independent lifecycle state for the OS surface.  Kept
/// separate from SDL calls so close and resize behavior can be tested without a
/// desktop session or a substitute simulation.
/// </summary>
public sealed class WindowSurfaceLifecycle
{
    private int drawableWidth;
    private int drawableHeight;

    public WindowSurfaceLifecycle(int initialWidth, int initialHeight)
    {
        Resize(initialWidth, initialHeight);
    }

    public bool IsClosed { get; private set; }

    public D4ViewportLayout Viewport => D4ViewportLayout.Calculate(drawableWidth, drawableHeight);

    public void Resize(int width, int height)
    {
        if (width > 0 && height > 0 && !IsClosed)
        {
            drawableWidth = width;
            drawableHeight = height;
        }
    }

    public bool RequestClose()
    {
        if (IsClosed)
        {
            return false;
        }

        IsClosed = true;
        return true;
    }
}
