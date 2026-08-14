using Latticewake.Game.Scene3D;
using System.Reflection;

namespace Latticewake.Game.Tests.Scene3D;

/// <summary>
/// Isolated managed consumer checks.  Root may register <see cref="Run"/> in
/// the existing BCL harness when the Scene3D bridge is introduced; these tests
/// neither create a synthetic simulation nor claim a live v5 ABI.
/// </summary>
public static class Scene3dPresentationContractTests
{
    public static void Run()
    {
        ManagedV5LayoutsMatchTheFrozenHeader();
        ComfortCameraRejectsUnsafeValues();
        DeviceNegotiatedRequestsDoNotAssumeSafeFrameDimensions();
        ArbitraryRowStrideIsAccountedForBeforeNativeSubmission();
        UploadBufferReusesCapacityAndPublishesOnlyCompleteCopies();
    }

    private static void ManagedV5LayoutsMatchTheFrozenHeader()
    {
        Assembly assembly = typeof(Scene3dFrameUploadBuffer).Assembly;
        Type layout = assembly.GetType("Latticewake.Game.Interop.AbiV5Layout", throwOnError: true)!;
        MethodInfo verify = layout.GetMethod("VerifyManagedLayout", BindingFlags.Static | BindingFlags.NonPublic)!;
        verify.Invoke(null, null);
    }

    private static void ComfortCameraRejectsUnsafeValues()
    {
        Scene3dCameraState.ComfortDefault.Validate();
        Scene3dCameraState unsafeCamera = Scene3dCameraState.ComfortDefault with { FieldOfViewDegrees = 45 };
        ExpectThrows<ArgumentOutOfRangeException>(unsafeCamera.Validate,
            "managed camera validation must reject an unsafe field of view before ABI submission");
    }

    private static void DeviceNegotiatedRequestsDoNotAssumeSafeFrameDimensions()
    {
        var limits = new Scene3dDeviceLimits(
            MinimumWidth: 320,
            MinimumHeight: 180,
            MaximumWidth: 3840,
            MaximumHeight: 2160,
            MaximumRgbaBytes: 33_177_600,
            SupportedDetailMask: (1U << (int)Scene3dDetailPreference.Full) |
                                 (1U << (int)Scene3dDetailPreference.Balanced) |
                                 (1U << (int)Scene3dDetailPreference.Performance) |
                                 (1U << (int)Scene3dDetailPreference.Accessibility),
            SupportedCameraMask: 0b11U,
            SupportedAccessibilityFlags: uint.MaxValue,
            MaximumFramesInFlight: 3,
            SupportsSpirv: false);
        var request = new Scene3dRenderRequest(2560, 1440, Scene3dDetailPreference.Full, 0,
            Scene3dCameraState.ComfortDefault, CancellationRequested: false);
        request.Validate(limits);

        Expect(request.RequestedWidth != 320 && request.RequestedHeight != 180,
            "Scene3D capability negotiation must not inherit the fixed v3 Safe-frame dimensions");
        Expect(!limits.SupportsSpirv,
            "a CPU-only device remains a valid Scene3D request path rather than failing the full game");
    }

    private static void UploadBufferReusesCapacityAndPublishesOnlyCompleteCopies()
    {
        var layout = new Scene3dFrameLayout(640, 360, 2560, 921_600);
        var receipt = new Scene3dRenderReceipt(7, 8, 9, 10, 11, layout,
            Scene3dDetailPreference.Performance, 0, 1, 2, 3, 4,
            ReducedFidelity: true, SpirvDispatched: false);
        var upload = new Scene3dFrameUploadBuffer();
        upload.EnsureCapacity(layout);
        byte[] nativePixels = GC.AllocateUninitializedArray<byte>(checked((int)layout.RequiredRgbaBytes));
        nativePixels[0] = 17;
        upload.CopyCommittedFrame(nativePixels, receipt);
        Expect(upload.Pixels.Length == nativePixels.Length && upload.Pixels.Span[0] == 17 &&
               upload.PresentedRgbaHash == receipt.RgbaHash,
            "a complete native receipt must publish the exact copied frame");

        long allocationsBefore = GC.GetAllocatedBytesForCurrentThread();
        for (int index = 0; index < 32; index++)
        {
            upload.CopyCommittedFrame(nativePixels, receipt);
        }

        Expect(GC.GetAllocatedBytesForCurrentThread() == allocationsBefore,
            "steady-state Scene3D publication must reuse the negotiated managed storage");
        ExpectThrows<ArgumentException>(() => upload.CopyCommittedFrame(nativePixels.AsSpan(1), receipt),
            "a partial native copy must not replace the committed frame");
        Expect(upload.Pixels.Span[0] == 17 && upload.PresentedRgbaHash == receipt.RgbaHash,
            "a rejected partial copy must preserve the previously committed presentation atomically");
    }

    private static void ArbitraryRowStrideIsAccountedForBeforeNativeSubmission()
    {
        var limits = new Scene3dDeviceLimits(
            MinimumWidth: 320,
            MinimumHeight: 180,
            MaximumWidth: 1024,
            MaximumHeight: 1024,
            MaximumRgbaBytes: 4_194_304,
            SupportedDetailMask: 1U << (int)Scene3dDetailPreference.Balanced,
            SupportedCameraMask: 0b11U,
            SupportedAccessibilityFlags: 1U,
            MaximumFramesInFlight: 1,
            SupportsSpirv: false);
        var request = new Scene3dRenderRequest(640, 360, Scene3dDetailPreference.Balanced, 0,
            Scene3dCameraState.ComfortDefault, CancellationRequested: false, RequestedRowStrideBytes: 3072);
        request.Validate(limits);
        Expect(request.EffectiveRequestedRowStrideBytes == 3072,
            "Scene3D must preserve an arbitrary caller-negotiated upload stride");

        var tooShort = request with { RequestedRowStrideBytes = 2559 };
        ExpectThrows<ArgumentOutOfRangeException>(() => tooShort.Validate(limits),
            "a short arbitrary stride must fail before native output publication");

        var unsupportedAccessibility = request with { AccessibilityFlags = 2 };
        ExpectThrows<ArgumentOutOfRangeException>(() => unsupportedAccessibility.Validate(limits),
            "an unnegotiated accessibility flag must fail before native output publication");
    }

    private static void Expect(bool condition, string message)
    {
        if (!condition)
        {
            throw new InvalidOperationException(message);
        }
    }

    private static void ExpectThrows<T>(Action action, string message) where T : Exception
    {
        try
        {
            action();
        }
        catch (T)
        {
            return;
        }

        throw new InvalidOperationException(message);
    }
}
