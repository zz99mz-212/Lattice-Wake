using Latticewake.Game.Accessibility;
using Latticewake.Game.Presentation3D;
using Latticewake.Game.Scene3D;

namespace Latticewake.Game.Capture;

/// <summary>
/// An owned copy of the exact Scene3D source SDL most recently accepted for
/// presentation. It is diagnostic evidence only, never simulation state.
/// </summary>
internal sealed class Scene3dPresentedFrame
{
    internal const int MaximumRawBytes = 4 * 1024 * 1024;

    internal Scene3dPresentedFrame(
        Scene3dRenderReceipt receipt,
        Scene3dRenderRequest request,
        PresentationSettings settings,
        D4ViewportLayout viewport,
        ulong presentationSerial,
        ReadOnlySpan<byte> rgba)
    {
        receipt.Layout.Validate();
        int requiredBytes = checked((int)receipt.Layout.RequiredRgbaBytes);
        if (requiredBytes is <= 0 or > MaximumRawBytes || rgba.Length != requiredBytes)
        {
            throw new ArgumentOutOfRangeException(nameof(rgba),
                "Diagnostic Scene3D capture accepts exactly one complete RGBA frame of at most 4 MiB.");
        }

        Receipt = receipt;
        Request = request;
        Settings = settings;
        Viewport = viewport;
        PresentationSerial = presentationSerial;
        Rgba = rgba.ToArray();
    }

    internal Scene3dRenderReceipt Receipt { get; }

    internal Scene3dRenderRequest Request { get; }

    internal PresentationSettings Settings { get; }

    internal D4ViewportLayout Viewport { get; }

    internal ulong PresentationSerial { get; }

    internal byte[] Rgba { get; }

    internal Scene3dPresentedFrame Copy() => new(Receipt, Request, Settings, Viewport, PresentationSerial, Rgba);
}
