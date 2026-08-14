using System.Diagnostics;
using System.Reflection;
using Latticewake.Game.Interop;
using Latticewake.Game.Rendering;
using Latticewake.Game.Tests.App;
using Latticewake.Game.Tests.Capture;
using Latticewake.Game.Tests.Interop;
using Latticewake.Game.Tests.Presentation.D5;
using Latticewake.Game.Tests.Presentation.D6;
using Latticewake.Game.Tests.Scene3D;
using Latticewake.Game.Tests.Windowing;

namespace Latticewake.Game.Tests;

/// <summary>
/// BCL-only managed consumer regression harness.  It exercises the real
/// native C ABI selected through ARENA_NATIVE_LIBRARY; it never substitutes a
/// managed universe or writes canonical state directly.
/// </summary>
internal static class Program
{
    private const string NativeLibraryVariable = "ARENA_NATIVE_LIBRARY";
    private const int ExpectedQueueCapacity = 64;

    private static int Main()
    {
        try
        {
            RequireNativeLibrary();
            Run("managed ABI lifecycle and restart", LifecycleAndRestart);
            Run("v4 semantic preview lifecycle", V4SemanticPreviewLifecycle);
            Run("v5 live persistence and Scene3D", V5SimulationConsumerContractTests.Run);
            Run("native replay-player managed consumer", ReplayPlayerV1ConsumerContractTests.Run);
            Run("native AtomicStore managed consumer", AtomicStoreV1ConsumerContractTests.Run);
            Run("v6 production bootstrap", V6ProductionBootstrapConsumerContractTests.Run);
            Run("MixedSeven bootstrap ABI layout", MixedSevenBootstrapConsumerContractTests.Run);
            Run("startup profile environment conflict", StartupProfileEnvironmentConflict);
            Run("v7 same-handle D5 campaign boundary", V7D5CampaignConsumerContractTests.Run);
            Run("D5 semantic projection ABI", D5ProjectionV1ConsumerContractTests.Run);
            Run("D5 semantic presentation adapter", D5SemanticPresentationJourneyTests.Run);
            Run("D6 semantic presentation adapter", D6SemanticPresentationJourneyTests.Run);
            Run("native D6 AtomicStore managed consumer", D6AtomicStoreV1ConsumerContractTests.Run);
            Run("rejected fixed tick preserves native protocol sequence", RejectedFixedTickPreservesProtocolSequence);
            Run("cross-session preview rejection", CrossSessionPreviewIsAtomic);
            Run("stale preview rejection", StalePreviewIsAtomic);
            Run("v3 safe render handoff and camera isolation", SafeRenderHandoffIsPresentationOnly);
            Run("v3 safe render cancellation is unpublished", SafeRenderCancellationIsUnpublished);
            Run("SDL Safe-frame window surface", WindowingSurfaceContractTests.Run);
            Run("Scene3D presentation contract", Scene3dPresentationContractTests.Run);
            Run("F12 Scene3D diagnostic capture", Scene3dScreenshotCaptureContractTests.Run);
            Run("windowed SDL player journey", WindowedJourneyContractTests.Run);
            Run("presentation controls preserve canonical snapshot", PresentationControlsAreNonCanonical);
            Run("bounded intent queue", BoundedIntentQueueRejectsOverflow);
            Run("headless D4 diagnostic journey", HeadlessSmokeJourney);
            Run("missing native library failure", MissingNativeLibraryFailsClosed);
            Console.WriteLine("Managed D4 consumer regression harness passed.");
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine($"Managed D4 consumer regression harness failed: {error}");
            return 1;
        }
    }

    private static void LifecycleAndRestart()
    {
        var configuration = Configuration(sessionId: 1001, seed: 1);
        var session = NativeArenaSession.CreateD4(configuration);
        var initial = session.CopySnapshot();
        session.Dispose();

        ExpectThrows<ObjectDisposedException>(() => session.CopySnapshot(), "post-dispose snapshot must reject");

        using var restarted = NativeArenaSession.CreateD4(Configuration(sessionId: 1002, seed: 2));
        var restartSnapshot = restarted.CopySnapshot();
        Expect(restartSnapshot.Tick == initial.Tick, "restarted session must begin at the native initial tick");
        Expect(restartSnapshot.CanonicalHash != 0, "restarted session must return a native canonical hash");
    }

    private static void StartupProfileEnvironmentConflict()
    {
        Assembly gameAssembly = typeof(NativeArenaSession).Assembly;
        Type programType = RequireType(gameAssembly, "Latticewake.Game.Program");
        MethodInfo validator = RequireMember(programType.GetMethod(
            "ValidateContentRootSelection", BindingFlags.Static | BindingFlags.NonPublic),
            "Program.ValidateContentRootSelection");

        string? conflict = (string?)validator.Invoke(null, new object?[]
        {
            "/opt/latticewake/legacy", "/opt/latticewake/mixed-seven",
        });
        Expect(conflict is not null && conflict.Contains("cannot both be set", StringComparison.Ordinal),
            "legacy and MixedSeven roots must fail closed before native startup");
        Expect(validator.Invoke(null, new object?[] { null, "/opt/latticewake/mixed-seven" }) is null,
            "an explicit MixedSeven root without a legacy root must select one profile");
        Expect(validator.Invoke(null, new object?[] { "/opt/latticewake/legacy", null }) is null,
            "an explicit legacy root without a MixedSeven root must select one profile");
    }

    private static void CrossSessionPreviewIsAtomic()
    {
        using var source = NativeArenaSession.CreateD4(Configuration(sessionId: 1101, seed: 3));
        using var target = NativeArenaSession.CreateD4(Configuration(sessionId: 1102, seed: 4));
        var foreignPreview = source.AcquireD4TransitionPreview();
        var before = target.CopySnapshot();

        ExpectThrows<ArgumentException>(() => target.SubmitTransitionAndAdvance(foreignPreview),
            "a preview from another managed session must reject");
        ExpectSameSnapshot(before, target.CopySnapshot(), "cross-session managed rejection");
    }

    private static void V4SemanticPreviewLifecycle()
    {
        using var source = NativeArenaSession.CreateD4(Configuration(sessionId: 1111, seed: 31));
        using var target = NativeArenaSession.CreateD4(Configuration(sessionId: 1112, seed: 32));
        D4SemanticActionPreview foreign = source.AcquireSemanticActionPreview(SemanticActionV4.TargetedQStrike);
        D4Snapshot beforeForeign = target.CopySnapshot();
        ExpectThrows<ArgumentException>(() => target.SubmitSemanticPreviewAndAdvance(foreign),
            "a v4 semantic preview from another managed session must reject before native submission");
        ExpectSameSnapshot(beforeForeign, target.CopySnapshot(), "v4 cross-session managed rejection");

        D4SemanticActionPreview stale = source.AcquireSemanticActionPreview(SemanticActionV4.TargetedQStrike);
        _ = source.SubmitSemanticV4AndAdvance(SemanticActionV4.RoutePulse);
        D4Snapshot beforeStale = source.CopySnapshot();
        try
        {
            _ = source.SubmitSemanticPreviewAndAdvance(stale);
            throw new InvalidOperationException("A stale v4 semantic preview unexpectedly committed.");
        }
        catch (ArenaNativeException error) when (error.Result == ArenaResult.SemanticPreviewStale)
        {
            ExpectSameSnapshot(beforeStale, source.CopySnapshot(), "v4 stale native preview rejection");
        }

        using var seamSession = NativeArenaSession.CreateD4(Configuration(sessionId: 1113, seed: 33));
        _ = seamSession.SubmitFixedTick(1, SemanticActionV4.TraverseObservedEdge);
        D4SemanticActionPreview seam = seamSession.AcquireSemanticActionPreview(SemanticActionV4.TransitionObservedSeam);
        D4Snapshot beforeCancel = seamSession.CopySnapshot();
        seamSession.CancelSemanticSeamPreview(seam);
        ExpectSameSnapshot(beforeCancel, seamSession.CopySnapshot(), "v4 semantic seam cancellation");
        _ = seamSession.SubmitSemanticPreviewAndAdvance(seam);
        Expect(seamSession.CopySnapshot().Tick == beforeCancel.Tick + 1,
            "a cancelled v4 seam preview remains a non-mutating lifecycle check, not a replacement action");
    }

    /// <summary>
    /// The native v4 Bandage preview can be ready while the resulting
    /// Wait+Bandage batch is still illegal: without a combat cause, native
    /// rejects the entire tick and clears its pending commands.  The retry and
    /// following tick must therefore hash exactly like a reference session
    /// that submitted only the successful Waits.
    /// </summary>
    private static void RejectedFixedTickPreservesProtocolSequence()
    {
        D4SessionConfiguration configuration = Configuration(sessionId: 1131, seed: 34);
        using var recovered = NativeArenaSession.CreateD4(configuration);
        using var reference = NativeArenaSession.CreateD4(configuration);

        for (ulong target = 1; target <= 17; target++)
        {
            Expect(recovered.SubmitFixedTick(target).Committed && reference.SubmitFixedTick(target).Committed,
                "setup Wait ticks must commit before the rejected fixed-tick regression");
        }

        D4Snapshot beforeRejection = recovered.CopySnapshot();
        TickReceipt rejected = recovered.SubmitFixedTick(18, SemanticActionV4.CausalBandage);
        Expect(!rejected.Committed && rejected.CommittedTick == beforeRejection.Tick,
            "an uncaused Bandage must reject the full Wait+Bandage native batch");
        ExpectSameSnapshot(beforeRejection, recovered.CopySnapshot(),
            "rejected fixed tick must leave native canonical state unchanged");

        Expect(recovered.SubmitFixedTick(18).Committed && reference.SubmitFixedTick(18).Committed,
            "the exact rejected target must recover with a legal Wait");
        Expect(recovered.SubmitFixedTick(19).Committed && reference.SubmitFixedTick(19).Committed,
            "the next legal tick must commit after fixed-tick recovery");

        ExpectSameSnapshot(reference.CopySnapshot(), recovered.CopySnapshot(),
            "a rejected fixed tick must not consume a managed issuer sequence or alter the canonical hash");
    }

    private static void StalePreviewIsAtomic()
    {
        using var session = NativeArenaSession.CreateD4(Configuration(sessionId: 1201, seed: 5));
        var preview = session.AcquireD4TransitionPreview();
        session.SubmitSemanticAndAdvance(SemanticAction.MovePositiveAxis0);
        var before = session.CopySnapshot();

        try
        {
            session.SubmitTransitionAndAdvance(preview);
            throw new InvalidOperationException("A stale preview unexpectedly committed.");
        }
        catch (ArenaNativeException error) when (error.Result == ArenaResult.D4PreviewStale)
        {
            ExpectSameSnapshot(before, session.CopySnapshot(), "stale native preview rejection");
        }
    }

    private static void PresentationControlsAreNonCanonical()
    {
        Assembly gameAssembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(gameAssembly, "Latticewake.Game.App.GameJourneyController");
        Type intentType = RequireType(gameAssembly, "Latticewake.Game.Input.PlayerIntent");
        ConstructorInfo constructor = RequireMember(controllerType.GetConstructor(
            BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null,
            new[] { typeof(NativeArenaSession) },
            modifiers: null), "GameJourneyController constructor");
        MethodInfo execute = RequireMember(controllerType.GetMethod("Execute", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.Execute");
        MethodInfo describe = RequireMember(controllerType.GetMethod("DescribeCurrentView", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.DescribeCurrentView");

        var session = NativeArenaSession.CreateD4(Configuration(sessionId: 1301, seed: 6));
        using var controller = (IDisposable)constructor.Invoke(new object[] { session });
        Drain((IEnumerable<string>)describe.Invoke(controller, null)!);
        var before = session.CopySnapshot();
        foreach (string name in new[]
                 {
                     "ToggleHighContrast", "ToggleReducedMotion", "ToggleReducedFidelity", "ToggleReducedDeceptionIntensity", "ToggleExpandedCoordinates",
                 })
        {
            object intent = Enum.Parse(intentType, name, ignoreCase: false);
            Drain((IEnumerable<string>)execute.Invoke(controller, new[] { intent })!);
        }

        var after = session.CopySnapshot();
        ExpectSameSnapshot(before, after, "presentation-only control sequence");
        Drain((IEnumerable<string>)describe.Invoke(controller, null)!);
    }

    private static void SafeRenderHandoffIsPresentationOnly()
    {
        using var session = NativeArenaSession.CreateD4(Configuration(sessionId: 1251, seed: 51));
        D4Snapshot before = session.CopySnapshot();
        D4SafeRgbaFrame comfortable = session.RenderD4SafeFrame(D4CameraFrame.Default);

        Expect(comfortable.Rgba.Length == D4SafeRenderContract.RgbaBytes, "safe handoff must copy the fixed RGBA byte count");
        Expect(comfortable.Receipt.Width == D4SafeRenderContract.Width &&
               comfortable.Receipt.Height == D4SafeRenderContract.Height &&
               comfortable.Receipt.RowStrideBytes == D4SafeRenderContract.RowStrideBytes,
            "safe handoff must preserve the negotiated fixed dimensions");
        Expect(comfortable.Receipt.CanonicalHash == before.CanonicalHash,
            "the native receipt must identify the immutable canonical source");
        Expect(comfortable.Camera == D4CameraFrame.Default,
            "safe frame metadata must retain the signed camera selection used for its projection");

        var presentation = new D4RenderPresentation();
        presentation.Present(comfortable);
        Expect(ReferenceEquals(presentation.LatestFrame, comfortable), "presentation must consume the native copy without reconstructing state");

        D4CameraFrame alternate = new(CameraId: 2, CameraRevision: 1, Axis0: 3, Axis1: 1, Axis2: 2,
            Sign0: 1, Sign1: 1, Sign2: 1);
        D4SafeRgbaFrame alternateFrame = session.RenderD4SafeFrame(alternate);
        Expect(alternateFrame.Receipt.ProjectionHash != comfortable.Receipt.ProjectionHash &&
               alternateFrame.Receipt.RgbaHash != comfortable.Receipt.RgbaHash,
            "a valid camera-axis change must alter only the disclosed projection and pixels");
        ExpectSameSnapshot(before, session.CopySnapshot(), "v3 camera render sequence");

        ExpectThrows<ArgumentOutOfRangeException>(() => session.RenderD4SafeFrame(
                new D4CameraFrame(3, 1, 0, 0, 2, 1, 1, 1)),
            "managed camera validation must reject duplicate axes before native render publication");
        ExpectSameSnapshot(before, session.CopySnapshot(), "invalid managed camera rejection");
    }

    private static void SafeRenderCancellationIsUnpublished()
    {
        using var session = NativeArenaSession.CreateD4(Configuration(sessionId: 1252, seed: 52));
        D4Snapshot before = session.CopySnapshot();
        ExpectThrows<OperationCanceledException>(() => session.RenderD4SafeFrame(
                D4CameraFrame.Default, new CancellationToken(canceled: true)),
            "native v3 cancellation must fail before a managed frame is published");
        ExpectSameSnapshot(before, session.CopySnapshot(), "v3 render cancellation");
    }

    private static void BoundedIntentQueueRejectsOverflow()
    {
        Assembly gameAssembly = typeof(NativeArenaSession).Assembly;
        Type queueType = RequireType(gameAssembly, "Latticewake.Game.Input.BoundedIntentQueue");
        Type intentType = RequireType(gameAssembly, "Latticewake.Game.Input.PlayerIntent");
        object queue = RequireMember(Activator.CreateInstance(queueType, nonPublic: true), "BoundedIntentQueue instance");
        MethodInfo enqueue = RequireMember(queueType.GetMethod("TryEnqueue", BindingFlags.Instance | BindingFlags.NonPublic),
            "BoundedIntentQueue.TryEnqueue");
        PropertyInfo count = RequireMember(queueType.GetProperty("Count", BindingFlags.Instance | BindingFlags.NonPublic),
            "BoundedIntentQueue.Count");
        object presentationIntent = Enum.Parse(intentType, "ToggleHighContrast", ignoreCase: false);

        for (int index = 0; index < ExpectedQueueCapacity; index++)
        {
            Expect((bool)enqueue.Invoke(queue, new[] { presentationIntent })!, "queue must accept its declared capacity");
        }

        Expect(!(bool)enqueue.Invoke(queue, new[] { presentationIntent })!, "queue must reject input beyond its declared capacity");
        Expect((int)count.GetValue(queue)! == ExpectedQueueCapacity, "overflow must not alter the bounded queue count");
    }

    private static void HeadlessSmokeJourney()
    {
        ProcessResult result = RunGameProcess(NativeLibraryPath(), "--headless", "d4-smoke");
        Expect(result.ExitCode == 0, $"headless D4 journey exit code was {result.ExitCode}: {result.StandardError}");
        Expect(result.StandardOutput.Contains("Negative control passed: preview cancellation issued no native command", StringComparison.Ordinal),
            "headless journey must retain its cancellation negative control");
        Expect(result.StandardOutput.Contains("D4 smoke journey complete", StringComparison.Ordinal),
            "headless journey must complete through the real native ABI");
    }

    private static void MissingNativeLibraryFailsClosed()
    {
        string missingPath = Path.Combine(Path.GetTempPath(),
            $"latticewake-arena-library-intentionally-missing-{Guid.NewGuid():N}.so");
        ProcessResult result = RunGameProcess(missingPath, "--headless", "d4-smoke");
        Expect(result.ExitCode == 3, $"missing native library must return exit 3, received {result.ExitCode}");
        Expect(result.StandardError.Contains("Native simulation library unavailable", StringComparison.Ordinal),
            "missing native library must report the fail-closed diagnostic");
        Expect(!result.StandardOutput.Contains("D4 smoke journey complete", StringComparison.Ordinal),
            "missing native library must not run a managed fallback journey");
    }

    private static ProcessResult RunGameProcess(string nativeLibrary, params string[] gameArguments)
    {
        string diagnostic = Path.Combine(AppContext.BaseDirectory, "Latticewake.Game.dll");
        Expect(File.Exists(diagnostic), "the project-produced diagnostic assembly must be copied beside the test harness");
        var start = new ProcessStartInfo("dotnet")
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
        };
        start.Environment[NativeLibraryVariable] = nativeLibrary;
        start.ArgumentList.Add(diagnostic);
        foreach (string argument in gameArguments)
        {
            start.ArgumentList.Add(argument);
        }

        using Process process = Process.Start(start) ?? throw new InvalidOperationException("Could not launch the diagnostic process.");
        string stdout = process.StandardOutput.ReadToEnd();
        string stderr = process.StandardError.ReadToEnd();
        process.WaitForExit();
        return new ProcessResult(process.ExitCode, stdout, stderr);
    }

    private static void RequireNativeLibrary()
    {
        string path = NativeLibraryPath();
        Expect(File.Exists(path), $"{NativeLibraryVariable} must name the root-built native shared library");
    }

    private static string NativeLibraryPath() => Environment.GetEnvironmentVariable(NativeLibraryVariable)
        ?? throw new InvalidOperationException($"{NativeLibraryVariable} is required for this real-ABI harness.");

    private static D4SessionConfiguration Configuration(ulong sessionId, ulong seed) => new(sessionId, seed, 1, 1, 1);

    private static Type RequireType(Assembly assembly, string qualifiedName) =>
        assembly.GetType(qualifiedName, throwOnError: false) ?? throw new InvalidOperationException($"Missing {qualifiedName}.");

    private static T RequireMember<T>(T? value, string name) where T : class =>
        value ?? throw new InvalidOperationException($"Missing {name}.");

    private static void Drain(IEnumerable<string> lines)
    {
        foreach (string _ in lines)
        {
        }
    }

    private static void ExpectSameSnapshot(D4Snapshot expected, D4Snapshot actual, string operation)
    {
        Expect(expected.Tick == actual.Tick, $"{operation} changed canonical tick");
        Expect(expected.CanonicalHash == actual.CanonicalHash, $"{operation} changed canonical hash");
    }

    private static void ExpectThrows<T>(Action action, string failure) where T : Exception
    {
        try
        {
            action();
        }
        catch (T)
        {
            return;
        }

        throw new InvalidOperationException(failure);
    }

    private static void Expect(bool condition, string failure)
    {
        if (!condition)
        {
            throw new InvalidOperationException(failure);
        }
    }

    private sealed record ProcessResult(int ExitCode, string StandardOutput, string StandardError);

    private static void Run(string name, Action test)
    {
        test();
        Console.WriteLine($"PASS {name}");
    }
}
