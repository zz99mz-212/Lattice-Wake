using Latticewake.Game.Rendering;

namespace Latticewake.Game.Presentation3D;

/// <summary>
/// A fixed-size CPU upload buffer for an exact D4 Safe frame.  This is a
/// presentation cache only: it owns no simulation handle, never returns a
/// writable source frame, and retains at most one negotiated frame.
/// </summary>
public sealed class D4SafeFrameUploadBuffer
{
    private readonly byte[] pixels = GC.AllocateUninitializedArray<byte>(D4SafeRenderContract.RgbaBytes);

    public D4RenderReceipt? SourceReceipt { get; private set; }

    public ulong PresentedRgbaHash { get; private set; }

    public ReadOnlyMemory<byte> Pixels => pixels;

    // The SDL upload P/Invoke needs the fixed backing array.  This member is
    // assembly-only so the byte array cannot become a public writable frame API.
    internal byte[] UploadPixels => pixels;

    /// <summary>
    /// Copies an exact native-owned safe frame.  High contrast is applied only
    /// to this upload copy, leaving both the safe-frame copy and canonical
    /// universe state untouched.
    /// </summary>
    public void CopyFrom(D4SafeRgbaFrame frame, bool highContrast)
    {
        ArgumentNullException.ThrowIfNull(frame);
        Validate(frame);
        frame.Rgba.Span.CopyTo(pixels);
        if (highContrast)
        {
            ApplyHighContrast(pixels);
        }

        SourceReceipt = frame.Receipt;
        PresentedRgbaHash = frame.Receipt.RgbaHash;
    }

    private static void Validate(D4SafeRgbaFrame frame)
    {
        if (frame.Receipt.Width != D4SafeRenderContract.Width ||
            frame.Receipt.Height != D4SafeRenderContract.Height ||
            frame.Receipt.RowStrideBytes != D4SafeRenderContract.RowStrideBytes ||
            frame.Rgba.Length != D4SafeRenderContract.RgbaBytes)
        {
            throw new ArgumentException("Window presentation accepts only the negotiated D4 Safe RGBA frame.", nameof(frame));
        }
    }

    private static void ApplyHighContrast(Span<byte> rgba)
    {
        for (int index = 0; index < rgba.Length; index += 4)
        {
            // Integer luma keeps the transform deterministic across devices.
            int luma = (54 * rgba[index]) + (183 * rgba[index + 1]) + (19 * rgba[index + 2]);
            byte output = luma >= (128 * 256) ? byte.MaxValue : byte.MinValue;
            rgba[index] = output;
            rgba[index + 1] = output;
            rgba[index + 2] = output;
        }
    }
}
