using Latticewake.Game.Accessibility;
using Latticewake.Game.Input;
using Latticewake.Game.Interop;
using Latticewake.Game.Presentation;
using Latticewake.Game.Rendering;
using Latticewake.Game.Scene3D;
using Latticewake.Game.Presentation.D6;

namespace Latticewake.Game.App;

/// <summary>
/// The sole managed route from a player intent to the real simulation ABI.
/// It keeps only copied observations and an opaque, copied preview receipt;
/// native simulation remains the authority for every command and consequence.
/// </summary>
internal sealed class GameJourneyController : IDisposable
{
    private NativeArenaSession session;
    private readonly Func<NativeArenaSession> compatibleSessionFactory;
    private ArtifactFileTarget? d6DurableSlot;
    private readonly BoundedIntentQueue intents = new();
    private readonly Queue<TargetedPlayerIntent> targetedIntents = new(BoundedIntentQueue.Capacity);
    private readonly AccessibleTextPresenter presenter = new();
    private D4TransitionPreview? pendingPreview;
    private D5SeamPreviewV7? pendingD5SeamPreview;
    private ulong pendingD5TransitRouteId;
    private ulong pendingD5TransitArrivalTick;
    private bool d5PresentationActive;
    private bool d6PresentationActive;
    private bool paused;
    private bool disposed;
    private ulong presentationEpoch = 1;

    internal GameJourneyController(NativeArenaSession session)
        : this(session, null, null)
    {
    }

    internal GameJourneyController(NativeArenaSession session,
        Func<NativeArenaSession>? compatibleSessionFactory,
        ArtifactFileTarget? d6DurableSlot = null)
    {
        this.session = session ?? throw new ArgumentNullException(nameof(session));
        this.compatibleSessionFactory = compatibleSessionFactory ??
            (session.Profile == NativeArenaSessionProfile.LegacyPairD4
                ? session.CreateCompatibleLegacyFactory()
                : ThrowMissingCompatibleSessionFactory);
        this.d6DurableSlot = d6DurableSlot;
        Settings = PresentationSettings.Default;
        try
        {
            _ = session.CopyD6SemanticPacket();
            d6PresentationActive = true;
        }
        catch (ArenaNativeException error) when (error.Result == ArenaResult.D6NotActive)
        {
            d5PresentationActive = session.CopyD5CampaignSnapshot().D5Active;
        }
    }

    private static NativeArenaSession ThrowMissingCompatibleSessionFactory() =>
        throw new InvalidOperationException(
            "This receipt-backed session needs the launch-owned compatible-session factory before a D6 durable load can be attempted.");

    internal PresentationSettings Settings { get; private set; }
    internal bool IsPaused => paused;
    /// <summary>Presentation-mode latch copied from native activation; never campaign authority.</summary>
    internal bool IsD5PresentationActive => d5PresentationActive;
    internal bool IsD6PresentationActive => d6PresentationActive;
    internal D5SemanticProjectionV1 CopyD5SemanticPresentation()
    {
        ThrowIfDisposed();
        if (!d5PresentationActive)
        {
            throw new InvalidOperationException(
                "D5 semantic presentation was requested while the native D5 mode is inactive.");
        }
        return session.CopyD5SemanticProjection();
    }
    internal NativeD6SemanticPacket CopyD6SemanticPresentation()
    {
        ThrowIfDisposed();
        if (!d6PresentationActive) throw new InvalidOperationException("D6 semantic presentation was requested while native D6 is inactive.");
        return session.CopyD6SemanticPacket();
    }
    /// <summary>
    /// Player-facing name for the native v6 resident-policy route. The ABI
    /// contract keeps its frozen historical member name, but it never reaches
    /// player-visible Latticewake terminology.
    /// </summary>
    internal bool UsesLiveEchoAiFixedTicks => session.UsesLiveGhostAiFixedTicks;
    internal bool QuitRequested { get; private set; }
    internal PlayerView? LastView { get; private set; }
    internal PreviewView? PendingPreview { get; private set; }
    internal int PendingIntentCount => intents.Count;
    internal int PendingTargetedIntentCount => targetedIntents.Count;
    /// <summary>Changes only when an admitted session replacement invalidates presentation copies.</summary>
    internal ulong PresentationEpoch => presentationEpoch;
    internal bool HasD6DurableSlot => d6DurableSlot is not null;

    internal void ConfigureD6DurableSlot(ArtifactFileTarget target)
    {
        ThrowIfDisposed();
        d6DurableSlot = target ?? throw new ArgumentNullException(nameof(target));
    }

    internal ulong CopyObservedSimulationTick()
    {
        ThrowIfDisposed();
        return session.CopySnapshot().Tick;
    }

    /// <summary>
    /// Retains an input's intended native target tick without treating the
    /// managed timestamp as canonical state.  Windowed fixed-clock consumers
    /// must use this route instead of the diagnostic's immediate queue.
    /// </summary>
    internal bool TryEnqueueAtTargetTick(PlayerIntent intent, ulong targetTick, out string? error)
    {
        ThrowIfDisposed();
        if (d5PresentationActive || d6PresentationActive)
        {
            error = "D5 actions are immediate native preview/intent requests and cannot enter a D4 fixed-tick batch.";
            return false;
        }
        if (intent == PlayerIntent.ActivateD5Campaign)
        {
            error = "D5 campaign entry is an immediate same-handle native boundary and cannot be scheduled in a D4 fixed-tick batch.";
            return false;
        }

        if (targetTick == 0)
        {
            error = "A target tick must be positive; no input was sent to the simulation.";
            return false;
        }

        if (targetedIntents.Count == BoundedIntentQueue.Capacity)
        {
            error = $"The input queue is full ({BoundedIntentQueue.Capacity} actions); no input was sent to the simulation.";
            return false;
        }

        targetedIntents.Enqueue(new TargetedPlayerIntent(intent, targetTick));
        error = null;
        return true;
    }

    internal bool TryEnqueue(PlayerIntent intent, out string? error)
    {
        ThrowIfDisposed();
        if (intents.TryEnqueue(intent))
        {
            error = null;
            return true;
        }

        error = $"The input queue is full ({BoundedIntentQueue.Capacity} actions); no input was sent to the simulation.";
        return false;
    }

    internal IEnumerable<string> DrainOne()
    {
        ThrowIfDisposed();
        if (!intents.TryDequeue(out var intent))
        {
            return Array.Empty<string>();
        }

        return Execute(intent);
    }

    /// <summary>
    /// Commits exactly one native command batch for a scheduled canonical tick.
    /// A v4 Wait is always present; at most one queued player action joins it.
    /// Extra inputs for the same tick reject visibly rather than being silently
    /// retargeted, reordered, or represented by presentation-side effects.
    /// </summary>
    internal FixedTickSubmission SubmitFixedTick(ulong targetTick)
    {
        ThrowIfDisposed();
        if (d5PresentationActive || d6PresentationActive)
        {
            ulong observed = d6PresentationActive ? session.CopyD6SemanticPacket().Tick : CopyObservedSimulationTick();
            return FixedTickSubmission.NotSubmitted(targetTick, observed, new[]
            {
                d6PresentationActive
                    ? "D6 topology presentation is active: predecessor fixed-tick submission is disabled; use the versioned D6 topology controls."
                    : "D5 presentation mode is active: D4 fixed-tick submission is disabled; use the native D5 route controls.",
            });
        }
        var output = new List<string>();
        PlayerIntent? selected = null;
        while (targetedIntents.Count > 0 && targetedIntents.Peek().TargetTick < targetTick)
        {
            TargetedPlayerIntent stale = targetedIntents.Dequeue();
            output.Add($"Input targeted for tick {stale.TargetTick} expired before native submission; no player action was sent.");
        }

        if (targetedIntents.Count > 0 && targetedIntents.Peek().TargetTick == targetTick)
        {
            selected = targetedIntents.Dequeue().Intent;
            while (targetedIntents.Count > 0 && targetedIntents.Peek().TargetTick == targetTick)
            {
                _ = targetedIntents.Dequeue();
                output.Add($"Additional input targeted for tick {targetTick} was rejected; one native command batch is allowed per canonical tick.");
            }
        }

        if (selected == PlayerIntent.Quit)
        {
            QuitRequested = true;
            output.Add("Quit requested before the next native fixed tick.");
            return FixedTickSubmission.NotSubmitted(targetTick, CopyObservedSimulationTick(), output);
        }

        SemanticActionV4? action = ToFixedSemanticAction(selected, output);
        if (paused)
        {
            output.Add("Paused: no fixed simulation tick was submitted.");
            return FixedTickSubmission.NotSubmitted(targetTick, CopyObservedSimulationTick(), output);
        }

        TickReceipt receipt;
        try
        {
            if (UsesLiveEchoAiFixedTicks)
            {
                LiveGhostAiTickReceiptV6 liveReceipt = session.SubmitLiveGhostAiFixedTick(targetTick, action);
                receipt = liveReceipt.Tick;
                output.Add(DescribeLiveEchoAiTick(liveReceipt, targetTick));
            }
            else
            {
                receipt = session.SubmitFixedTick(targetTick, action);
            }
        }
        catch (InvalidOperationException error) when (action is not null)
        {
            // A native preview may honestly be unavailable at this observed
            // state. The rejected player action must not block its required
            // fixed Wait or invent an alternate command.
            output.Add($"{action} is unavailable at this native observation: {error.Message} No player action was sent.");
            if (UsesLiveEchoAiFixedTicks)
            {
                LiveGhostAiTickReceiptV6 liveReceipt = session.SubmitLiveGhostAiFixedTick(targetTick);
                receipt = liveReceipt.Tick;
                output.Add(DescribeLiveEchoAiTick(liveReceipt, targetTick));
            }
            else
            {
                receipt = session.SubmitFixedTick(targetTick);
            }
        }
        AppendReceipt(receipt, output);
        RefreshView(output);
        if (!receipt.Committed)
        {
            output.Add(UsesLiveEchoAiFixedTicks
                ? $"Native production fixed batch for target {targetTick} was rejected without advancing canonical time. The optional input was discarded; the scheduler retains target {targetTick} and will retry the native resident-Echo fixed tick on a later presentation frame."
                : $"Native fixed batch for target {targetTick} was rejected without advancing canonical time. The optional input was discarded; the scheduler retains target {targetTick} and will retry its required ABI-v4 Wait on a later presentation frame.");
        }

        return new FixedTickSubmission(targetTick, receipt.Committed, receipt.CommittedTick, output);
    }

    internal IEnumerable<string> Execute(PlayerIntent intent)
    {
        ThrowIfDisposed();
        var output = new List<string>();
        if (d6PresentationActive && intent is not (PlayerIntent.SelectFirstD6Route or PlayerIntent.SelectSecondD6Route or
            PlayerIntent.CommitD6Transition or PlayerIntent.SettleD6Transition or PlayerIntent.ToggleHighContrast or
            PlayerIntent.ToggleReducedMotion or PlayerIntent.ToggleReducedFidelity or PlayerIntent.ToggleExpandedCoordinates or
            PlayerIntent.TogglePause or PlayerIntent.SaveD6Durable or PlayerIntent.LoadD6Durable or PlayerIntent.Quit))
        {
            output.Add("D6 accepts only its versioned topology intents in this ABI version; no D4/D5 command or inferred action was sent.");
            return output;
        }
        switch (intent)
        {
            case PlayerIntent.MovePositiveAxis0:
                SubmitSemantic(SemanticAction.MovePositiveAxis0, output);
                break;
            case PlayerIntent.MoveNegativeAxis0:
                SubmitSemantic(SemanticAction.MoveNegativeAxis0, output);
                break;
            case PlayerIntent.UseSpectralStrike:
                // MixedSeven owns a deterministic contact-targeted Q at its
                // canonical resident boundary.  The legacy v4 target preview
                // describes the separate D4 actor roster and must never be
                // used to infer a MixedSeven resident target.
                if (session.UsesMixedSevenProfile)
                    SubmitSemantic(SemanticAction.QSpectralStrike, output);
                else
                    SubmitSemanticV4(SemanticActionV4.TargetedQStrike, output);
                break;
            case PlayerIntent.UseRoutePulse:
                SubmitSemanticV4(SemanticActionV4.RoutePulse, output);
                break;
            case PlayerIntent.UseCausalBandage:
                SubmitSemanticV4(SemanticActionV4.CausalBandage, output);
                break;
            case PlayerIntent.UnavailableAbilityE:
                output.Add("Ability E is unavailable: no executable versioned native semantic action exists. No simulation command was sent.");
                break;
            case PlayerIntent.UnavailableAbilityR:
                output.Add("Ability R is unavailable: no executable versioned native semantic action exists. No simulation command was sent.");
                break;
            case PlayerIntent.UnavailableConsumableF:
                output.Add("Consumable F is unavailable: no executable versioned native semantic action exists. No simulation command was sent.");
                break;
            case PlayerIntent.AcquireTransitionPreview:
                AcquirePreview(output);
                break;
            case PlayerIntent.CommitTransitionPreview:
                CommitPreview(output);
                break;
            case PlayerIntent.CancelTransitionPreview:
                CancelPreview(output);
                break;
            case PlayerIntent.ActivateD5Campaign:
                ActivateD5Campaign(output);
                break;
            case PlayerIntent.ActivateD6Campaign:
                ActivateD6Campaign(output);
                break;
            case PlayerIntent.SelectFirstD6Route: SubmitD6Route(0, output); break;
            case PlayerIntent.SelectSecondD6Route: SubmitD6Route(1, output); break;
            case PlayerIntent.CommitD6Transition: SubmitD6Transition(output); break;
            case PlayerIntent.SettleD6Transition: SettleD6Transition(output); break;
            case PlayerIntent.SaveD6Durable: SaveD6Durable(output); break;
            case PlayerIntent.LoadD6Durable: LoadD6Durable(output); break;
            case PlayerIntent.InspectD5Campaign:
                InspectD5Campaign(output);
                break;
            case PlayerIntent.SelectFirstD5Route:
                SelectD5Route(0, output);
                break;
            case PlayerIntent.SelectSecondD5Route:
                SelectD5Route(1, output);
                break;
            case PlayerIntent.TraverseD5RouteStep:
                TraverseD5RouteStep(output);
                break;
            case PlayerIntent.AcquireD5SeamPreview:
                AcquireD5SeamPreview(output);
                break;
            case PlayerIntent.CommitD5SeamPreview:
                CommitD5SeamPreview(output);
                break;
            case PlayerIntent.CancelD5SeamPreview:
                CancelD5SeamPreview(output);
                break;
            case PlayerIntent.SettleD5Transit:
                SettleD5Transit(output);
                break;
            case PlayerIntent.AdvanceOneTick:
                Advance(output);
                break;
            case PlayerIntent.TogglePause:
                paused = !paused;
                output.Add(paused ? "Paused: no automatic tick is scheduled by this diagnostic." : "Resumed: tick only advances when an input requests it.");
                break;
            case PlayerIntent.ToggleHighContrast:
                Settings = Settings.ToggleHighContrast();
                output.Add(presenter.DescribeSettings(Settings));
                break;
            case PlayerIntent.ToggleReducedMotion:
                Settings = Settings.ToggleReducedMotion();
                output.Add(presenter.DescribeSettings(Settings));
                break;
            case PlayerIntent.ToggleReducedFidelity:
                Settings = Settings.ToggleReducedFidelity();
                output.Add(presenter.DescribeSettings(Settings));
                break;
            case PlayerIntent.ToggleReducedDeceptionIntensity:
                Settings = Settings.ToggleReducedDeceptionIntensity();
                output.Add(presenter.DescribeSettings(Settings));
                break;
            case PlayerIntent.ToggleExpandedCoordinates:
                Settings = Settings.ToggleExpandedCoordinates();
                output.Add(presenter.DescribeSettings(Settings));
                break;
            case PlayerIntent.Quit:
                QuitRequested = true;
                output.Add("Quit requested. The native session will be disposed by the application.");
                break;
            default:
                output.Add(presenter.DescribeError("Unsupported player intent."));
                break;
        }

        return output;
    }

    internal IEnumerable<string> DescribeCurrentView()
    {
        ThrowIfDisposed();
        var output = new List<string>();
        RefreshView(output);
        return output;
    }

    /// <summary>
    /// Persists one native-owned resumable artifact through the native durable
    /// slot on its proven Linux host. Other hosts retain the explicitly
    /// diagnostic transport until they have an equivalent platform backend.
    /// </summary>
    internal IEnumerable<string> ExportResumableArtifact(ArtifactFileTarget target)
    {
        ThrowIfDisposed();
        D4Snapshot before = session.CopySnapshot();
        byte[] artifact = session.ExportResumableSave();
        D4Snapshot after = session.CopySnapshot();
        RequireSameSnapshot(before, after, "Native resumable export unexpectedly changed the observed simulation state.");
        if (OperatingSystem.IsLinux())
        {
            DurableSaveCommit durable = NativeDurableSaveJourney.Persist(target, artifact);
            return new[]
            {
                $"Native durable save committed transaction {durable.Commit.Transaction} in {durable.StoreDirectory} ({artifact.Length} opaque LWRS bytes; {durable.Commit.BytesWritten} synchronized protocol bytes).",
                durable.Commit.PreviousDigest == 0
                    ? "This is the first verified generation in the slot."
                    : $"The prior verified generation remains recoverable at storage digest 0x{durable.Commit.PreviousDigest:x16}.",
            };
        }

        ArtifactFileReceipt receipt = NativeArtifactFileJourney.Write(
            target, artifact, ArtifactFileKind.ResumableSave);
        return presenter.DescribeArtifactFileReceipt(receipt).ToArray();
    }

    /// <summary>
    /// Reads a bounded opaque artifact and asks the v5 session to replace its
    /// native state. Failed transport or native validation leaves presentation
    /// and canonical publication unchanged; only a successful native receipt
    /// invalidates old copied previews and queued old-tick inputs.
    /// </summary>
    internal IEnumerable<string> LoadResumableArtifact(ArtifactFileTarget target)
    {
        ThrowIfDisposed();
        D4Snapshot before = session.CopySnapshot();
        try
        {
            DurableSaveLoad? durable = null;
            byte[] artifact;
            if (OperatingSystem.IsLinux())
            {
                durable = NativeDurableSaveJourney.Load(target);
                artifact = durable.Artifact;
            }
            else
            {
                artifact = NativeArtifactFileJourney.Read(target);
            }

            PersistenceRestoreReceipt receipt = session.ReplaceFromResumableSave(artifact);
            pendingPreview = null;
            PendingPreview = null;
            intents.Clear();
            targetedIntents.Clear();

            var output = new List<string> { presenter.DescribeRestoreReceipt(receipt) };
            if (durable is not null)
            {
                output.Add($"Native AtomicStore recovery action {durable.Recovery.Action} selected verified identity 0x{durable.Load.ArtifactIdentity:x16} from {durable.StoreDirectory}.");
            }
            output.Add("Load completed through the native v5 replacement receipt; stale previews and queued old-tick input were discarded.");
            RefreshView(output);
            return output;
        }
        catch (ArenaNativeException error) when (error.Result == ArenaResult.PersistenceRejected)
        {
            D4Snapshot after = session.CopySnapshot();
            RequireSameSnapshot(before, after, "Native rejected a resumable artifact but changed the observed simulation state.");
            return new[]
            {
                "Native resumable load was rejected; the current observed snapshot and presentation state remain unchanged.",
                presenter.DescribeError(error.Message),
            };
        }
        catch (AtomicStoreNativeException error)
        {
            RequireSameSnapshot(before, session.CopySnapshot(),
                "Native durable-store load failed but changed the live simulation.");
            return new[]
            {
                "Native durable save recovery was rejected; the current observed snapshot remains unchanged.",
                presenter.DescribeError(error.Message),
            };
        }
    }

    /// <summary>
    /// Persists the exact native LWD6 wire image only from an explicitly
    /// paused D6 journey.  No UI model or projection is serialized here.
    /// </summary>
    private void SaveD6Durable(List<string> output)
    {
        if (!d6PresentationActive)
        {
            output.Add("D6 durable save is unavailable until native D6 topology admission is active.");
            return;
        }
        if (!paused)
        {
            output.Add("Pause the D6 journey before saving; durable I/O runs only as an explicit paused action.");
            return;
        }
        if (d6DurableSlot is null)
        {
            output.Add("D6 durable save has no configured slot. Start with an explicit --d6-save-slot beneath --artifact-directory.");
            return;
        }

        NativeD6SemanticPacket before = session.CopyD6SemanticPacket();
        byte[] artifact = session.ExportD6Wire();
        NativeD6SemanticPacket after = session.CopyD6SemanticPacket();
        RequireSameD6Packet(before, after, "Exporting a D6 wire image changed the live native semantic observation.");
        D6DurableSaveCommitV1 durable = D6DurableSaveJourneyV1.Persist(d6DurableSlot, artifact);
        output.Add($"Native D6 durable save committed transaction {durable.Commit.Transaction} in {durable.StoreDirectory} ({artifact.Length} opaque LWD6 bytes; canonical hash 0x{before.CanonicalHash:x16}).");
        output.Add(durable.Commit.PreviousDigest == 0
            ? "This is the first verified D6 generation in the selected slot."
            : $"The prior verified D6 generation remains recoverable at storage digest 0x{durable.Commit.PreviousDigest:x16}.");
    }

    /// <summary>
    /// Loads only by cold-admitting the native-owned LWD6 bytes into a fresh
    /// compatible handle. The live handle is neither imported into nor
    /// disposed until receipt/hash/byte-parity verification has succeeded.
    /// </summary>
    private void LoadD6Durable(List<string> output)
    {
        if (!paused)
        {
            output.Add("Pause the D6 journey before loading; durable I/O runs only as an explicit paused action.");
            return;
        }
        if (d6DurableSlot is null)
        {
            output.Add("D6 durable load has no configured slot. Start with an explicit --d6-save-slot beneath --artifact-directory.");
            return;
        }

        NativeD6SemanticPacket? beforeD6 = d6PresentationActive ? session.CopyD6SemanticPacket() : null;
        D4Snapshot? beforeD4 = beforeD6 is null ? session.CopySnapshot() : null;
        NativeArenaSession? candidate = null;
        try
        {
            D6DurableSaveLoadV1 durable = D6DurableSaveJourneyV1.Load(d6DurableSlot);
            candidate = compatibleSessionFactory();
            D6AdmissionReceiptV1 admission = candidate.ImportD6Wire(durable.Artifact);
            NativeD6SemanticPacket restored = candidate.CopyD6SemanticPacket();
            byte[] reexported = candidate.ExportD6Wire();
            if (!admission.Committed || admission.D6CanonicalHash != durable.Load.D6CanonicalHash ||
                restored.CanonicalHash != durable.Load.D6CanonicalHash ||
                !durable.Artifact.AsSpan().SequenceEqual(reexported))
            {
                throw new InvalidOperationException(
                    "Cold D6 admission did not reproduce the durable slot's native canonical identity and exact LWD6 bytes.");
            }

            NativeArenaSession old = session;
            session = candidate;
            candidate = null;
            ResetAfterD6SessionSwap();
            old.Dispose();
            output.Add($"Native D6 durable load cold-admitted verified canonical hash 0x{restored.CanonicalHash:x16} from {durable.StoreDirectory}; AtomicStore recovery action {durable.Recovery.Action} selected the current generation.");
            output.Add("The old session was retained through verification, then disposed after one atomic managed publication; old previews and queued predecessor input were discarded.");
        }
        catch (Exception error) when (error is AtomicStoreNativeException or ArenaNativeException or InvalidOperationException or
                                      IOException or UnauthorizedAccessException or ArgumentException)
        {
            candidate?.Dispose();
            if (beforeD6 is { } activeBefore)
            {
                RequireSameD6Packet(activeBefore, session.CopyD6SemanticPacket(),
                    "D6 durable load failed but changed the live native semantic observation.");
            }
            else if (beforeD4 is { } predecessorBefore)
            {
                RequireSameSnapshot(predecessorBefore, session.CopySnapshot(),
                    "D6 durable load failed but changed the predecessor native observation.");
            }
            output.Add("D6 durable load was rejected; the live session and its presentation epoch remain unchanged.");
            output.Add(presenter.DescribeError(error.Message));
        }
    }

    private void ResetAfterD6SessionSwap()
    {
        pendingPreview = null;
        PendingPreview = null;
        pendingD5SeamPreview = null;
        pendingD5TransitRouteId = 0;
        pendingD5TransitArrivalTick = 0;
        intents.Clear();
        targetedIntents.Clear();
        LastView = null;
        d5PresentationActive = false;
        d6PresentationActive = true;
        presentationEpoch = checked(presentationEpoch + 1);
    }

    /// <summary>
    /// Exports the native replay witness and executes it through an isolated
    /// native replay player. C# transports bytes and copied receipts only; it
    /// never parses the artifact or reconstructs canonical state.
    /// </summary>
    internal IEnumerable<string> ExportReplayArtifact(ArtifactFileTarget target)
    {
        ThrowIfDisposed();
        D4Snapshot before = session.CopySnapshot();
        byte[] artifact = session.ExportReplay();
        D4Snapshot after = session.CopySnapshot();
        RequireSameSnapshot(before, after, "Native replay export unexpectedly changed the observed simulation state.");
        ArtifactFileReceipt receipt = NativeArtifactFileJourney.Write(target, artifact, ArtifactFileKind.Replay);
        var output = presenter.DescribeArtifactFileReceipt(receipt).ToList();
        ReplayPlayerCapabilitiesV1 capabilities = NativeReplayPlayerSession.GetCapabilities();
        using (NativeReplayPlayerSession player = NativeReplayPlayerSession.Create(
                   artifact, out ReplayPlayerLoadReceiptV1 loaded))
        {
            ulong executed = 0;
            ulong terminalHash = loaded.TerminalCanonicalHash;
            bool terminal = loaded.Status == ReplayPlayerStatusV1.Terminal;
            while (!terminal && executed < capabilities.MaximumReplayOperations)
            {
                ReplayPlayerStepReceiptV1 step = player.Advance();
                executed++;
                terminal = step.Terminal;
                if (terminal)
                {
                    terminalHash = step.CanonicalHash;
                }
            }

            if (!terminal || terminalHash == 0 || terminalHash != loaded.TerminalCanonicalHash)
            {
                throw new InvalidOperationException(
                    "The bounded native replay player did not prove the declared terminal canonical hash.");
            }

            ReplayPlayerSnapshotV1 replaySnapshot = player.CopySnapshot();
            if (replaySnapshot.CanonicalHash != terminalHash)
            {
                throw new InvalidOperationException(
                    "The native replay player's copied terminal snapshot disagreed with its terminal receipt.");
            }

            output.Add($"Native replay playback reached terminal hash 0x{terminalHash:x16} after {executed} bounded operation(s); the player used a private native simulation and copied receipts only.");
        }

        RequireSameSnapshot(before, session.CopySnapshot(),
            "Native replay playback unexpectedly changed the live simulation.");
        return output;
    }

    /// <summary>
    /// Obtains one native-owned Safe-frame copy for a presentation consumer.
    /// Rendering is deliberately not an intent and does not advance or mutate
    /// the canonical simulation.
    /// </summary>
    internal D4SafeRgbaFrame RenderSafeFrame(D4CameraFrame camera, CancellationToken cancellationToken = default)
    {
        ThrowIfDisposed();
        return session.RenderD4SafeFrame(camera, cancellationToken);
    }

    /// <summary>
    /// Attempts the additive native v5 Scene3D presentation route.  Returning
    /// false means the native handle does not advertise that route, so the
    /// caller must retain the deterministic v3 Safe-frame consumer; no
    /// managed scene substitute is constructed.
    /// </summary>
    internal bool TryRenderScene3d(
        Scene3dRenderRequest request,
        Scene3dFrameUploadBuffer upload,
        CancellationToken cancellationToken,
        out Scene3dRenderReceipt receipt)
    {
        ThrowIfDisposed();
        if (!session.TryGetScene3dDeviceLimits(out _))
        {
            receipt = default;
            return false;
        }

        receipt = session.RenderScene3d(request, upload, cancellationToken);
        return true;
    }

    private void SubmitSemantic(SemanticAction action, List<string> output)
    {
        if (paused)
        {
            output.Add("Paused: semantic action was not submitted.");
            return;
        }

        var receipt = session.SubmitSemanticAndAdvance(action);
        AppendReceipt(receipt, output);
        RefreshView(output);
    }

    private void SubmitSemanticV4(SemanticActionV4 action, List<string> output)
    {
        if (paused)
        {
            output.Add("Paused: semantic action was not submitted.");
            return;
        }

        TickReceipt receipt = session.SubmitSemanticV4AndAdvance(action);
        AppendReceipt(receipt, output);
        RefreshView(output);
    }

    private static SemanticActionV4? ToFixedSemanticAction(PlayerIntent? intent, List<string> output)
    {
        switch (intent)
        {
            case null:
                return null;
            case PlayerIntent.MovePositiveAxis0:
                return SemanticActionV4.MovePositiveAxis0;
            case PlayerIntent.MoveNegativeAxis0:
                return SemanticActionV4.MoveNegativeAxis0;
            case PlayerIntent.UseSpectralStrike:
                return SemanticActionV4.TargetedQStrike;
            case PlayerIntent.UseRoutePulse:
                return SemanticActionV4.RoutePulse;
            case PlayerIntent.UseCausalBandage:
                return SemanticActionV4.CausalBandage;
            case PlayerIntent.CommitTransitionPreview:
                return SemanticActionV4.TransitionObservedSeam;
            case PlayerIntent.AcquireTransitionPreview:
                output.Add("Portal preview requested. The scheduled native seam action will acquire and revalidate its current preview; no presentation payload is retained.");
                return null;
            case PlayerIntent.CancelTransitionPreview:
                output.Add("No scheduled seam command was submitted; the fixed tick retains only its required native Wait.");
                return null;
            default:
                output.Add("This input is unavailable in the fixed native semantic-action contract; the fixed tick retains only its required Wait.");
                return null;
        }
    }

    private void AcquirePreview(List<string> output)
    {
        var preview = session.AcquireD4TransitionPreview();
        pendingPreview = preview;
        PendingPreview = ToView(preview);
        output.AddRange(presenter.DescribePreview(PendingPreview));
    }

    private void CommitPreview(List<string> output)
    {
        if (paused)
        {
            output.Add("Paused: transition was not submitted.");
            return;
        }

        if (pendingPreview is null || PendingPreview is null || !PendingPreview.Ready)
        {
            output.Add(presenter.DescribeError("No ready transition preview is held. Acquire one with P."));
            return;
        }

        // The opaque copied receipt is passed straight back to native. The UI
        // neither creates nor modifies transition payloads.
        var receipt = session.SubmitTransitionAndAdvance(pendingPreview);
        pendingPreview = null;
        PendingPreview = null;
        AppendReceipt(receipt, output);
        RefreshView(output);
    }

    private void CancelPreview(List<string> output)
    {
        // Cancellation is deliberately local: it must submit no command and
        // therefore cannot mutate canonical state.
        if (pendingPreview is null)
        {
            output.Add("No transition preview was held; no simulation command was sent.");
            return;
        }

        pendingPreview = null;
        PendingPreview = null;
        output.Add("Transition preview cancelled locally; no simulation command was sent.");
    }

    /// <summary>
    /// Performs the explicit native same-handle campaign boundary. Native
    /// receives the current D4 hash guard and remains the only authority
    /// that can attest completion and publish D5. The inactive D5 observation
    /// intentionally discloses no completion digest, so managed code must not
    /// infer readiness. This action has no D4 fixed-tick equivalent.
    /// </summary>
    private void ActivateD5Campaign(List<string> output)
    {
        if (paused)
        {
            output.Add("Paused: D5 campaign entry was not requested.");
            return;
        }

        D5CampaignSnapshotV7 before = session.CopyD5CampaignSnapshot();
        if (before.D5Active)
        {
            output.Add("D5 campaign entry is unavailable: this native handle is already active in D5. No cutover request or simulation command was sent.");
            return;
        }

        // The D4 source guard comes from the current native snapshot. It is
        // never cached in the view layer; an intervening native change returns
        // an explicit stale receipt rather than a managed retry or mutation.
        D4Snapshot source = session.CopySnapshot();
        D5CutoverReceiptV7 receipt = session.CutOverToD5(source.CanonicalHash);
        output.Add($"Native D4-to-D5 cutover receipt: status {receipt.Status}; campaign phase {receipt.CampaignPhase}; source D4 canonical hash {receipt.SourceD4CanonicalHash:X16}; campaign hash {receipt.CampaignHash:X16}; D4 anchor digest {receipt.D4AnchorDigest:X16}; D5 canonical head {receipt.D5CanonicalHead:X16}; committed {receipt.CutoverCommitted}.");
        if (!receipt.CutoverCommitted)
        {
            output.Add("D5 campaign entry was rejected by the native same-handle boundary; no managed D5 state, route, or completion was created.");
            return;
        }

        d5PresentationActive = true;
        output.Add("D5 presentation mode is active: D4 fixed ticks and D4 render requests are disabled; native D5 disclosures remain available.");
        InspectD5Campaign(output);
    }

    private bool RequireD5Mode(List<string> output)
    {
        if (!d5PresentationActive || d6PresentationActive)
        {
            output.Add(presenter.DescribeError("This D5 control is unavailable until native same-handle D5 activation commits. No simulation command was sent."));
            return false;
        }
        if (paused)
        {
            output.Add("Paused: the native D5 preview or intent was not requested.");
            return false;
        }
        return true;
    }

    private void ActivateD6Campaign(List<string> output)
    {
        if (!d5PresentationActive || d6PresentationActive)
        {
            output.Add("D6 entry requires an active completed native D5 campaign and cannot be repeated.");
            return;
        }
        D5CampaignSnapshotV7 campaign = session.CopyD5CampaignSnapshot();
        if (!campaign.ObjectiveComplete)
        {
            output.Add("D6 entry is unavailable until the native D5 objective is complete; no trust request was sent.");
            return;
        }
        D6AdmissionReceiptV1 receipt;
        try
        {
            receipt = session.CutOverToD6(campaign.CampaignHash);
        }
        catch (ArenaNativeException error) when (error.Result is ArenaResult.D6Cancelled or
            ArenaResult.D6D5Required or ArenaResult.D6D5ObjectiveRequired or ArenaResult.D6Stale or
            ArenaResult.D6AlreadyActive or ArenaResult.D6AdmissionRejected or
            ArenaResult.D6PersistenceUnavailable or ArenaResult.D6PersistenceRejected)
        {
            output.Add($"Native D6 product admission rejected atomically ({error.Result}); the completed D5 campaign remains active.");
            return;
        }
        d6PresentationActive = true;
        d5PresentationActive = false;
        output.Add($"Native D6 product admission committed at tick {receipt.SampledTick}; canonical hash {receipt.D6CanonicalHash:X16}. Traversal energy, cooldown, and arrival timing are canonical; combat and threat risk remain unresolved.");
    }

    private void SubmitD6Route(int index, List<string> output)
    {
        NativeD6SemanticPacket packet = session.CopyD6SemanticPacket();
        D6RouteSemanticFact route = packet.Routes[index];
        D6IntentReceiptV1 receipt = session.SubmitD6Intent(D6IntentKindV1.SelectRoute, route.RouteId, 0,
            packet.CanonicalHead, 0);
        output.Add($"Native D6 route intent: {receipt.Status}; committed {receipt.Committed}; head {receipt.CanonicalHead:X16}.");
    }

    private void SubmitD6Transition(List<string> output)
    {
        NativeD6SemanticPacket packet = session.CopyD6SemanticPacket();
        D6CurrentTransitionSemanticFact transition = packet.CurrentTransition;
        D6IntentReceiptV1 receipt = session.SubmitD6Intent(D6IntentKindV1.CommitTransition,
            transition.RouteId, transition.TransitionId, packet.CanonicalHead, packet.Tick);
        output.Add($"Native D6 transition intent: {receipt.Status}; committed {receipt.Committed}; head {receipt.CanonicalHead:X16}.");
    }

    private void SettleD6Transition(List<string> output)
    {
        NativeD6SemanticPacket packet = session.CopyD6SemanticPacket();
        D6IntentReceiptV1 receipt;
        if (packet.PendingTransit.TransitId != 0)
        {
            receipt = session.SubmitD6Intent(D6IntentKindV1.SettleTransition,
                packet.SelectedRouteId, 0, packet.CanonicalHead, packet.PendingTransit.ArrivalTick);
            output.Add($"Native D6 settle intent: {receipt.Status}; committed {receipt.Committed}; tick {receipt.CommittedTick}.");
            return;
        }
        if (packet.CooldownUntilTick > packet.Tick)
        {
            receipt = session.SubmitD6Intent(D6IntentKindV1.AdvanceToCooldown,
                0, 0, packet.CanonicalHead, packet.CooldownUntilTick);
            output.Add($"Native D6 cooldown advance: {receipt.Status}; committed {receipt.Committed}; tick {receipt.CommittedTick}.");
            return;
        }
        output.Add("No D6 transit is pending and the canonical traversal cooldown is already ready.");
    }

    private void SelectD5Route(int index, List<string> output)
    {
        if (!RequireD5Mode(output)) return;
        D5ConsequenceV1 consequence = session.CopyD5Consequence();
        if (consequence.Choice == D5AftermathChoiceV1.Unresolved)
        {
            D5DeceptionV1 deception = session.CopyD5Deception();
            if (deception.Phase == D5RevelationPhaseV1.AwaitingConfrontation)
            {
                if (Settings.ReducedDeceptionIntensity)
                {
                    output.Add($"Reduced-deception summary: an unverified account concealed downstream harm and provenance (claim {deception.PresentedClaimEvidenceId:X16}).");
                    output.Add($"A harmed faction provides source-bound counterevidence {deception.RevelationEvidenceId:X16} for event {deception.TruthEventId:X16}. Depiction is reduced; the people harmed, evidence, and accountability are unchanged.");
                }
                else
                {
                    output.Add($"A Kindly Null false-witness presents your D4 victory as clean while withholding downstream victims and provenance (claim {deception.PresentedClaimEvidenceId:X16}; confidence {deception.DeceiverBeliefConfidenceBasisPoints / 100.0:F0}%). Its broken-seal warning marks the account as tempting, not trusted.");
                    output.Add($"A harmed Gloam Concord witness seeks you out with causal trace {deception.RevelationEvidenceId:X16}, tied to event {deception.TruthEventId:X16}. Their testimony does not grant omniscience, but it exposes the people the first account concealed and gives you evidence you can inspect.");
                }
                D5ConfrontationReceiptV1 confrontation = session.ConfrontD5Deception(
                    deception.CampaignHash, deception.EvidenceChainHead);
                output.Add($"Native D5 confrontation receipt: {confrontation.Status}; committed {confrontation.Committed}; evidence {confrontation.AvailableEvidenceCount}/2; head {confrontation.EvidenceChainHead:X16}.");
                AppendD5Accountability(session.CopyD5Deception(), output);
                output.Add(Settings.ReducedDeceptionIntensity
                    ? "Now choose: Left preserves the witness record; Right seals it. Both retain the disclosed harm, and the second makes recovery harder."
                    : "Now choose: Left binds the witness and preserves the record; Right seals the wake, accepts the Kindly Null's temptation, and makes later recovery harder.");
                return;
            }
            D5AftermathChoiceV1 choice = index == 0
                ? D5AftermathChoiceV1.BindWitness
                : D5AftermathChoiceV1.SealWake;
            output.Add(index == 0
                ? "Bind Witness accepts the confrontation, preserves the causal record, and opens the recovery route."
                : Settings.ReducedDeceptionIntensity
                    ? "Seal Wake preserves the disclosed harm in canonical evidence but makes recovery harder and records your complicity."
                    : "Seal Wake accepts the Kindly Null's temptation: the harmed remain named in canonical evidence, but recovery becomes harder and the faction remembers your complicity. This is a moral choice, not a harmless route shortcut.");
            D5AftermathReceiptV1 aftermath = session.ChooseD5Aftermath(
                choice, consequence.CampaignHash, consequence.ConsequenceHead);
            output.Add($"Native D5 aftermath receipt: {aftermath.Status}; committed {aftermath.Committed}; choice {aftermath.Choice}; route condition {aftermath.RouteCondition}; affected faction {aftermath.AffectedFactionContentId:X16}; stewardship {aftermath.AffectedFactionStewardshipDelta:+#;-#;0}; causal scar {aftermath.AffectedScarEventId:X16}.");
            AppendD5Accountability(session.CopyD5Deception(), output);
            InspectD5Campaign(output);
            output.Add("Press the same route control once more to enter the one route now permitted by that irreversible aftermath.");
            return;
        }
        IReadOnlyList<D5RoutePreviewV7> routes = session.CopyD5RoutePreviews();
        if (index >= routes.Count || !routes[index].Ready)
        {
            output.Add(presenter.DescribeError("The requested native D5 route is not ready. No route was selected."));
            return;
        }
        D5RoutePreviewV7 route = routes[index];
        D5IntentReceiptV7 receipt = session.SubmitD5Intent(D5IntentKindV7.SelectRoute, route.RouteId, 0, route.AuthorityHead);
        output.Add(presenter.DescribeD5IntentReceipt(receipt));
        if (receipt.Committed) InspectD5Campaign(output);
    }

    private void AppendD5Accountability(D5DeceptionV1 deception,
        List<string> output)
    {
        output.Add("Plural accountability — no universal good/evil score; each line is one bounded observer's appraisal of the same canonical event:");
        foreach (D5AccountabilityPerspectiveV1 view in deception.AccountabilityPerspectives)
        {
            string observer = view.Observer switch
            {
                D5AccountabilityObserverV1.Player => "Wayfarer self-account",
                D5AccountabilityObserverV1.DeceiverFaction => "Kindly Null claim network",
                D5AccountabilityObserverV1.HarmedFaction => "Gloam Concord",
                D5AccountabilityObserverV1.HarmedActor => "harmed survivor",
                _ => "unknown observer",
            };
            if (Settings.ReducedDeceptionIntensity)
            {
                output.Add($"  {observer}: confidence {view.ConfidenceBasisPoints / 100.0:F0}%; obligation {view.Obligation:+#;-#;0}, complicity {view.Complicity:+#;-#;0}, repair {view.Repair:+#;-#;0}.");
            }
            else
            {
                output.Add($"  {observer}: trust {view.Trust:+#;-#;0}, fear {view.Fear:+#;-#;0}, obligation {view.Obligation:+#;-#;0}, grief {view.Grief:+#;-#;0}, legitimacy {view.Legitimacy:+#;-#;0}, complicity {view.Complicity:+#;-#;0}, repair {view.Repair:+#;-#;0}; confidence {view.ConfidenceBasisPoints / 100.0:F0}%.");
            }
        }
    }

    private void TraverseD5RouteStep(List<string> output)
    {
        if (!RequireD5Mode(output)) return;
        D5CampaignSnapshotV7 campaign = session.CopyD5CampaignSnapshot();
        if (campaign.SelectedRouteId == 0)
        {
            output.Add(presenter.DescribeError("Select one disclosed D5 route with Left or Right before traversing. No simulation command was sent."));
            return;
        }
        D5RouteStepPreviewV7 step = session.AcquireD5RouteStepPreview(campaign.SelectedRouteId, campaign.NextRouteStep);
        output.Add(presenter.DescribeD5RouteStep(step));
        D5IntentReceiptV7 receipt = session.SubmitD5RouteStep(step);
        output.Add(presenter.DescribeD5IntentReceipt(receipt));
        if (receipt.Committed) InspectD5Campaign(output);
    }

    private void AcquireD5SeamPreview(List<string> output)
    {
        if (!RequireD5Mode(output)) return;
        D5CampaignSnapshotV7 campaign = session.CopyD5CampaignSnapshot();
        if (campaign.SelectedRouteId == 0)
        {
            output.Add(presenter.DescribeError("Select one disclosed D5 route before acquiring its seam preview. No simulation command was sent."));
            return;
        }
        try
        {
            pendingD5SeamPreview = session.AcquireD5SeamPreview(campaign.SelectedRouteId);
            output.Add(presenter.DescribeD5SeamPreview(pendingD5SeamPreview));
        }
        catch (InvalidOperationException error)
        {
            output.Add(presenter.DescribeError($"Native D5 seam preview is unavailable: {error.Message} No simulation command was sent."));
        }
    }

    private void CommitD5SeamPreview(List<string> output)
    {
        if (!RequireD5Mode(output)) return;
        if (pendingD5SeamPreview is null)
        {
            output.Add(presenter.DescribeError("No exact native D5 seam preview is held. Acquire one with P."));
            return;
        }
        D5SeamPreviewV7 preview = pendingD5SeamPreview;
        D5IntentReceiptV7 receipt = session.SubmitD5Intent(D5IntentKindV7.CommitSeam, preview.RouteId,
            preview.SeamId, preview.AuthorityHead, preview.ObservationTick, preview);
        output.Add(presenter.DescribeD5IntentReceipt(receipt));
        if (receipt.Committed)
        {
            pendingD5SeamPreview = null;
            pendingD5TransitRouteId = preview.RouteId;
            pendingD5TransitArrivalTick = preview.ArrivalTick;
            InspectD5Campaign(output);
        }
    }

    private void CancelD5SeamPreview(List<string> output)
    {
        if (!RequireD5Mode(output)) return;
        if (pendingD5SeamPreview is null)
        {
            output.Add("No D5 seam preview was held; no simulation command was sent.");
            return;
        }
        pendingD5SeamPreview = null;
        output.Add("D5 seam preview cancelled locally; no simulation command was sent.");
    }

    private void SettleD5Transit(List<string> output)
    {
        if (!RequireD5Mode(output)) return;
        if (pendingD5TransitRouteId == 0 || pendingD5TransitArrivalTick == 0)
        {
            output.Add(presenter.DescribeError("No native-issued D5 seam arrival is held for settlement. No simulation command was sent."));
            return;
        }
        D5CampaignSnapshotV7 campaign = session.CopyD5CampaignSnapshot();
        D5IntentReceiptV7 receipt = session.SubmitD5Intent(D5IntentKindV7.SettleTransit, pendingD5TransitRouteId,
            0, campaign.CanonicalHead, pendingD5TransitArrivalTick);
        output.Add(presenter.DescribeD5IntentReceipt(receipt));
        if (receipt.Committed)
        {
            pendingD5TransitRouteId = 0;
            pendingD5TransitArrivalTick = 0;
            InspectD5Campaign(output);
        }
    }

    /// <summary>
    /// Accessibility/reduced-fidelity D5 disclosure. It only copies the
    /// current native campaign state; inspecting it neither queues nor
    /// advances simulation work, and cannot enact a cutover or route step.
    /// </summary>
    private void InspectD5Campaign(List<string> output)
    {
        D5CampaignSnapshotV7 campaign = session.CopyD5CampaignSnapshot();
        output.AddRange(presenter.DescribeD5Campaign(campaign));
        if (!campaign.D5Active)
        {
            output.Add("D5 is not active. The native completion and same-handle cutover boundary remain the only activation authority.");
            return;
        }

        D5ConsequenceV1 consequence = session.CopyD5Consequence();
        if (consequence.Choice == D5AftermathChoiceV1.Unresolved)
        {
            output.Add("Confrontation pending: another faction has challenged the story you were given about the D4 victory. Both D5 routes remain locked until you decide whether to bind the witness (Left) or seal the wake (Right).");
            output.Add($"The native continuity record currently binds {consequence.RosterCount} actors, {consequence.FactionCount} factions, and {consequence.ScarCount} causal scar(s); no route choice can erase that source history.");
        }
        else
        {
            output.Add($"Aftermath {consequence.Choice}: {consequence.RouteCondition}; recovery route available {consequence.RecoveryRouteAvailable}. Actor {consequence.AffectedActorUniverseGeneration}:{consequence.AffectedActorSpawnSerial}, faction {consequence.AffectedFactionContentId:X16} (stewardship {consequence.AffectedFactionStewardshipDelta:+#;-#;0}), and causal scar {consequence.AffectedScarEventId:X16} remain bound to consequence digest {consequence.ConsequenceDigest:X16}.");
        }

        try
        {
            output.AddRange(presenter.DescribeD5Routes(session.CopyD5RoutePreviews()));
        }
        catch (ArenaNativeException error) when (error.Result == ArenaResult.D5NotActive)
        {
            output.Add(presenter.DescribeError("Native campaign activation changed while D5 routes were being copied; no route was selected."));
        }
    }

    private void Advance(List<string> output)
    {
        if (paused)
        {
            output.Add("Paused: tick was not advanced.");
            return;
        }

        var receipt = session.AdvanceOneTick();
        AppendReceipt(receipt, output);
        RefreshView(output);
    }

    private void AppendReceipt(TickReceipt receipt, List<string> output) =>
        output.Add(presenter.DescribeReceipt(
            receipt.CommittedTick,
            receipt.CanonicalHash,
            receipt.Committed,
            receipt.CommandRejection,
            receipt.D4Rejection));

    private static string DescribeLiveEchoAiTick(LiveGhostAiTickReceiptV6 receipt, ulong targetTick)
    {
        if (!receipt.Tick.Committed)
        {
            return receipt.Status == LiveGhostAiTickStatusV6.TickRejected && receipt.UsedPolicyCommand
                ? $"Native resident Echo policy {receipt.PolicyIdentity:X16} supplied a bounded candidate for fixed tick {targetTick}, but normal simulation admission rejected the complete batch."
                : receipt.Status == LiveGhostAiTickStatusV6.TickRejected && receipt.UsedWaitFallback
                    ? $"Native resident Echo Wait fallback reached normal simulation admission for fixed tick {targetTick}, but the complete batch was rejected."
                    : $"Native resident Echo fixed-tick preflight returned {receipt.Status}; no canonical tick was committed.";
        }

        return receipt.UsedPolicyCommand
            ? $"Native resident Echo policy {receipt.PolicyIdentity:X16} joined fixed tick {targetTick} after {receipt.OperationsExamined} bounded operations."
            : "Native resident Echo policy used its identity-bound Wait fallback for fixed tick " + targetTick + ".";
    }

    private static void RequireSameSnapshot(D4Snapshot expected, D4Snapshot actual, string message)
    {
        if (expected.Tick != actual.Tick || expected.CanonicalHash != actual.CanonicalHash)
        {
            throw new InvalidOperationException(message);
        }
    }

    private static void RequireSameD6Packet(NativeD6SemanticPacket expected, NativeD6SemanticPacket actual, string message)
    {
        if (expected.SourceGeneration != actual.SourceGeneration || expected.Tick != actual.Tick ||
            expected.CanonicalHash != actual.CanonicalHash)
        {
            throw new InvalidOperationException(message);
        }
    }

    private void RefreshView(List<string> output)
    {
        var snapshot = session.CopySnapshot();
        var projection = session.CopyD4Projection();
        if (snapshot.Tick != projection.ObservationTick || snapshot.CanonicalHash != projection.CanonicalHash ||
            snapshot.Dimension != projection.Dimension)
        {
            output.Add(presenter.DescribeError("Native observation/projection stamps disagreed; the frame was discarded."));
            return;
        }

        LastView = new PlayerView(
            snapshot.Tick,
            snapshot.CanonicalHash,
            snapshot.Dimension,
            snapshot.PlayerPhase,
            snapshot.PlayerAxes[0], snapshot.PlayerAxes[1], snapshot.PlayerAxes[2], snapshot.PlayerAxes[3],
            snapshot.GhostAxes[0], snapshot.GhostAxes[1], snapshot.GhostAxes[2], snapshot.GhostAxes[3],
            snapshot.GhostVitalityMilliunits,
            snapshot.GhostStatusCount,
            snapshot.CombatEventCount,
            snapshot.CausalEventCount,
            snapshot.DisclosureFlags,
            snapshot.UniverseTicks,
            snapshot.ProperSubticks,
            snapshot.LastCausalObservationTick,
            projection.VisibleActorCount,
            projection.PlayerSpatialAxes[0], projection.PlayerSpatialAxes[1], projection.PlayerSpatialAxes[2],
            projection.PlayerHiddenAxis,
            projection.GhostSpatialAxes[0], projection.GhostSpatialAxes[1], projection.GhostSpatialAxes[2],
            projection.GhostHiddenAxis);
        output.AddRange(presenter.DescribeView(LastView, Settings));
        if (session.UsesMixedSevenProfile)
            output.AddRange(presenter.DescribeMixedSeven(session.CopyMixedSevenSemanticSnapshot()));
    }

    private static PreviewView ToView(D4TransitionPreview preview) => new(
        preview.Ready,
        preview.ObservationTick,
        preview.CanonicalHash,
        preview.SeamId,
        preview.ExpiresAtTick,
        preview.ArrivalTick,
        preview.DestinationAxes[0], preview.DestinationAxes[1], preview.DestinationAxes[2], preview.DestinationAxes[3],
        preview.Dimension,
        preview.PlayerPhase);

    private void ThrowIfDisposed()
    {
        ObjectDisposedException.ThrowIf(disposed, this);
    }

    public void Dispose()
    {
        if (disposed)
        {
            return;
        }

        disposed = true;
        pendingPreview = null;
        PendingPreview = null;
        session.Dispose();
    }

    private readonly record struct TargetedPlayerIntent(PlayerIntent Intent, ulong TargetTick);
}

/// <summary>
/// Result of one managed fixed-clock submission.  The receipt-derived outcome
/// lets the presentation scheduler acknowledge only committed native targets.
/// </summary>
internal sealed record FixedTickSubmission(
    ulong TargetTick,
    bool Committed,
    ulong ObservedTick,
    IReadOnlyList<string> Messages)
{
    internal static FixedTickSubmission NotSubmitted(
        ulong targetTick, ulong observedTick, IReadOnlyList<string> messages) =>
        new(targetTick, false, observedTick, messages);
}
