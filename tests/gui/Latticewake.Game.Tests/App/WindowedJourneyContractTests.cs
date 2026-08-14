using System.Diagnostics;
using System.Reflection;
using Latticewake.Game.Interop;
using Latticewake.Game.Presentation.D5;
using Latticewake.Game.Presentation.D6;
using Latticewake.Game.Rendering;
using Latticewake.Game.Windowing;

namespace Latticewake.Game.Tests.App;

/// <summary>
/// Narrow player-journey checks for the managed SDL orchestration.  These use
/// the native library selected by ARENA_NATIVE_LIBRARY; no managed universe or
/// static frame substitute is introduced.
/// </summary>
public static class WindowedJourneyContractTests
{
    private const string NativeLibraryVariable = "ARENA_NATIVE_LIBRARY";

    public static void Run()
    {
        FixedClockCommitsCadenceIndependentNativeWaits();
        FixedClockCapsCatchUpWithoutSkippingNativeTicks();
        FixedClockRetainsRejectedTargetUntilNativeCommit();
        TargetedWindowInputsJoinOneNativeBatchPerTick();
        RejectedFixedTickRecoversThroughTheManagedClock();
        RepeatedInvalidBandagesRemainBoundedWithoutTickDrift();
        PresentationFramesRemainNonCanonical();
        CancelledPresentationRequestRemainsUnpublished();
        Scene3dRequestUsesPresentationPreferencesOnly();
        AccessibilityWindowActionsRemainPresentationOnly();
        UnsupportedWindowActionsFailClosed();
        ReturnVowIsReachableThroughPlayerControls();
        CompletedD4CutoverIsReachableThroughDistinctOrdinaryInput();
        AutoCloseArgumentsAreBounded();
        NativeArtifactDiagnosticJourneyPreservesBoundaries();
        MissingSdlFallsBackToNativeConsoleJourney();
        RunX11AutoCloseJourneyWhenDisplayIsAvailable();
        RunX11D5SemanticJourneyWhenPrerequisitesAreAvailable();
    }

    /// <summary>
    /// Each render cadence reaches the same 60 native ticks by draining the
    /// bounded catch-up backlog. The only idle command is the real ABI-v4 Wait.
    /// </summary>
    private static void FixedClockCommitsCadenceIndependentNativeWaits()
    {
        // Keep the full native configuration identical: the session id is a
        // canonical command-envelope field, so changing it would measure a
        // different universe rather than presentation cadence.
        ClockTrace sixteen = DriveNativeClock(1410, Enumerable.Repeat(16L, 62).Append(8L).ToArray());
        ClockTrace thirtyThree = DriveNativeClock(1410, Enumerable.Repeat(33L, 30).Append(10L).ToArray());
        ClockTrace oneHundred = DriveNativeClock(1410, new[] { 100L, 100L, 100L, 100L, 100L, 100L, 100L, 100L, 100L, 100L });

        Expect(sixteen.CommittedTick == 60 && thirtyThree.CommittedTick == 60 && oneHundred.CommittedTick == 60,
            "one second at 16/33/100 ms cadence must commit the same 60 native Wait ticks after bounded draining");
        Expect(sixteen.CanonicalHash == thirtyThree.CanonicalHash && sixteen.CanonicalHash == oneHundred.CanonicalHash,
            "presentation cadence must not change the canonical hash trace of native Wait ticks");
    }

    private static void FixedClockCapsCatchUpWithoutSkippingNativeTicks()
    {
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type manualClock = RequireType(assembly, "Latticewake.Game.App.ManualMonotonicClock");
        Type fixedClock = RequireType(assembly, "Latticewake.Game.App.FixedSimulationClock");
        object source = Activator.CreateInstance(manualClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { 60_000L }, culture: null)!;
        object scheduler = Activator.CreateInstance(fixedClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new[] { source, 0UL, 4U }, culture: null)!;
        MethodInfo advanceMilliseconds = RequireMember(manualClock.GetMethod("AdvanceMilliseconds",
            BindingFlags.Instance | BindingFlags.NonPublic), "ManualMonotonicClock.AdvanceMilliseconds");
        MethodInfo collect = RequireMember(fixedClock.GetMethod("CollectDueTicks", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.CollectDueTicks");
        MethodInfo setPaused = RequireMember(fixedClock.GetMethod("SetPaused", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.SetPaused");

        advanceMilliseconds.Invoke(source, new object[] { 1_000L });
        object capped = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(capped, "ScheduledTickCount") == 4 && ReadUlong(capped, "DeferredTickCount") == 56,
            "a delayed frame must cap catch-up and retain its contiguous native work");

        setPaused.Invoke(scheduler, new object[] { true });
        advanceMilliseconds.Invoke(source, new object[] { 5_000L });
        object whilePaused = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(whilePaused, "ScheduledTickCount") == 0,
            "paused wall-clock time must schedule no tick");
        setPaused.Invoke(scheduler, new object[] { false });
        advanceMilliseconds.Invoke(source, new object[] { 100L });
        object resumed = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(resumed, "ScheduledTickCount") == 4 && ReadUlong(resumed, "DeferredTickCount") == 2,
            "resume must begin a fresh cadence instead of catching up paused time");
    }

    private static void FixedClockRetainsRejectedTargetUntilNativeCommit()
    {
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type manualClock = RequireType(assembly, "Latticewake.Game.App.ManualMonotonicClock");
        Type fixedClock = RequireType(assembly, "Latticewake.Game.App.FixedSimulationClock");
        object source = Activator.CreateInstance(manualClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { 60_000L }, culture: null)!;
        object scheduler = Activator.CreateInstance(fixedClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new[] { source, 17UL, 4U }, culture: null)!;
        MethodInfo advanceMilliseconds = RequireMember(manualClock.GetMethod("AdvanceMilliseconds",
            BindingFlags.Instance | BindingFlags.NonPublic), "ManualMonotonicClock.AdvanceMilliseconds");
        MethodInfo collect = RequireMember(fixedClock.GetMethod("CollectDueTicks", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.CollectDueTicks");
        MethodInfo acknowledge = RequireMember(fixedClock.GetMethod("AcknowledgeCommittedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.AcknowledgeCommittedTick");

        advanceMilliseconds.Invoke(source, new object[] { 17L });
        object due = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(due, "FirstTargetTick") == 18 && ReadUlong(due, "ScheduledTickCount") == 1,
            "the first due tick after native tick 17 must target 18");
        object retained = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(retained, "FirstTargetTick") == 18 && ReadUlong(retained, "ScheduledTickCount") == 1,
            "collecting without a committed receipt must retain the original target rather than drift to 19");

        acknowledge.Invoke(scheduler, new object[] { 18UL });
        object afterCommit = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(afterCommit, "FirstTargetTick") == 19 && ReadUlong(afterCommit, "ScheduledTickCount") == 0,
            "only the matching committed receipt may advance the fixed-clock target");
    }

    private static void TargetedWindowInputsJoinOneNativeBatchPerTick()
    {
        using var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1411, 10, 1, 1, 1));
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
        using var controller = (IDisposable)Activator.CreateInstance(controllerType, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { session }, culture: null)!;
        Type playerIntent = RequireType(assembly, "Latticewake.Game.Input.PlayerIntent");
        object moveRight = Enum.Parse(playerIntent, "MovePositiveAxis0", ignoreCase: false);
        MethodInfo enqueue = RequireMember(controllerType.GetMethod("TryEnqueueAtTargetTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.TryEnqueueAtTargetTick");
        MethodInfo submit = RequireMember(controllerType.GetMethod("SubmitFixedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.SubmitFixedTick");
        D4Snapshot before = session.CopySnapshot();
        object?[] arguments = { moveRight, 1UL, null };
        Expect((bool)enqueue.Invoke(controller, arguments)!, "a window action must retain its positive target tick");
        Expect((bool)enqueue.Invoke(controller, new object?[] { moveRight, 1UL, null })!,
            "a second same-tick action must remain bounded until the batch boundary");
        object submission = submit.Invoke(controller, new object[] { 1UL })!;
        IEnumerable<string> lines = ReadMessages(submission);
        Expect(lines.Any(line => line.Contains("one native command batch", StringComparison.Ordinal)),
            "additional same-tick input must be visibly rejected rather than silently retargeted");
        D4Snapshot after = session.CopySnapshot();
        Expect(after.Tick == before.Tick + 1 && after.CanonicalHash != before.CanonicalHash,
            "one targeted action must join the native Wait batch and commit exactly one tick");
    }

    /// <summary>
    /// Native v4 accepts the Bandage preview at tick 17, then atomically
    /// rejects the whole Wait+Bandage batch because no combat cause exists.
    /// The actual managed clock must retain target 18, the session must roll
    /// back its provisional issuer sequence, and one later required Wait must
    /// continue at target 19. This is deliberately a real ABI journey rather
    /// than a managed simulation substitute.
    /// </summary>
    private static void RejectedFixedTickRecoversThroughTheManagedClock()
    {
        D4SessionConfiguration configuration = new(1412, 11, 1, 1, 1);
        using var session = NativeArenaSession.CreateD4(configuration);
        using var reference = NativeArenaSession.CreateD4(configuration);
        for (ulong target = 1; target <= 17; target++)
        {
            Expect(session.SubmitFixedTick(target).Committed && reference.SubmitFixedTick(target).Committed,
                "setup Wait ticks must commit before the invalid Bandage regression");
        }

        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
        Type playerIntent = RequireType(assembly, "Latticewake.Game.Input.PlayerIntent");
        Type manualClock = RequireType(assembly, "Latticewake.Game.App.ManualMonotonicClock");
        Type fixedClock = RequireType(assembly, "Latticewake.Game.App.FixedSimulationClock");
        using var controller = (IDisposable)Activator.CreateInstance(controllerType, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { session }, culture: null)!;
        object source = Activator.CreateInstance(manualClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { 60_000L }, culture: null)!;
        object scheduler = Activator.CreateInstance(fixedClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new[] { source, 17UL, 4U }, culture: null)!;
        MethodInfo enqueue = RequireMember(controllerType.GetMethod("TryEnqueueAtTargetTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.TryEnqueueAtTargetTick");
        MethodInfo submit = RequireMember(controllerType.GetMethod("SubmitFixedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.SubmitFixedTick");
        MethodInfo advanceMilliseconds = RequireMember(manualClock.GetMethod("AdvanceMilliseconds",
            BindingFlags.Instance | BindingFlags.NonPublic), "ManualMonotonicClock.AdvanceMilliseconds");
        MethodInfo collect = RequireMember(fixedClock.GetMethod("CollectDueTicks", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.CollectDueTicks");
        MethodInfo acknowledge = RequireMember(fixedClock.GetMethod("AcknowledgeCommittedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.AcknowledgeCommittedTick");
        object bandage = Enum.Parse(playerIntent, "UseCausalBandage", ignoreCase: false);

        D4Snapshot beforeRejection = session.CopySnapshot();
        ulong issuerBeforeRejection = ReadPrivateUlong(session, "_nextIssuerSequence");
        advanceMilliseconds.Invoke(source, new object[] { 17L });
        object due = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(due, "FirstTargetTick") == 18 && ReadUlong(due, "ScheduledTickCount") == 1 &&
               ReadUlong(due, "DeferredTickCount") == 0,
            "the fixed clock must schedule only target 18 for the rejected-action recovery journey");
        Expect((bool)enqueue.Invoke(controller, new object?[] { bandage, 18UL, null })!,
            "the invalid optional Bandage must be admitted to its bounded presentation queue");
        object rejected = submit.Invoke(controller, new object[] { 18UL })!;
        Expect(!ReadBool(rejected, "Committed") && ReadUlong(rejected, "ObservedTick") == 17,
            "the invalid Bandage batch must expose its noncommitted native receipt at tick 17");
        Expect(ReadMessages(rejected).Any(line => line.Contains("scheduler retains target 18", StringComparison.Ordinal)),
            "the player-visible error must disclose that the rejected batch retains its original target");
        ExpectSameSnapshot(beforeRejection, session.CopySnapshot(),
            "the rejected fixed batch must leave native canonical state unchanged");
        Expect(ReadPrivateUlong(session, "_nextIssuerSequence") == issuerBeforeRejection,
            "a rejected whole batch must not strand the managed issuer sequence ahead of native authority");

        object retained = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(retained, "FirstTargetTick") == 18 && ReadUlong(retained, "ScheduledTickCount") == 1 &&
               ReadUlong(retained, "DeferredTickCount") == 0,
            "a rejected receipt must retain precisely one retryable target without a busy-loop backlog");
        object recovered = submit.Invoke(controller, new object[] { 18UL })!;
        Expect(ReadBool(recovered, "Committed") && ReadUlong(recovered, "ObservedTick") == 18,
            "the required Wait retry must commit target 18 after the rejected Bandage batch");
        Expect(ReadPrivateUlong(session, "_nextIssuerSequence") == issuerBeforeRejection + 1,
            "the legal Wait retry must consume exactly its committed issuer sequence");
        acknowledge.Invoke(scheduler, new object[] { 18UL });

        object noBusyLoop = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(noBusyLoop, "FirstTargetTick") == 19 && ReadUlong(noBusyLoop, "ScheduledTickCount") == 0,
            "acknowledging the recovered receipt must not manufacture another idle tick");
        advanceMilliseconds.Invoke(source, new object[] { 17L });
        object continuationDue = collect.Invoke(scheduler, null)!;
        Expect(ReadUlong(continuationDue, "FirstTargetTick") == 19 && ReadUlong(continuationDue, "ScheduledTickCount") == 1,
            "the next wall-clock cadence must continue at target 19");
        object continued = submit.Invoke(controller, new object[] { 19UL })!;
        Expect(ReadBool(continued, "Committed") && ReadUlong(continued, "ObservedTick") == 19,
            "a later legal Wait must continue after rejected-command recovery");
        acknowledge.Invoke(scheduler, new object[] { 19UL });

        Expect(reference.SubmitFixedTick(18).Committed && reference.SubmitFixedTick(19).Committed,
            "the reference route must reach the same two legal Wait ticks");
        ExpectSameSnapshot(reference.CopySnapshot(), session.CopySnapshot(),
            "recovery must preserve canonical native authority and the exact issuer-derived continuation hash");
    }

    private static void RepeatedInvalidBandagesRemainBoundedWithoutTickDrift()
    {
        using var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1413, 12, 1, 1, 1));
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
        Type playerIntent = RequireType(assembly, "Latticewake.Game.Input.PlayerIntent");
        using var controller = (IDisposable)Activator.CreateInstance(controllerType, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { session }, culture: null)!;
        MethodInfo enqueue = RequireMember(controllerType.GetMethod("TryEnqueueAtTargetTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.TryEnqueueAtTargetTick");
        MethodInfo submit = RequireMember(controllerType.GetMethod("SubmitFixedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.SubmitFixedTick");
        object bandage = Enum.Parse(playerIntent, "UseCausalBandage", ignoreCase: false);

        for (ulong target = 1; target <= 3; target++)
        {
            Expect((bool)enqueue.Invoke(controller, new object?[] { bandage, target, null })!,
                "each bounded invalid Bandage input must queue at its explicit target");
            object rejected = submit.Invoke(controller, new object[] { target })!;
            Expect(!ReadBool(rejected, "Committed") && ReadUlong(rejected, "ObservedTick") == target - 1,
                "each invalid optional action must reject atomically at the prior canonical tick");
            object recovered = submit.Invoke(controller, new object[] { target })!;
            Expect(ReadBool(recovered, "Committed") && ReadUlong(recovered, "ObservedTick") == target,
                "each recovery must retry the same target exactly once with Wait");
        }

        Expect(session.CopySnapshot().Tick == 3,
            "three rejected optional actions plus their bounded Wait retries must commit exactly three native ticks without drift");
    }

    /// <summary>
    /// The player-facing route transports only opaque bytes between an explicit
    /// slot and native contracts. AtomicStore retains and cold-recovers the
    /// prior save generation; replay executes only in the isolated native player.
    /// </summary>
    private static void NativeArtifactDiagnosticJourneyPreservesBoundaries()
    {
        string directory = Path.Combine(Path.GetTempPath(), "latticewake-artifact-journey-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        try
        {
            Assembly assembly = typeof(NativeArenaSession).Assembly;
            Type targetType = RequireType(assembly, "Latticewake.Game.App.ArtifactFileTarget");
            Type fileJourneyType = RequireType(assembly, "Latticewake.Game.App.NativeArtifactFileJourney");
            MethodInfo createTarget = RequireMember(fileJourneyType.GetMethod("CreateTarget",
                BindingFlags.Static | BindingFlags.NonPublic), "NativeArtifactFileJourney.CreateTarget");
            object saveTarget = createTarget.Invoke(null, new object[] { directory, "slot.lwrs" })!;
            object replayTarget = createTarget.Invoke(null, new object[] { directory, "match.lwrp" })!;
            Expect(targetType.IsInstanceOfType(saveTarget), "artifact target must remain an opaque bounded path token");

            Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
            ConstructorInfo constructor = RequireMember(controllerType.GetConstructor(BindingFlags.Instance | BindingFlags.NonPublic,
                binder: null, new[] { typeof(NativeArenaSession) }, modifiers: null), "GameJourneyController constructor");
            MethodInfo exportSave = RequireMember(controllerType.GetMethod("ExportResumableArtifact", BindingFlags.Instance | BindingFlags.NonPublic),
                "GameJourneyController.ExportResumableArtifact");
            MethodInfo loadSave = RequireMember(controllerType.GetMethod("LoadResumableArtifact", BindingFlags.Instance | BindingFlags.NonPublic),
                "GameJourneyController.LoadResumableArtifact");
            MethodInfo exportReplay = RequireMember(controllerType.GetMethod("ExportReplayArtifact", BindingFlags.Instance | BindingFlags.NonPublic),
                "GameJourneyController.ExportReplayArtifact");

            using var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1414, 13, 1, 1, 1));
            using var controller = (IDisposable)constructor.Invoke(new object[] { session });
            D4Snapshot firstSavedSnapshot = session.CopySnapshot();
            string[] firstExport = ReadLines(exportSave.Invoke(controller, new[] { saveTarget }));
            Expect(firstExport.Any(line => line.Contains("Native durable save committed transaction", StringComparison.Ordinal)),
                "the Linux save journey must surface the native AtomicStore transaction");
            string savePath = Path.Combine(directory, "slot.lwrs.store", "current.lwrs");
            byte[] firstArtifact = File.ReadAllBytes(savePath);
            Expect(firstArtifact.Length is > 0 and <= (8 * 1024 * 1024) + 256,
                "durable save export must remain within the native bounded artifact envelope");

            Expect(session.SubmitFixedTick(1).Committed, "setup tick must commit before the second save");
            D4Snapshot savedSnapshot = session.CopySnapshot();
            _ = ReadLines(exportSave.Invoke(controller, new[] { saveTarget }));
            Expect(File.ReadAllBytes(Path.Combine(directory, "slot.lwrs.store", "previous.lwrs")).SequenceEqual(firstArtifact),
                "a replacement export must retain the prior verified AtomicStore generation");

            // A resumable checkpoint restores canonical base state, not an
            // invented command transcript. Export the replay while its native
            // history is still live; post-restore playback/export is not
            // implied by this checkpoint journey.
            D4Snapshot beforeReplay = session.CopySnapshot();
            string[] replay = ReadLines(exportReplay.Invoke(controller, new[] { replayTarget }));
            Expect(File.Exists(Path.Combine(directory, "match.lwrp")), "native replay export must write only to its explicit file");
            Expect(replay.Any(line => line.Contains("Native replay playback reached terminal hash", StringComparison.Ordinal)),
                "managed replay export must execute the bounded native player and surface its terminal receipt");
            ExpectSameSnapshot(beforeReplay, session.CopySnapshot(), "replay export must remain noncanonical");

            Expect(session.SubmitFixedTick(2).Committed, "continuation setup tick must commit");
            string[] restored = ReadLines(loadSave.Invoke(controller, new[] { saveTarget }));
            Expect(restored.Any(line => line.Contains("Native resumable restore receipt", StringComparison.Ordinal)),
                "a successful load must surface the native v5 restore receipt");
            ExpectSameSnapshot(savedSnapshot, session.CopySnapshot(),
                "save/load journey must restore the native exported snapshot exactly");
            Expect(session.SubmitFixedTick(2).Committed,
                "a restored journey must continue with the native-issued public sequence");

            File.WriteAllBytes(savePath, new byte[] { 0x4c, 0x57, 0x00, 0x00 });
            string[] recovered = ReadLines(loadSave.Invoke(controller, new[] { saveTarget }));
            Expect(recovered.Any(line => line.Contains("RestoredPrevious", StringComparison.Ordinal)),
                "a corrupt current generation must surface native cold recovery of the verified prior generation");
            ExpectSameSnapshot(firstSavedSnapshot, session.CopySnapshot(),
                "native AtomicStore recovery must restore the exact prior canonical save");

            ExpectThrows<TargetInvocationException>(() => createTarget.Invoke(null, new object[] { directory, "../escape.lwrs" }),
                "nested artifact names must reject before any diagnostic file operation");
        }
        finally
        {
            Directory.Delete(directory, recursive: true);
        }
    }

    private static ClockTrace DriveNativeClock(ulong sessionId, IReadOnlyList<long> cadenceMilliseconds)
    {
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type manualClock = RequireType(assembly, "Latticewake.Game.App.ManualMonotonicClock");
        Type fixedClock = RequireType(assembly, "Latticewake.Game.App.FixedSimulationClock");
        object source = Activator.CreateInstance(manualClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { 60_000L }, culture: null)!;
        object scheduler = Activator.CreateInstance(fixedClock, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new[] { source, 0UL, 4U }, culture: null)!;
        MethodInfo advanceMilliseconds = RequireMember(manualClock.GetMethod("AdvanceMilliseconds",
            BindingFlags.Instance | BindingFlags.NonPublic), "ManualMonotonicClock.AdvanceMilliseconds");
        MethodInfo collect = RequireMember(fixedClock.GetMethod("CollectDueTicks", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.CollectDueTicks");
        MethodInfo acknowledge = RequireMember(fixedClock.GetMethod("AcknowledgeCommittedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "FixedSimulationClock.AcknowledgeCommittedTick");
        using var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(sessionId, 9, 1, 1, 1));
        foreach (long cadence in cadenceMilliseconds)
        {
            advanceMilliseconds.Invoke(source, new object[] { cadence });
            object batch = collect.Invoke(scheduler, null)!;
            SubmitScheduledWaits(session, scheduler, acknowledge, batch);
        }

        while (session.CopySnapshot().Tick < 60)
        {
            SubmitScheduledWaits(session, scheduler, acknowledge, collect.Invoke(scheduler, null)!);
        }

        D4Snapshot snapshot = session.CopySnapshot();
        return new ClockTrace(snapshot.Tick, snapshot.CanonicalHash);
    }

    private static void SubmitScheduledWaits(NativeArenaSession session, object scheduler, MethodInfo acknowledge, object schedule)
    {
        ulong first = ReadUlong(schedule, "FirstTargetTick");
        ulong count = ReadUlong(schedule, "ScheduledTickCount");
        for (ulong offset = 0; offset < count; offset++)
        {
            TickReceipt receipt = session.SubmitFixedTick(checked(first + offset));
            Expect(receipt.Committed, "cadence parity setup must commit every native Wait receipt");
            acknowledge.Invoke(scheduler, new object[] { receipt.CommittedTick });
        }
    }

    private static ulong ReadUlong(object value, string property) => (ulong)(value.GetType().GetProperty(property,
        BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic)!.GetValue(value) ?? throw new InvalidOperationException($"Missing {property}."));

    private static bool ReadBool(object value, string property) => (bool)(value.GetType().GetProperty(property,
        BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic)!.GetValue(value) ?? throw new InvalidOperationException($"Missing {property}."));

    private static ulong ReadPrivateUlong(object value, string field) => (ulong)(value.GetType().GetField(field,
        BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(value) ?? throw new InvalidOperationException($"Missing {field}."));

    private static IEnumerable<string> ReadMessages(object submission) =>
        (IEnumerable<string>)(submission.GetType().GetProperty("Messages", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic)!.GetValue(submission)
            ?? throw new InvalidOperationException("Missing fixed-tick submission messages."));

    private static void PresentationFramesRemainNonCanonical()
    {
        using var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1401, 7, 1, 1, 1));
        D4Snapshot before = session.CopySnapshot();
        for (int index = 0; index < 4; index++)
        {
            D4SafeRgbaFrame frame = session.RenderD4SafeFrame(D4CameraFrame.Default);
            Expect(frame.Receipt.CanonicalHash == before.CanonicalHash,
                "every v3 Safe-frame receipt must retain the unchanged canonical hash");
        }

        D4Snapshot after = session.CopySnapshot();
        Expect(before.Tick == after.Tick && before.CanonicalHash == after.CanonicalHash,
            "repeated presentation-only Safe frames must not advance or mutate simulation");
    }

    private static void CancelledPresentationRequestRemainsUnpublished()
    {
        using var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1403, 7, 1, 1, 1));
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
        using var controller = (IDisposable)Activator.CreateInstance(controllerType, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { session }, culture: null)!;
        MethodInfo render = RequireMember(controllerType.GetMethod("RenderSafeFrame", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.RenderSafeFrame");
        D4Snapshot before = session.CopySnapshot();

        try
        {
            _ = render.Invoke(controller, new object[] { D4CameraFrame.Default, new CancellationToken(canceled: true) });
            throw new InvalidOperationException("a cancelled App presentation request unexpectedly published a frame");
        }
        catch (TargetInvocationException error) when (error.InnerException is OperationCanceledException)
        {
            // The native cancellation reached the App consumer boundary; no
            // managed substitute frame was created.
        }
        ExpectSameSnapshot(before, session.CopySnapshot(),
            "a cancelled presentation request must leave native canonical state and its hash unchanged");
    }

    private static void Scene3dRequestUsesPresentationPreferencesOnly()
    {
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type windowJourney = RequireType(assembly, "Latticewake.Game.App.WindowedGameJourney");
        Type settingsType = RequireType(assembly, "Latticewake.Game.Accessibility.PresentationSettings");
        MethodInfo create = RequireMember(windowJourney.GetMethod("CreateScene3dRequest",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.CreateScene3dRequest");
        object settings = Activator.CreateInstance(settingsType, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic,
            binder: null, new object[] { true, false, true, false, true }, culture: null)!;
        object request = create.Invoke(null, new[] { settings })!;

        Expect(ReadUnsigned(request, "RequestedWidth") == 1280 && ReadUnsigned(request, "RequestedHeight") == 720,
            "the v5 Scene3D window request must use the bounded 1280x720 consumer envelope");
        Expect(request.GetType().GetProperty("DetailPreference")!.GetValue(request)?.ToString() == "Performance",
            "reduced-fidelity preference must select the native Scene3D performance request without changing simulation");
        Expect((uint)(request.GetType().GetProperty("AccessibilityFlags")!.GetValue(request) ?? 0U) == 1U,
            "high contrast must become only the negotiated Scene3D accessibility flag");
        Expect(request.GetType().GetProperty("Camera")!.GetValue(request) is not null,
            "Scene3D requests must retain the native comfort camera contract");
    }

    private static void AccessibilityWindowActionsRemainPresentationOnly()
    {
        Assembly gameAssembly = typeof(NativeArenaSession).Assembly;
        Type windowJourney = RequireType(gameAssembly, "Latticewake.Game.App.WindowedGameJourney");
        Type playerAction = RequireType(gameAssembly, "Latticewake.Game.Windowing.WindowPlayerAction");
        MethodInfo translate = RequireMember(windowJourney.GetMethod("TryTranslatePresentationAction",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.TryTranslatePresentationAction");

        foreach ((string actionName, string intentName) in new[]
                 {
                     ("ToggleHighContrast", "ToggleHighContrast"),
                     ("ToggleReducedMotion", "ToggleReducedMotion"),
                     ("ToggleReducedFidelity", "ToggleReducedFidelity"),
                     ("ToggleReducedDeceptionIntensity", "ToggleReducedDeceptionIntensity"),
                 })
        {
            object action = Enum.Parse(playerAction, actionName, ignoreCase: false);
            object?[] parameters = { action, null };
            Expect((bool)translate.Invoke(null, parameters)!, $"{actionName} must use the presentation-only route");
            Expect(parameters[1]?.ToString() == intentName,
                $"{actionName} must retain its exact accessibility meaning without a gameplay substitute");
        }

        object gameplay = Enum.Parse(playerAction, "AbilityQ", ignoreCase: false);
        object?[] gameplayParameters = { gameplay, null };
        Expect(!(bool)translate.Invoke(null, gameplayParameters)!,
            "gameplay actions must not enter the presentation-only accessibility route");

        var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1402, 7, 1, 1, 1));
        D4Snapshot before = session.CopySnapshot();
        Type controllerType = RequireType(gameAssembly, "Latticewake.Game.App.GameJourneyController");
        using var controller = (IDisposable)Activator.CreateInstance(controllerType, BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, new object[] { session }, culture: null)!;
        MethodInfo execute = RequireMember(controllerType.GetMethod("Execute", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.Execute");
        Type playerIntent = RequireType(gameAssembly, "Latticewake.Game.Input.PlayerIntent");
        foreach (string intentName in new[] { "ToggleHighContrast", "ToggleReducedMotion", "ToggleReducedFidelity", "ToggleReducedDeceptionIntensity" })
        {
            _ = execute.Invoke(controller, new[] { Enum.Parse(playerIntent, intentName, ignoreCase: false) });
        }
        D4Snapshot after = session.CopySnapshot();
        Expect(before.Tick == after.Tick && before.CanonicalHash == after.CanonicalHash,
            "SDL accessibility toggles must not advance or mutate canonical simulation");
    }

    private static void UnsupportedWindowActionsFailClosed()
    {
        Assembly gameAssembly = typeof(NativeArenaSession).Assembly;
        Type windowJourney = RequireType(gameAssembly, "Latticewake.Game.App.WindowedGameJourney");
        Type playerAction = RequireType(gameAssembly, "Latticewake.Game.Windowing.WindowPlayerAction");
        Type playerIntent = RequireType(gameAssembly, "Latticewake.Game.Input.PlayerIntent");
        MethodInfo translate = RequireMember(windowJourney.GetMethod("TryTranslate",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.TryTranslate");

        foreach (string actionName in new[] { "AbilityE", "AbilityR", "ConsumableF" })
        {
            object action = Enum.Parse(playerAction, actionName, ignoreCase: false);
            object?[] parameters = { action, null, null };
            bool accepted = (bool)translate.Invoke(null, parameters)!;
            Expect(!accepted, $"{actionName} must reject until its versioned executor is available");
            Expect(parameters[2] is string message && message.Contains("no simulation command was sent", StringComparison.Ordinal),
                $"{actionName} must provide a visible fail-closed reason");
        }

        foreach ((string actionName, string intentName) in new[]
                 {
                     ("MoveLeft", "MoveNegativeAxis0"), ("MoveRight", "MovePositiveAxis0"),
                     ("AbilityW", "UseRoutePulse"), ("ConsumableD", "UseCausalBandage"),
                 })
        {
            object action = Enum.Parse(playerAction, actionName, ignoreCase: false);
            object?[] parameters = { action, null, null };
            Expect((bool)translate.Invoke(null, parameters)!, $"{actionName} must map to its executable v4 semantic action");
            Expect(parameters[1]?.ToString() == intentName && parameters[2] is null,
                $"{actionName} must not fabricate a replacement semantic action");
        }

        // Keep the reflection test honest about the translation's output type.
        Expect(playerIntent.IsEnum, "window actions must translate only to the bounded PlayerIntent type");
    }

    private static void ReturnVowIsReachableThroughPlayerControls()
    {
        using var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1415, 14, 1, 1, 1));
        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
        Type intentType = RequireType(assembly, "Latticewake.Game.Input.PlayerIntent");
        using var controller = (IDisposable)Activator.CreateInstance(controllerType,
            BindingFlags.Instance | BindingFlags.NonPublic, binder: null, new object[] { session }, culture: null)!;
        MethodInfo enqueue = RequireMember(controllerType.GetMethod("TryEnqueueAtTargetTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.TryEnqueueAtTargetTick");
        MethodInfo submit = RequireMember(controllerType.GetMethod("SubmitFixedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.SubmitFixedTick");

        ulong bootstrapTick = session.CopySnapshot().Tick;
        void Commit(ulong journeyTick, string? intentName = null)
        {
            ulong targetTick = checked(bootstrapTick + journeyTick);
            if (intentName is not null)
            {
                object intent = Enum.Parse(intentType, intentName, ignoreCase: false);
                Expect((bool)enqueue.Invoke(controller, new object?[] { intent, targetTick, null })!,
                    $"{intentName} must queue for its exact native target tick");
            }
            object submission = submit.Invoke(controller, new object[] { targetTick })!;
            string[] materialized = ReadMessages(submission).ToArray();
            Expect(ReadBool(submission, "Committed") && ReadUlong(submission, "ObservedTick") == targetTick,
                $"target {targetTick} must commit atomically during the Return Vow journey");
            Expect(!materialized.Any(message => message.Contains("was rejected", StringComparison.OrdinalIgnoreCase) ||
                                                message.StartsWith("Error:", StringComparison.OrdinalIgnoreCase)),
                $"target {targetTick} must remain executable during the Return Vow journey: {string.Join(" | ", materialized)}");
        }

        Commit(1, "MovePositiveAxis0");
        Commit(2, "CommitTransitionPreview");
        Commit(3);
        Commit(4, "CommitTransitionPreview");
        Commit(5);
        Commit(6, "MoveNegativeAxis0");

        D4Snapshot completed = session.CopySnapshot();
        Expect(completed.Tick == 6, "the outward seam, inverse seam, and return walk must commit exactly six ticks");
        Expect(completed.PlayerAxes.SequenceEqual(new long[] { 0, 0, 0, 0 }),
            $"ordinary player controls must finish the Return Vow at the D5 ingress coordinate; axes=({string.Join(",", completed.PlayerAxes)})");
    }

    /// <summary>
    /// C is a separate, remappable player action for the native D4-to-D5
    /// boundary. It is never an alias for Enter's D4 seam commit and it cannot
    /// become a scheduled D4 semantic command. The optional positive case uses
    /// the installed native production factory when root validation supplies
    /// its content receipt; no managed completion state is fabricated.
    /// </summary>
    private static void CompletedD4CutoverIsReachableThroughDistinctOrdinaryInput()
    {
        var bindings = new WindowInputBindings();
        Expect(bindings.TryMap(WindowKey.C, out WindowPlayerAction mapped) &&
               mapped == WindowPlayerAction.ActivateD5Campaign,
            "C must remain a distinct default ordinary-input action for D5 campaign entry");
        Expect(bindings.TryMap(WindowKey.Enter, out WindowPlayerAction seam) &&
               seam == WindowPlayerAction.CommitPortalPreview,
            "Enter must retain its existing D4 seam commit rather than becoming D5 entry");
        Expect(bindings.TryRebind(WindowGamepadButton.Start, WindowPlayerAction.ActivateD5Campaign) &&
               bindings.TryMap(WindowGamepadButton.Start, out WindowPlayerAction remapped) &&
               remapped == WindowPlayerAction.ActivateD5Campaign,
            "controller adapters must be able to opt into the same bounded D5 entry action without changing native authority");

        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
        Type intentType = RequireType(assembly, "Latticewake.Game.Input.PlayerIntent");
        Type windowJourneyType = RequireType(assembly, "Latticewake.Game.App.WindowedGameJourney");
        MethodInfo execute = RequireMember(controllerType.GetMethod("Execute", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.Execute");
        MethodInfo enqueue = RequireMember(controllerType.GetMethod("TryEnqueueAtTargetTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.TryEnqueueAtTargetTick");
        MethodInfo submit = RequireMember(controllerType.GetMethod("SubmitFixedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.SubmitFixedTick");
        MethodInfo immediateTranslate = RequireMember(windowJourneyType.GetMethod("TryTranslateImmediateNativeAction",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.TryTranslateImmediateNativeAction");
        object activate = Enum.Parse(intentType, "ActivateD5Campaign", ignoreCase: false);
        object action = WindowPlayerAction.ActivateD5Campaign;
        object?[] translation = { action, null };
        Expect((bool)immediateTranslate.Invoke(null, translation)!,
            "the ordinary D5 entry action must use the controller's immediate native-boundary route");
        Expect(translation[1]?.ToString() == "ActivateD5Campaign",
            "the D5 entry action must retain its exact bounded PlayerIntent meaning");
        MethodInfo d5Translate = RequireMember(windowJourneyType.GetMethod("TryTranslateD5Action",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.TryTranslateD5Action");
        MethodInfo d6Translate = RequireMember(windowJourneyType.GetMethod("TryTranslateD6Action",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.TryTranslateD6Action");
        MethodInfo d4Loop = RequireMember(windowJourneyType.GetMethod("IsD4FrameLoopActive",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.IsD4FrameLoopActive");
        Expect((bool)d4Loop.Invoke(null, new object[] { false })! && !(bool)d4Loop.Invoke(null, new object[] { true })!,
            "the window loop must disable all D4 fixed-tick and D4 render work immediately after D5 activation");
        foreach ((WindowPlayerAction actionValue, string intentName) in new[]
                 {
                     (WindowPlayerAction.MoveLeft, "SelectFirstD5Route"),
                     (WindowPlayerAction.MoveRight, "SelectSecondD5Route"),
                     (WindowPlayerAction.AbilityQ, "TraverseD5RouteStep"),
                     (WindowPlayerAction.AcquirePortalPreview, "AcquireD5SeamPreview"),
                     (WindowPlayerAction.CommitPortalPreview, "CommitD5SeamPreview"),
                     (WindowPlayerAction.CancelPortalPreview, "CancelD5SeamPreview"),
                     (WindowPlayerAction.AbilityW, "SettleD5Transit"),
                 })
        {
            object?[] d5Parameters = { actionValue, null, null };
            Expect((bool)d5Translate.Invoke(null, d5Parameters)! && d5Parameters[1]?.ToString() == intentName && d5Parameters[2] is null,
                $"{actionValue} must retain its explicit D5 native-preview/intent meaning after cutover");
        }
        object?[] unsupportedD5 = { WindowPlayerAction.AbilityE, null, null };
        Expect(!(bool)d5Translate.Invoke(null, unsupportedD5)! && unsupportedD5[2] is string d5Error &&
               d5Error.Contains("No simulation command was sent", StringComparison.Ordinal),
            "unsupported D5 actions must fail closed without a D4 substitute");
        object?[] quitD5 = { WindowPlayerAction.Quit, null, null };
        Expect((bool)d5Translate.Invoke(null, quitD5)! && quitD5[1]?.ToString() == "Quit",
            "quit must remain responsive in D5 presentation mode");

        using (var incomplete = NativeArenaSession.CreateD4(new D4SessionConfiguration(1416, 15, 1, 1, 1)))
        using (var incompleteController = (IDisposable)Activator.CreateInstance(controllerType,
                   BindingFlags.Instance | BindingFlags.NonPublic, binder: null, new object[] { incomplete }, culture: null)!)
        {
            D4Snapshot beforeEarly = incomplete.CopySnapshot();
            object togglePause = Enum.Parse(intentType, "TogglePause", ignoreCase: false);
            _ = execute.Invoke(incompleteController, new[] { togglePause });
            string[] paused = ((IEnumerable<string>)execute.Invoke(incompleteController, new[] { activate })!).ToArray();
            Expect(paused.Any(line => line.Contains("Paused", StringComparison.Ordinal) &&
                                      line.Contains("not requested", StringComparison.Ordinal)),
                "paused D5 entry must reject before inspecting or invoking the native cutover boundary");
            ExpectSameSnapshot(beforeEarly, incomplete.CopySnapshot(),
                "a paused D5 entry action must not mutate the D4 authority");
            _ = execute.Invoke(incompleteController, new[] { togglePause });
            string[] early = ((IEnumerable<string>)execute.Invoke(incompleteController, new[] { activate })!).ToArray();
            Expect(early.Any(line => line.Contains("Native D4-to-D5 cutover receipt: status CompletionRequired", StringComparison.Ordinal) &&
                                     line.Contains("committed False", StringComparison.Ordinal)) &&
                   early.Any(line => line.Contains("rejected by the native same-handle boundary", StringComparison.Ordinal)),
                "early D5 entry must surface the authoritative native completion-required receipt");
            ExpectSameSnapshot(beforeEarly, incomplete.CopySnapshot(),
                "an early D5 entry action must not mutate the incomplete D4 authority");
            Expect(!(bool)enqueue.Invoke(incompleteController, new object?[] { activate, 1UL, null })!,
                "a stale/scheduled D5 entry action must reject instead of joining a D4 fixed-tick batch");
            ExpectSameSnapshot(beforeEarly, incomplete.CopySnapshot(),
                "a rejected scheduled D5 entry action must not advance or mutate D4 authority");
        }

        string? contentRoot = Environment.GetEnvironmentVariable("LATTICEWAKE_CONTENT_ROOT");
        if (string.IsNullOrWhiteSpace(contentRoot))
        {
            Console.WriteLine("SKIP managed D5 ordinary-input cutover: LATTICEWAKE_CONTENT_ROOT is unavailable.");
            return;
        }

        using var session = NativeArenaSession.CreateProductionD4(new D4ProductionBootstrapConfiguration(
            contentRoot, new D4SessionConfiguration(1417, 16, 1, 1, 1)));
        Func<NativeArenaSession> compatibleFactory = () => NativeArenaSession.CreateProductionD4(
            new D4ProductionBootstrapConfiguration(contentRoot, new D4SessionConfiguration(1417, 16, 1, 1, 1)));
        ConstructorInfo durableConstructor = RequireMember(controllerType.GetConstructor(
            BindingFlags.Instance | BindingFlags.NonPublic, binder: null,
            new[] { typeof(NativeArenaSession), typeof(Func<NativeArenaSession>),
                RequireType(assembly, "Latticewake.Game.App.ArtifactFileTarget") }, modifiers: null),
            "GameJourneyController durable-session constructor");
        using var controller = (IDisposable)durableConstructor.Invoke(new object?[] { session, compatibleFactory, null });

        ulong bootstrapTick = session.CopySnapshot().Tick;
        void Commit(ulong journeyTick, string? intentName = null)
        {
            ulong targetTick = checked(bootstrapTick + journeyTick);
            if (intentName is not null)
            {
                object intent = Enum.Parse(intentType, intentName, ignoreCase: false);
                Expect((bool)enqueue.Invoke(controller, new object?[] { intent, targetTick, null })!,
                    $"{intentName} must retain its exact native target during the D5 entry journey");
            }

            object submission = submit.Invoke(controller, new object[] { targetTick })!;
            Expect(ReadBool(submission, "Committed") && ReadUlong(submission, "ObservedTick") == targetTick,
                $"D4 target {targetTick} must commit before the native D5 boundary");
        }

        Commit(1, "MovePositiveAxis0");
        Commit(2, "CommitTransitionPreview");
        Commit(3);
        Commit(4, "CommitTransitionPreview");
        Commit(5);
        Commit(6, "MoveNegativeAxis0");
        Commit(7, "UseRoutePulse");
        Commit(8, "UseRoutePulse");
        Commit(9);

        D5CampaignSnapshotV7 ready = session.CopyD5CampaignSnapshot();
        Expect(!ready.D5Active && ready.D4CompletionDigest == 0,
            "the inactive D5 observation must not expose or fabricate managed completion readiness");
        string[] cutover = ((IEnumerable<string>)execute.Invoke(controller, new[] { activate })!).ToArray();
        Expect(cutover.Any(line => line.Contains("Native D4-to-D5 cutover receipt: status CutOver", StringComparison.Ordinal) &&
                                   line.Contains("D5 canonical head", StringComparison.Ordinal)),
            "the completed ordinary-input action must disclose the exact native cutover receipt");
        Expect(cutover.Any(line => line.Contains("D5 campaign disclosure: active True", StringComparison.Ordinal)) &&
               cutover.Any(line => line.StartsWith("D5 route ", StringComparison.Ordinal)),
            "a committed native cutover must immediately consume the immutable D5 snapshot and route previews");

        string[] ExecuteWindowD5(WindowPlayerAction windowAction)
        {
            object?[] parameters = { windowAction, null, null };
            Expect((bool)d5Translate.Invoke(null, parameters)!, $"{windowAction} must translate through the actual D5 window action boundary");
            return ((IEnumerable<string>)execute.Invoke(controller, new[] { parameters[1]! })!).ToArray();
        }

        // Both disclosed alternatives remain reachable. Verify the second
        // route's ordinary-input mapping without committing it, then choose
        // the first for this deterministic journey: native route selection is
        // intentionally immutable once committed.
        object?[] secondRouteTranslation = { WindowPlayerAction.MoveRight, null, null };
        Expect((bool)d5Translate.Invoke(null, secondRouteTranslation)! &&
               secondRouteTranslation[1]?.ToString() == "SelectSecondD5Route",
            "Right must expose the second native-disclosed D5 route through the window action boundary");
        D5CampaignSnapshotV7 beforePausedD5 = session.CopyD5CampaignSnapshot();
        object pauseInD5 = Enum.Parse(intentType, "TogglePause", ignoreCase: false);
        _ = execute.Invoke(controller, new[] { pauseInD5 });
        Expect(ExecuteWindowD5(WindowPlayerAction.MoveLeft).Any(line => line.Contains("Paused", StringComparison.Ordinal)),
            "paused D5 input must reject before a native preview or intent request");
        D5CampaignSnapshotV7 afterPausedD5 = session.CopyD5CampaignSnapshot();
        Expect(afterPausedD5.Tick == beforePausedD5.Tick &&
               afterPausedD5.CanonicalHead == beforePausedD5.CanonicalHead &&
               afterPausedD5.CampaignHash == beforePausedD5.CampaignHash &&
               afterPausedD5.SelectedRouteId == beforePausedD5.SelectedRouteId,
            "paused D5 input must preserve the native campaign authority");
        _ = execute.Invoke(controller, new[] { pauseInD5 });
        object reducedDeception = Enum.Parse(intentType, "ToggleReducedDeceptionIntensity", ignoreCase: false);
        D5CampaignSnapshotV7 beforeIntensityToggle = session.CopyD5CampaignSnapshot();
        _ = execute.Invoke(controller, new[] { reducedDeception });
        D5CampaignSnapshotV7 afterIntensityToggle = session.CopyD5CampaignSnapshot();
        Expect(beforeIntensityToggle.CampaignHash == afterIntensityToggle.CampaignHash &&
               beforeIntensityToggle.CanonicalHead == afterIntensityToggle.CanonicalHead,
            "reduced deception intensity must be presentation-only and preserve D5 authority");
        string[] confrontation = ExecuteWindowD5(WindowPlayerAction.MoveLeft);
        Expect(confrontation.Any(line => line.Contains("Reduced-deception summary", StringComparison.Ordinal)) &&
               confrontation.Any(line => line.Contains("Depiction is reduced; the people harmed, evidence, and accountability are unchanged", StringComparison.Ordinal)) &&
               !confrontation.Any(line => line.Contains("Kindly Null false-witness presents", StringComparison.Ordinal)) &&
               confrontation.Any(line => line.Contains("Native D5 confrontation receipt: Committed", StringComparison.Ordinal)) &&
               confrontation.Any(line => line.Contains("source-bound counterevidence", StringComparison.Ordinal)) &&
               confrontation.Any(line => line.Contains("Plural accountability — no universal good/evil score", StringComparison.Ordinal)) &&
               confrontation.Any(line => line.Contains("Gloam Concord: confidence", StringComparison.Ordinal)) &&
               confrontation.Any(line => line.Contains("harmed survivor: confidence", StringComparison.Ordinal)),
            "reduced depiction must still commit the exact harmed-party confrontation and preserve causal truth");
        _ = execute.Invoke(controller, new[] { reducedDeception });
        string[] aftermath = ExecuteWindowD5(WindowPlayerAction.MoveLeft);
        Expect(aftermath.Any(line => line.Contains("Bind Witness accepts", StringComparison.Ordinal)) &&
               aftermath.Any(line => line.Contains("Native D5 aftermath receipt: Selected", StringComparison.Ordinal)) &&
               aftermath.Any(line => line.Contains("causal scar", StringComparison.Ordinal)) &&
               aftermath.Any(line => line.Contains("Gloam Concord: trust +30", StringComparison.Ordinal)) &&
               aftermath.Any(line => line.Contains("repair +65", StringComparison.Ordinal)),
            "the second Left input commits Bind Witness only after revelation and updates plural observer appraisals");
        Expect(ExecuteWindowD5(WindowPlayerAction.MoveLeft).Any(line => line.Contains("Native D5 intent receipt", StringComparison.Ordinal)),
            "a third Left input may select the sole native-disclosed Concord route");
        string[] traversedRoute = ExecuteWindowD5(WindowPlayerAction.AbilityQ);
        Expect(traversedRoute.Any(line => line.Contains("ordinary-edge preview", StringComparison.Ordinal)) &&
               traversedRoute.Any(line => line.Contains("Native D5 intent receipt", StringComparison.Ordinal)),
            "Q must acquire then submit only the exact current native D5 ordinary edge");
        Expect(ExecuteWindowD5(WindowPlayerAction.AcquirePortalPreview).Any(line => line.Contains("D5 seam preview", StringComparison.Ordinal)),
            "P must visibly retain an exact native D5 seam preview");
        Expect(ExecuteWindowD5(WindowPlayerAction.CommitPortalPreview).Any(line => line.Contains("Native D5 intent receipt", StringComparison.Ordinal)),
            "Enter must commit only the retained exact native D5 seam preview");
        Expect(ExecuteWindowD5(WindowPlayerAction.AbilityW).Any(line => line.Contains("Native D5 intent receipt", StringComparison.Ordinal)),
            "W must settle transit using the native-issued seam arrival tick");
        Expect(session.CopyD5CampaignSnapshot().ObjectiveComplete,
            "the ordinary window D5 controls must complete the selected native route without managed topology");

        object afterD5Fixed = submit.Invoke(controller, new object[] { session.CopySnapshot().Tick + 1 })!;
        Expect(!ReadBool(afterD5Fixed, "Committed") && ReadMessages(afterD5Fixed).Any(line => line.Contains("D4 fixed-tick submission is disabled", StringComparison.Ordinal)),
            "D5 mode must reject D4 fixed-tick submission without dispatching a D4 command");

        D5CampaignSnapshotV7 afterCutover = session.CopyD5CampaignSnapshot();
        D4Snapshot d4AnchorAfterCutover = session.CopySnapshot();
        foreach (string setting in new[] { "ToggleHighContrast", "ToggleReducedMotion", "ToggleReducedFidelity", "ToggleReducedDeceptionIntensity" })
        {
            object intent = Enum.Parse(intentType, setting, ignoreCase: false);
            _ = execute.Invoke(controller, new[] { intent });
        }
        D5CampaignSnapshotV7 afterPresentation = session.CopyD5CampaignSnapshot();
        Expect(afterPresentation.Tick == afterCutover.Tick && afterPresentation.CanonicalHead == afterCutover.CanonicalHead &&
               afterPresentation.CampaignHash == afterCutover.CampaignHash,
            "presentation accessibility modes must not alter the native D5 tick or authority head");
        ExpectSameSnapshot(d4AnchorAfterCutover, session.CopySnapshot(),
            "presentation accessibility modes must not mutate the native D4 anchor hash");

        string[] duplicate = ((IEnumerable<string>)execute.Invoke(controller, new[] { activate })!).ToArray();
        Expect(duplicate.Any(line => line.Contains("already active in D5", StringComparison.Ordinal) &&
                                     line.Contains("No cutover request", StringComparison.Ordinal)),
            "a duplicate D5 entry action must reject locally without a second native boundary request");
        D5CampaignSnapshotV7 afterDuplicate = session.CopyD5CampaignSnapshot();
        Expect(afterDuplicate.Tick == afterPresentation.Tick && afterDuplicate.CanonicalHead == afterPresentation.CanonicalHead &&
               afterDuplicate.CampaignHash == afterPresentation.CampaignHash,
            "a duplicate D5 entry action must leave the native campaign snapshot unchanged");

        object activateD6 = Enum.Parse(intentType, "ActivateD6Campaign", ignoreCase: false);
        string[] d6Lines = ((IEnumerable<string>)execute.Invoke(controller, new[] { activateD6 })!).ToArray();
        NativeD6SemanticPacket d6Packet = session.CopyD6SemanticPacket();
        Expect(d6Lines.Any(line => line.Contains("Native D6 product admission committed", StringComparison.Ordinal)) &&
               d6Packet.Axes.Count == 6 && d6Packet.Routes.Count == 2,
            "the ordinary controller must reach D6 only through native product trust and copy six bounded axes");
        object afterD6Fixed = submit.Invoke(controller, new object[] { checked(d6Packet.Tick + 1) })!;
        Expect(!ReadBool(afterD6Fixed, "Committed") && ReadMessages(afterD6Fixed).Any(line => line.Contains("D6 topology presentation", StringComparison.Ordinal)),
            "D6 mode must reject all predecessor fixed-tick submission before native dispatch");

        string[] ExecuteWindowD6(WindowPlayerAction windowAction)
        {
            object?[] parameters = { windowAction, null, null };
            Expect((bool)d6Translate.Invoke(null, parameters)!,
                $"{windowAction} must translate through the actual D6 window action boundary");
            return ((IEnumerable<string>)execute.Invoke(controller, new[] { parameters[1]! })!).ToArray();
        }
        Expect(ExecuteWindowD6(WindowPlayerAction.MoveLeft).Any(line => line.Contains("Native D6 route intent", StringComparison.Ordinal) && line.Contains("Committed", StringComparison.Ordinal)),
            "Left must select the first native-disclosed D6 route through the window action boundary");
        d6Packet = session.CopyD6SemanticPacket();
        int d6WindowCooldownAdvances = 0;
        if (d6Packet.CooldownUntilTick > d6Packet.Tick)
        {
            Expect(ExecuteWindowD6(WindowPlayerAction.AbilityW).Any(line => line.Contains("Native D6 cooldown advance", StringComparison.Ordinal) && line.Contains("Committed", StringComparison.Ordinal)),
                "W must advance only to the native-issued cooldown deadline when no transit is pending");
            d6WindowCooldownAdvances = 1;
        }
        Expect(ExecuteWindowD6(WindowPlayerAction.CommitPortalPreview).Any(line => line.Contains("Native D6 transition intent", StringComparison.Ordinal) && line.Contains("Committed", StringComparison.Ordinal)),
            "Enter must commit only the current native D6 transition through the window action boundary");
        Expect(ExecuteWindowD6(WindowPlayerAction.AbilityW).Any(line => line.Contains("Native D6 settle intent", StringComparison.Ordinal) && line.Contains("Committed", StringComparison.Ordinal)),
            "W must settle D6 transit only at the native-issued arrival tick");
        d6Packet = session.CopyD6SemanticPacket();
        Expect(d6Packet.TranscriptEntryCount == 3 + d6WindowCooldownAdvances,
            "the ordinary D6 window controls must produce the exact bounded traversal transcript");

        if (!string.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("DISPLAY")))
        {
            var d6Adapter = new D6SemanticPresentationAdapter();
            Expect(d6Adapter.Update(d6Packet, D6SemanticPresentationOptions.Default) == D6SemanticPresentationStatus.Presented,
                "the progressed native D6 packet must publish to the device handoff adapter");
            D6SemanticRgbaFrame d6Frame = new D6SemanticFrameRasterizer().Rasterize(d6Adapter.Frame);
            Expect(SdlD4WindowSurface.TryCreate(SdlD4WindowConfiguration.Default, out SdlD4WindowSurface? d6Surface, out string? d6Error) && d6Surface is not null,
                $"the opt-in X11 D6 journey could not create its real SDL surface: {d6Error}");
            using SdlD4WindowSurface createdD6Surface = d6Surface!;
            Expect(createdD6Surface.PresentD6SemanticFrame(d6Frame) == WindowPresentResult.Presented &&
                   createdD6Surface.LastPresentedRgbaHash == d6Frame.RgbaHash,
                "the real SDL surface must accept the exact progressed D6 semantic raster");
        }
        object moveInD6 = Enum.Parse(intentType, "MovePositiveAxis0", ignoreCase: false);
        string[] rejectedD6Move = ((IEnumerable<string>)execute.Invoke(controller, new[] { moveInD6 })!).ToArray();
        Expect(rejectedD6Move.Any(line => line.Contains("versioned topology intents", StringComparison.Ordinal)) &&
               session.CopyD6SemanticPacket().CanonicalHash == d6Packet.CanonicalHash,
            "unversioned D6 movement must reject visibly without changing the canonical topology");

        D6DurableWindowJourneyIsFailureAtomic(assembly, controllerType, windowJourneyType, controller, execute, intentType, compatibleFactory);
    }

    /// <summary>
    /// Runs at the ordinary controller boundary after the real D4-to-D6
    /// journey above. It proves that a durable LWD6 load is cold-admitted into
    /// a candidate, byte-verified, then published once; an unavailable slot
    /// must leave that published candidate untouched.
    /// </summary>
    private static void D6DurableWindowJourneyIsFailureAtomic(
        Assembly gameAssembly,
        Type controllerType,
        Type windowJourneyType,
        object controller,
        MethodInfo execute,
        Type intentType,
        Func<NativeArenaSession> compatibleFactory)
    {
        Type artifactJourney = RequireType(gameAssembly, "Latticewake.Game.App.NativeArtifactFileJourney");
        MethodInfo createTarget = RequireMember(artifactJourney.GetMethod("CreateTarget",
            BindingFlags.Static | BindingFlags.NonPublic), "NativeArtifactFileJourney.CreateTarget");
        MethodInfo configure = RequireMember(controllerType.GetMethod("ConfigureD6DurableSlot",
            BindingFlags.Instance | BindingFlags.NonPublic), "GameJourneyController.ConfigureD6DurableSlot");
        MethodInfo copyD6 = RequireMember(controllerType.GetMethod("CopyD6SemanticPresentation",
            BindingFlags.Instance | BindingFlags.NonPublic), "GameJourneyController.CopyD6SemanticPresentation");
        PropertyInfo epoch = RequireMember(controllerType.GetProperty("PresentationEpoch",
            BindingFlags.Instance | BindingFlags.NonPublic), "GameJourneyController.PresentationEpoch");
        MethodInfo enqueueWindowAction = RequireMember(windowJourneyType.GetMethod("EnqueueWindowAction",
            BindingFlags.Static | BindingFlags.NonPublic), "WindowedGameJourney.EnqueueWindowAction");

        string[] SendRawWindowAction(object target, WindowKey key)
        {
            var bindings = new WindowInputBindings();
            Expect(bindings.TryMapSdlKeySymbol((int)key, out WindowPlayerAction action),
                $"raw SDL {key} must resolve through the window input boundary");
            var lines = new List<string>();
            enqueueWindowAction.Invoke(null, new object?[] { target, 1UL, action, (Action<string>)lines.Add });
            return lines.ToArray();
        }

        string root = Path.Combine(Path.GetTempPath(), "latticewake-d6-window-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            object slot = createTarget.Invoke(null, new object[] { root, "ordinary-d6" })!;
            configure.Invoke(controller, new[] { slot });
            string[] paused = SendRawWindowAction(controller, WindowKey.F4);
            Expect(paused.Any(line => line.Contains("Paused", StringComparison.Ordinal)),
                "raw SDL F4 must reach the explicit paused-operation controller action");
            string[] saved = SendRawWindowAction(controller, WindowKey.F5);
            Expect(saved.Any(line => line.Contains("committed transaction", StringComparison.Ordinal) &&
                                     line.Contains("opaque LWD6 bytes", StringComparison.Ordinal)),
                "the paused ordinary D6 action must persist only the native-owned LWD6 transport");

            NativeD6SemanticPacket before = (NativeD6SemanticPacket)copyD6.Invoke(controller, null)!;
            ulong beforeEpoch = (ulong)epoch.GetValue(controller)!;
            string[] loaded = SendRawWindowAction(controller, WindowKey.F9);
            NativeD6SemanticPacket restored = (NativeD6SemanticPacket)copyD6.Invoke(controller, null)!;
            ulong restoredEpoch = (ulong)epoch.GetValue(controller)!;
            Expect(loaded.Any(line => line.Contains("cold-admitted verified canonical hash", StringComparison.Ordinal)),
                "the ordinary D6 load must publish only after a fresh compatible native cold admission");
            Expect(restored.CanonicalHash == before.CanonicalHash && restoredEpoch == beforeEpoch + 1,
                "a verified D6 load must preserve the native canonical identity while resetting presentation epoch");

            configure.Invoke(controller, new[] { slot });
            string[] loadedAgain = SendRawWindowAction(controller, WindowKey.F9);
            NativeD6SemanticPacket restoredAgain = (NativeD6SemanticPacket)copyD6.Invoke(controller, null)!;
            ulong secondEpoch = (ulong)epoch.GetValue(controller)!;
            Expect(loadedAgain.Any(line => line.Contains("cold-admitted verified canonical hash", StringComparison.Ordinal)) &&
                   restoredAgain.CanonicalHash == restored.CanonicalHash && secondEpoch == restoredEpoch + 1,
                "consecutive verified loads must use the immutable compatible-session factory, not the disposed prior handle");

            object missingSlot = createTarget.Invoke(null, new object[] { root, "missing-d6" })!;
            configure.Invoke(controller, new[] { missingSlot });
            string[] rejected = SendRawWindowAction(controller, WindowKey.F9);
            NativeD6SemanticPacket afterRejected = (NativeD6SemanticPacket)copyD6.Invoke(controller, null)!;
            Expect(rejected.Any(line => line.Contains("load was rejected", StringComparison.Ordinal)) &&
                   afterRejected.CanonicalHash == restoredAgain.CanonicalHash &&
                   (ulong)epoch.GetValue(controller)! == secondEpoch,
                "a failing durable load must retain the already-published native session and its presentation epoch");

            ConstructorInfo restartConstructor = RequireMember(controllerType.GetConstructor(
                BindingFlags.Instance | BindingFlags.NonPublic, binder: null,
                new[] { typeof(NativeArenaSession), typeof(Func<NativeArenaSession>), slot.GetType() }, modifiers: null),
                "GameJourneyController restart durable-session constructor");
            using NativeArenaSession freshPredecessor = compatibleFactory();
            using var restarted = (IDisposable)restartConstructor.Invoke(new object?[] { freshPredecessor, compatibleFactory, slot });
            _ = SendRawWindowAction(restarted, WindowKey.F4);
            string[] restartLoaded = SendRawWindowAction(restarted, WindowKey.F9);
            NativeD6SemanticPacket restartPacket = (NativeD6SemanticPacket)copyD6.Invoke(restarted, null)!;
            Expect(restartLoaded.Any(line => line.Contains("cold-admitted verified canonical hash", StringComparison.Ordinal)) &&
                   restartPacket.CanonicalHash == restoredAgain.CanonicalHash,
                "a fresh predecessor/main-menu controller must cold-admit the selected D6 durable generation");
        }
        finally
        {
            if (Directory.Exists(root)) Directory.Delete(root, recursive: true);
        }
    }

    private static void MissingSdlFallsBackToNativeConsoleJourney()
    {
        ProcessResult result = RunGameProcess(
            new Dictionary<string, string?> { ["SDL_VIDEODRIVER"] = "latticewake-intentionally-missing" },
            "--windowed", "--auto-close", "1");
        Expect(result.ExitCode == 0, $"missing SDL fallback exit code was {result.ExitCode}: {result.StandardError}");
        Expect(result.StandardError.Contains("Windowed surface unavailable", StringComparison.Ordinal),
            "an unavailable SDL surface must report the console fallback");
        Expect(result.StandardOutput.Contains("Quit requested", StringComparison.Ordinal),
            "the bounded console fallback must still use the native-backed controller close path");
    }

    private static void AutoCloseArgumentsAreBounded()
    {
        ProcessResult zero = RunGameProcess(null, "--windowed", "--auto-close", "0");
        Expect(zero.ExitCode == 2 && zero.StandardError.Contains("[1, 30000]", StringComparison.Ordinal),
            "a zero auto-close duration must fail before opening a native session");

        ProcessResult nonWindowed = RunGameProcess(null, "--auto-close", "1");
        Expect(nonWindowed.ExitCode == 2 && nonWindowed.StandardError.Contains("requires --windowed", StringComparison.Ordinal),
            "auto-close must not alter the existing console journey without --windowed");
    }

    private static void RunX11AutoCloseJourneyWhenDisplayIsAvailable()
    {
        if (string.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("DISPLAY")))
        {
            Console.WriteLine("SKIP windowed X11 auto-close journey: DISPLAY is unavailable (run under an X11 session or xvfb). ");
            return;
        }

        ProcessResult result = RunGameProcess(null, "--windowed", "--auto-close", "50");
        Expect(result.ExitCode == 0, $"windowed X11 auto-close exit code was {result.ExitCode}: {result.StandardError}");
        Expect(result.StandardOutput.Contains("Windowed journey auto-close reached", StringComparison.Ordinal),
            "the native Safe-frame window journey must present then close at its bounded deadline");
        Expect(result.StandardOutput.Contains("Presenting copied native Scene3D v5 frame", StringComparison.Ordinal),
            "the live X11 journey must display the copied native v5 Scene3D frame when the active library advertises it");

        ExerciseCloseAndDeviceRecreation();
    }

    /// <summary>
    /// Opt-in real-SDL exercise of the D5 branch.  It requires both the staged
    /// production content and an existing X11/Xwayland display, so ordinary
    /// headless ABI runs keep their existing skip behavior.  A successful SDL
    /// present proves only that SDL accepted the copied pixels; it does not
    /// claim compositor scanout, physical display visibility, or usability.
    /// </summary>
    private static void RunX11D5SemanticJourneyWhenPrerequisitesAreAvailable()
    {
        if (string.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("DISPLAY")))
        {
            Console.WriteLine("SKIP windowed X11 D5 semantic journey: DISPLAY is unavailable (run under an X11 session or xvfb).");
            return;
        }

        string? contentRoot = Environment.GetEnvironmentVariable("LATTICEWAKE_CONTENT_ROOT");
        if (string.IsNullOrWhiteSpace(contentRoot))
        {
            Console.WriteLine("SKIP windowed X11 D5 semantic journey: LATTICEWAKE_CONTENT_ROOT is unavailable.");
            return;
        }

        Assembly assembly = typeof(NativeArenaSession).Assembly;
        Type controllerType = RequireType(assembly, "Latticewake.Game.App.GameJourneyController");
        Type intentType = RequireType(assembly, "Latticewake.Game.Input.PlayerIntent");
        Type journeyType = RequireType(assembly, "Latticewake.Game.App.WindowedGameJourney");
        MethodInfo execute = RequireMember(controllerType.GetMethod("Execute", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.Execute");
        MethodInfo enqueue = RequireMember(controllerType.GetMethod("TryEnqueueAtTargetTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.TryEnqueueAtTargetTick");
        MethodInfo submit = RequireMember(controllerType.GetMethod("SubmitFixedTick", BindingFlags.Instance | BindingFlags.NonPublic),
            "GameJourneyController.SubmitFixedTick");
        MethodInfo run = RequireMember(journeyType.GetMethod("Run", BindingFlags.Static | BindingFlags.NonPublic),
            "WindowedGameJourney.Run");
        MethodInfo copyLastScene = RequireMember(typeof(SdlD4WindowSurface).GetMethod("CopyLastPresentedScene3d",
            BindingFlags.Instance | BindingFlags.NonPublic), "SdlD4WindowSurface.CopyLastPresentedScene3d");
        MethodInfo recreate = RequireMember(typeof(SdlD4WindowSurface).GetMethod("TryRecreateRenderer",
            BindingFlags.Instance | BindingFlags.NonPublic), "SdlD4WindowSurface.TryRecreateRenderer");

        using var session = NativeArenaSession.CreateProductionD4(new D4ProductionBootstrapConfiguration(
            contentRoot, new D4SessionConfiguration(1420, 20, 1, 1, 1)));
        using var controller = (IDisposable)Activator.CreateInstance(controllerType,
            BindingFlags.Instance | BindingFlags.NonPublic, binder: null, new object[] { session }, culture: null)!;

        ulong bootstrapTick = session.CopySnapshot().Tick;
        void Commit(ulong journeyTick, string? intentName = null)
        {
            ulong targetTick = checked(bootstrapTick + journeyTick);
            if (intentName is not null)
            {
                object intent = Enum.Parse(intentType, intentName, ignoreCase: false);
                Expect((bool)enqueue.Invoke(controller, new object?[] { intent, targetTick, null })!,
                    $"{intentName} must retain its exact native target in the SDL D5 journey staging sequence");
            }

            object receipt = submit.Invoke(controller, new object[] { targetTick })!;
            Expect(ReadBool(receipt, "Committed") && ReadUlong(receipt, "ObservedTick") == targetTick,
                $"D4 target {targetTick} must commit before the SDL D5 journey boundary");
        }

        // The completed D4 path is deliberately driven through the same
        // controller/fixed-tick boundary as the ordinary player journey.
        Commit(1, "MovePositiveAxis0");
        Commit(2, "CommitTransitionPreview");
        Commit(3);
        Commit(4, "CommitTransitionPreview");
        Commit(5);
        Commit(6, "MoveNegativeAxis0");
        Commit(7, "UseRoutePulse");
        Commit(8, "UseRoutePulse");
        Commit(9);

        object activate = Enum.Parse(intentType, "ActivateD5Campaign", ignoreCase: false);
        string[] cutover = ((IEnumerable<string>)execute.Invoke(controller, new[] { activate })!).ToArray();
        Expect(cutover.Any(line => line.Contains("status CutOver", StringComparison.Ordinal)),
            "the real staged D4 session must reach the native same-handle D5 boundary before any D5 presentation request");

        D4Snapshot d4AnchorBeforePresentation = session.CopySnapshot();
        D5CampaignSnapshotV7 d5BeforePresentation = session.CopyD5CampaignSnapshot();
        Expect(d5BeforePresentation.D5Active,
            "the SDL semantic journey must begin only after native D5 activation");

        // Build the expected pixels independently from one copied native view.
        // This is a view-only checksum; the adapter/rasterizer have no command
        // or session reference and cannot become D5 authority.
        D5SemanticProjectionV1 copied = session.CopyD5SemanticProjection();
        var expectedAdapter = new D5SemanticPresentationAdapter();
        Expect(expectedAdapter.Update(copied, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Presented,
            "the active native D5 copy must publish into the semantic presentation adapter");
        D5SemanticRgbaFrame expectedFrame = new D5SemanticFrameRasterizer().Rasterize(expectedAdapter.Frame);
        Expect(expectedFrame.IsComplete && expectedFrame.RgbaHash != 0,
            "the active native D5 copy must produce a nonzero exact semantic raster hash");

        // A synthetically older copied observation is hostile input to the
        // presentation adapter, not a simulation substitute. It must preserve
        // the current native-derived facts without issuing a command.
        D5SemanticProjectionV1 stale = new(copied.SourceGeneration - 1, copied.CampaignHash, copied.D5AuthorityHead,
            copied.Tick - 1, copied.D4AnchorDigest, copied.D4CompletionDigest, copied.PolicyDigest,
            copied.WorldgenEvidenceHead, copied.DimensionCue, copied.Axes, copied.Routes, copied.Transit, copied.SeamArrival);
        Expect(expectedAdapter.Update(stale, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Stale &&
               expectedAdapter.Frame.SourceGeneration == copied.SourceGeneration,
            "a stale D5 copied view must fail closed without replacing the visible native-derived frame");

        Expect(SdlD4WindowSurface.TryCreate(SdlD4WindowConfiguration.Default, out SdlD4WindowSurface? surface, out string? error) &&
               surface is not null,
            $"the opt-in X11 D5 journey could not create its real SDL surface: {error}");
        using SdlD4WindowSurface createdSurface = surface!;

        D5SemanticRgbaFrame incomplete = (D5SemanticRgbaFrame)Activator.CreateInstance(typeof(D5SemanticRgbaFrame), nonPublic: true)!;
        Expect(createdSurface.PresentD5SemanticFrame(incomplete) == WindowPresentResult.DeviceUnavailable,
            "an incomplete D5 semantic raster must fail before SDL can present invented pixels");

        Expect(createdSurface.PresentD5SemanticFrame(expectedFrame) == WindowPresentResult.Presented &&
               createdSurface.LastPresentedRgbaHash == expectedFrame.RgbaHash &&
               copyLastScene.Invoke(createdSurface, null) is null,
            "the real SDL surface must accept the exact D5 raster without retaining a D4 Scene3D presentation path");
        Expect((bool)recreate.Invoke(createdSurface, null)! &&
               createdSurface.PresentD5SemanticFrame(expectedFrame) == WindowPresentResult.Presented &&
               createdSurface.LastPresentedRgbaHash == expectedFrame.RgbaHash,
            "SDL renderer recreation must preserve the exact D5 semantic raster handoff");

        var journeyLines = new List<string>();
        int exitCode = (int)run.Invoke(null, new object?[]
        {
            controller, createdSurface, TimeSpan.FromMilliseconds(50), (Action<string>)journeyLines.Add,
            null, CancellationToken.None,
        })!;
        Expect(exitCode == 0 && journeyLines.Any(line => line.Contains("D5 presentation mode is active", StringComparison.Ordinal)),
            "the real window journey must execute its D5 branch after native activation");
        Expect(!journeyLines.Any(line => line.Contains("Presenting copied native Scene3D", StringComparison.Ordinal)) &&
               copyLastScene.Invoke(createdSurface, null) is null &&
               createdSurface.LastPresentedRgbaHash == expectedFrame.RgbaHash,
            "the D5 journey must not request the D4 Scene3D path and must retain its exact semantic raster hash");
        Expect(createdSurface.IsClosed && createdSurface.PresentD5SemanticFrame(expectedFrame) == WindowPresentResult.SkippedBecauseClosed,
            "the auto-closed SDL surface must reject any later D5 presentation request without reopening renderer state");

        D5CampaignSnapshotV7 d5AfterPresentation = session.CopyD5CampaignSnapshot();
        Expect(d5AfterPresentation == d5BeforePresentation,
            "the SDL D5 semantic journey, stale rejection, recreation, and close must not mutate native D5 authority");
        ExpectSameSnapshot(d4AnchorBeforePresentation, session.CopySnapshot(),
            "the SDL D5 semantic journey must not mutate the native D4 anchor authority");
    }

    private static void ExerciseCloseAndDeviceRecreation()
    {
        Expect(SdlD4WindowSurface.TryCreate(SdlD4WindowConfiguration.Default, out SdlD4WindowSurface? surface,
                out string? error) && surface is not null,
            $"the X11 device-reset exercise could not create its real SDL surface: {error}");
        SdlD4WindowSurface createdSurface = surface!;
        using (createdSurface)
        using (var session = NativeArenaSession.CreateD4(new D4SessionConfiguration(1402, 8, 1, 1, 1)))
        {
            D4Snapshot before = session.CopySnapshot();
            D4SafeRgbaFrame frame = session.RenderD4SafeFrame(D4CameraFrame.Default);
            Expect(createdSurface.Present(frame) == WindowPresentResult.Presented,
                "the real X11 surface must present the first native Safe frame");

            // This is the same surface-local recreation path used by SDL reset
            // events.  It must recreate only renderer resources, never a
            // simulation handle or a replacement frame.
            MethodInfo recreate = RequireMember(typeof(SdlD4WindowSurface).GetMethod("TryRecreateRenderer",
                BindingFlags.Instance | BindingFlags.NonPublic), "SdlD4WindowSurface.TryRecreateRenderer");
            Expect((bool)recreate.Invoke(createdSurface, null)!, "the SDL device recreation path must recover on X11");
            Expect(createdSurface.Present(session.RenderD4SafeFrame(D4CameraFrame.Default)) == WindowPresentResult.Presented,
                "the recreated SDL device must present the next native Safe frame");

            createdSurface.RequestClose();
            Expect(createdSurface.IsClosed, "the window close path must become observable immediately");
            Expect(createdSurface.Present(frame) == WindowPresentResult.SkippedBecauseClosed,
                "a closed surface must reject presentation without recreating state");
            D4Snapshot after = session.CopySnapshot();
            Expect(before.Tick == after.Tick && before.CanonicalHash == after.CanonicalHash,
                "close and device recreation must remain presentation-only");
        }
    }

    private static ProcessResult RunGameProcess(IReadOnlyDictionary<string, string?>? environment, params string[] arguments)
    {
        string diagnostic = Path.Combine(AppContext.BaseDirectory, "Latticewake.Game.dll");
        Expect(File.Exists(diagnostic), "the project-produced game assembly must be copied beside this test harness");
        string nativeLibrary = Environment.GetEnvironmentVariable(NativeLibraryVariable)
            ?? throw new InvalidOperationException($"{NativeLibraryVariable} is required for this real-ABI harness.");
        var start = new ProcessStartInfo("dotnet")
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
        };
        start.Environment[NativeLibraryVariable] = nativeLibrary;
        if (environment is not null)
        {
            foreach ((string key, string? value) in environment)
            {
                start.Environment[key] = value;
            }
        }

        start.ArgumentList.Add(diagnostic);
        foreach (string argument in arguments)
        {
            start.ArgumentList.Add(argument);
        }

        using Process process = Process.Start(start) ?? throw new InvalidOperationException("Could not launch the windowed diagnostic process.");
        string stdout = process.StandardOutput.ReadToEnd();
        string stderr = process.StandardError.ReadToEnd();
        process.WaitForExit();
        return new ProcessResult(process.ExitCode, stdout, stderr);
    }

    private static Type RequireType(Assembly assembly, string qualifiedName) =>
        assembly.GetType(qualifiedName, throwOnError: false) ?? throw new InvalidOperationException($"Missing {qualifiedName}.");

    private static T RequireMember<T>(T? value, string name) where T : class =>
        value ?? throw new InvalidOperationException($"Missing {name}.");

    private static string[] ReadLines(object? result) => (result as IEnumerable<string>)?.ToArray()
        ?? throw new InvalidOperationException("The player journey did not return accessibility receipts.");

    private static ulong ReadUnsigned(object value, string property) => Convert.ToUInt64(value.GetType().GetProperty(property,
        BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic)!.GetValue(value)
        ?? throw new InvalidOperationException($"Missing {property}."));

    private static void ExpectSameSnapshot(D4Snapshot expected, D4Snapshot actual, string message)
    {
        Expect(expected.Tick == actual.Tick && expected.CanonicalHash == actual.CanonicalHash, message);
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

    private static void Expect(bool condition, string message)
    {
        if (!condition)
        {
            throw new InvalidOperationException(message);
        }
    }

    private sealed record ProcessResult(int ExitCode, string StandardOutput, string StandardError);

    private sealed record ClockTrace(ulong CommittedTick, ulong CanonicalHash);
}
