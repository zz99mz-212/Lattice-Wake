using Latticewake.Game.Rendering;

namespace Latticewake.Game.Presentation3D;

/// <summary>One letterboxed destination rectangle in drawable-pixel coordinates.</summary>
public readonly record struct D4ViewportRectangle(int X, int Y, int Width, int Height)
{
    public bool IsEmpty => Width == 0 || Height == 0;
}

/// <summary>
/// Pure viewport policy for the negotiated D4 Safe frame.  It is deliberately
/// independent of a window, renderer, or simulation session so resize behavior
/// remains deterministic and testable without a display device.
/// </summary>
public readonly record struct D4ViewportLayout(
    int DrawableWidth,
    int DrawableHeight,
    D4ViewportRectangle Destination,
    int IntegerScale,
    bool IsDownscaled)
{
    public static D4ViewportLayout Calculate(int drawableWidth, int drawableHeight)
    {
        if (drawableWidth < 0)
        {
            throw new ArgumentOutOfRangeException(nameof(drawableWidth));
        }

        if (drawableHeight < 0)
        {
            throw new ArgumentOutOfRangeException(nameof(drawableHeight));
        }

        if (drawableWidth == 0 || drawableHeight == 0)
        {
            return new D4ViewportLayout(drawableWidth, drawableHeight, default, 0, IsDownscaled: true);
        }

        int integerScale = Math.Min(drawableWidth / D4SafeRenderContract.Width,
            drawableHeight / D4SafeRenderContract.Height);
        if (integerScale >= 1)
        {
            int width = checked(D4SafeRenderContract.Width * integerScale);
            int height = checked(D4SafeRenderContract.Height * integerScale);
            return new D4ViewportLayout(drawableWidth, drawableHeight,
                new D4ViewportRectangle((drawableWidth - width) / 2, (drawableHeight - height) / 2, width, height),
                integerScale, IsDownscaled: false);
        }

        // A minimized or very small window must still preserve the 16:9 aspect
        // ratio.  This is a readable fallback, not a second-resolution render.
        double scale = Math.Min(
            (double)drawableWidth / D4SafeRenderContract.Width,
            (double)drawableHeight / D4SafeRenderContract.Height);
        int downscaledWidth = Math.Max(1, (int)Math.Floor(D4SafeRenderContract.Width * scale));
        int downscaledHeight = Math.Max(1, (int)Math.Floor(D4SafeRenderContract.Height * scale));
        return new D4ViewportLayout(drawableWidth, drawableHeight,
            new D4ViewportRectangle((drawableWidth - downscaledWidth) / 2,
                (drawableHeight - downscaledHeight) / 2, downscaledWidth, downscaledHeight),
            IntegerScale: 0, IsDownscaled: true);
    }
}
