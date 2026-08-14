namespace Latticewake.Game.Rendering;

/// <summary>
/// Headless presentation sink for the current safe frame. It has no simulation
/// handle and therefore cannot mutate canonical universe state. A future window
/// can consume <see cref="LatestFrame"/> without acquiring another authority.
/// </summary>
public sealed class D4RenderPresentation
{
    private readonly object gate = new();

    public D4SafeRgbaFrame? LatestFrame { get; private set; }

    public void Present(D4SafeRgbaFrame frame)
    {
        ArgumentNullException.ThrowIfNull(frame);
        if (frame.Receipt.Width != D4SafeRenderContract.Width ||
            frame.Receipt.Height != D4SafeRenderContract.Height ||
            frame.Receipt.RowStrideBytes != D4SafeRenderContract.RowStrideBytes ||
            frame.Rgba.Length != D4SafeRenderContract.RgbaBytes)
        {
            throw new ArgumentException("Only an exact negotiated D4 Safe frame may be presented.", nameof(frame));
        }

        lock (gate)
        {
            LatestFrame = frame;
        }
    }
}
