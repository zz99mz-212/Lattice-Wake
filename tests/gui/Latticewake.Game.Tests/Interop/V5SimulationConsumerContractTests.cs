using Latticewake.Game.Interop;
using Latticewake.Game.Scene3D;

namespace Latticewake.Game.Tests.Interop;

/// <summary>
/// Real-v5 ABI consumer checks. These exercise the configured native library;
/// they do not synthesize artifacts, snapshots, or Scene3D pixels in C#.
/// Root owns registration in the shared harness while the native bridge is
/// integrated into its selected shared library target.
/// </summary>
public static class V5SimulationConsumerContractTests
{
    public static void Run()
    {
        ResumableExportAndReplacementRestoreThePublicIssuerSequence();
        RejectedReplacementLeavesTheNativeSnapshotUntouched();
        LiveScene3dReceiptPixelsAndAtomicFailures();
    }

    private static void ResumableExportAndReplacementRestoreThePublicIssuerSequence()
    {
        D4SessionConfiguration configuration = Configuration(sessionId: 5101, seed: 0x5101);
        using var source = NativeArenaSession.CreateD4(configuration);
        using var target = NativeArenaSession.CreateD4(configuration);

        TickReceipt first = source.SubmitFixedTick(1);
        Expect(first.Committed, "source setup tick must commit before persistence export");
        D4Snapshot exportedSnapshot = source.CopySnapshot();
        byte[] artifact = source.ExportResumableSave();
        Expect(artifact.Length is > 0 and <= 8 * 1024 * 1024 + 256,
            "native resumable export must remain within its v5 bounded artifact budget");
        ExpectSameSnapshot(exportedSnapshot, source.CopySnapshot(),
            "export must not mutate the native simulation");

        PersistenceRestoreReceipt restored = target.ReplaceFromResumableSave(artifact);
        D4Snapshot importedSnapshot = target.CopySnapshot();
        Expect(restored.Tick == exportedSnapshot.Tick && restored.CanonicalHash == exportedSnapshot.CanonicalHash,
            "the copied restore receipt must name the imported native snapshot");
        Expect(restored.NextPublicIssuerSequence == 2,
            "the live v5 receipt must disclose the next legal public issuer sequence after restore");
        ExpectSameSnapshot(exportedSnapshot, importedSnapshot,
            "a successful v5 replacement must atomically publish the authoritative imported snapshot");

        TickReceipt continued = target.SubmitFixedTick(2);
        Expect(continued.Committed,
            "managed submission after v5 replacement must use the native-issued next public issuer sequence");
    }

    private static void RejectedReplacementLeavesTheNativeSnapshotUntouched()
    {
        using var session = NativeArenaSession.CreateD4(Configuration(sessionId: 5102, seed: 0x5102));
        D4Snapshot before = session.CopySnapshot();
        byte[] malformed = new byte[] { 0x4c, 0x57, 0x00, 0x00 };
        try
        {
            _ = session.ReplaceFromResumableSave(malformed);
            throw new InvalidOperationException("Malformed v5 artifact unexpectedly replaced simulation state.");
        }
        catch (ArenaNativeException error) when (error.Result == ArenaResult.PersistenceRejected)
        {
            ExpectSameSnapshot(before, session.CopySnapshot(),
                "a rejected v5 replacement must preserve native canonical state atomically");
        }
    }

    private static void LiveScene3dReceiptPixelsAndAtomicFailures()
    {
        using var session = NativeArenaSession.CreateD4(Configuration(sessionId: 5103, seed: 0x5103));
        D4Snapshot before = session.CopySnapshot();
        Expect(session.TryGetScene3dDeviceLimits(out Scene3dDeviceLimits limits),
            "the live v5 Scene3D bridge must advertise a native presentation envelope");
        limits.Validate();
        Expect(limits.SupportsCpuFallback && !limits.SupportsSpirv,
            "the current live Scene3D bridge must disclose the valid CPU route without claiming SPIR-V dispatch");

        var upload = new Scene3dFrameUploadBuffer();
        var request = new Scene3dRenderRequest(640, 360, Scene3dDetailPreference.Performance, 0,
            Scene3dCameraState.ComfortDefault, CancellationRequested: false);
        Scene3dRenderReceipt first = session.RenderScene3d(request, upload);
        Expect(first.Layout.Width == 640 && first.Layout.Height == 360 &&
               first.Layout.RequiredRgbaBytes == 921_600 && upload.Pixels.Length == 921_600,
            "a live 640x360 request must publish the complete native RGBA receipt and pixels");
        Expect(first.CanonicalHash == before.CanonicalHash && first.SimulationTick == before.Tick &&
               first.IsCpuFallback && !first.SpirvDispatched,
            "a live Scene3D receipt must identify its immutable native source and CPU fallback path");
        int initialCapacity = upload.PixelCapacity;
        ulong firstHash = upload.PresentedRgbaHash;
        byte firstPixel = upload.Pixels.Span[0];

        Scene3dRenderReceipt repeated = session.RenderScene3d(request, upload);
        Expect(upload.PixelCapacity == initialCapacity && upload.Pixels.Length == repeated.Layout.RequiredRgbaBytes &&
               upload.PresentedRgbaHash == repeated.RgbaHash,
            "repeated live Scene3D frames must reuse the negotiated managed upload capacity");

        ExpectThrows<OperationCanceledException>(() => session.RenderScene3d(
            request, upload, new CancellationToken(canceled: true)),
            "a cancelled live Scene3D request must fail before publication");
        Expect(upload.PresentedRgbaHash == repeated.RgbaHash && upload.Pixels.Span[0] == firstPixel,
            "cancellation must retain the last committed Scene3D frame atomically");

        Scene3dRenderRequest unsafeCamera = request with
        {
            Camera = request.Camera with { FieldOfViewDegrees = 45 },
        };
        ExpectThrows<ArgumentOutOfRangeException>(() => session.RenderScene3d(unsafeCamera, upload),
            "an unsafe camera request must be rejected before Scene3D publication");
        Scene3dRenderRequest unsupportedAccessibility = request with
        {
            AccessibilityFlags = limits.SupportedAccessibilityFlags | 0x8000_0000U,
        };
        ExpectThrows<ArgumentOutOfRangeException>(() => session.RenderScene3d(unsupportedAccessibility, upload),
            "an unnegotiated accessibility request must be rejected before Scene3D publication");
        Expect(upload.PresentedRgbaHash == repeated.RgbaHash && upload.Pixels.Span[0] == firstPixel &&
               firstHash != 0,
            "an invalid request must retain the last committed Scene3D frame atomically");
        ExpectSameSnapshot(before, session.CopySnapshot(),
            "live Scene3D requests, cancellation, and invalid camera rejection must not mutate canonical state");
    }

    private static D4SessionConfiguration Configuration(ulong sessionId, ulong seed) => new(
        sessionId, seed, RulesetGeneration: 1, ContentCompatibilityGeneration: 1, TickPipelineVersion: 1);

    private static void ExpectSameSnapshot(D4Snapshot expected, D4Snapshot actual, string message)
    {
        if (expected.Tick != actual.Tick || expected.CanonicalHash != actual.CanonicalHash)
        {
            throw new InvalidOperationException(message);
        }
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
