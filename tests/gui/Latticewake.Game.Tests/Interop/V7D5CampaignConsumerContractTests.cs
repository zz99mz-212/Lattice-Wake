using System.Reflection;
using Latticewake.Game.Interop;
using Latticewake.Game.Presentation.D5;
using Latticewake.Game.Presentation.D6;

namespace Latticewake.Game.Tests.Interop;

/// <summary>
/// Managed evidence for the public same-handle v7 boundary. The optional
/// production lane reaches D5 through real D4 player/Echo ticks; it does not
/// fabricate a completion receipt, product-world witness, route step, or
/// fifth-axis coordinate in C#.
/// </summary>
public static class V7D5CampaignConsumerContractTests
{
    public static void Run()
    {
        IncompleteCancelledAndStaleCutoversAreAtomic();
        ExerciseConfiguredProductionCutoverIfPresent();
    }

    private static void IncompleteCancelledAndStaleCutoversAreAtomic()
    {
        using var session = NativeArenaSession.CreateD4(Configuration(7101, 0x7101));
        D4Snapshot before = session.CopySnapshot();
        D5CampaignSnapshotV7 campaign = session.CopyD5CampaignSnapshot();
        Expect(!campaign.D5Active && campaign.Axes.Count == 5,
            "the v7 campaign copy must disclose a bounded five-axis shape without activating D5");

        D5CutoverReceiptV7 cancelled = session.CutOverToD5(before.CanonicalHash, cancellationRequested: true);
        Expect(cancelled.Status == D5CutoverStatusV7.Cancelled && !cancelled.CutoverCommitted,
            "a v7 cancellation must return its explicit no-cutover receipt");
        ExpectSameSnapshot(before, session.CopySnapshot(),
            "a cancelled v7 cutover must preserve the D4 native authority");

        D5CutoverReceiptV7 stale = session.CutOverToD5(before.CanonicalHash ^ 1UL);
        Expect(stale.Status == D5CutoverStatusV7.StaleCanonicalHash && !stale.CutoverCommitted,
            "a stale v7 D4 source guard must reject before a campaign handoff");
        ExpectSameSnapshot(before, session.CopySnapshot(),
            "a stale v7 cutover must preserve the D4 native authority");

        D5CutoverReceiptV7 incomplete = session.CutOverToD5(before.CanonicalHash);
        Expect(incomplete.Status == D5CutoverStatusV7.CompletionRequired && !incomplete.CutoverCommitted,
            "an uncompleted D4 session must not publish D5 authority");
        ExpectSameSnapshot(before, session.CopySnapshot(),
            "an incomplete v7 cutover must preserve the D4 native authority");

        ExpectThrows<ArenaNativeException>(() => session.CopyD5RoutePreviews(),
            "D5 route previews must fail closed before native campaign activation");
        ExpectThrows<ArenaNativeException>(() => session.CopyD5Consequence(),
            "D5 consequence disclosure must fail closed before native campaign activation");
        ExpectThrows<ArenaNativeException>(() => session.CopyD5SemanticProjection(),
            "the semantic D5 projection must remain unpublished before campaign activation");
        ExpectSameSnapshot(before, session.CopySnapshot(),
            "a not-active D5 route query must not mutate D4 authority");
        session.Dispose();
        ExpectThrows<ObjectDisposedException>(() => session.CopyD5SemanticProjection(),
            "a disposed handle must reject the D5 semantic projection before native invocation");
    }

    private static void ExerciseConfiguredProductionCutoverIfPresent()
    {
        string? contentRoot = Environment.GetEnvironmentVariable("LATTICEWAKE_CONTENT_ROOT");
        if (string.IsNullOrWhiteSpace(contentRoot))
        {
            return;
        }

        D4SessionConfiguration configuration = Configuration(7102, 0x7102);
        using NativeArenaSession session = NativeArenaSession.CreateProductionD4(
            new D4ProductionBootstrapConfiguration(contentRoot, configuration));
        CompleteD4ThroughPublicPlayerAndEchoTicks(session);
        D4Snapshot completed = session.CopySnapshot();
        D5CutoverReceiptV7 cutover = session.CutOverToD5(completed.CanonicalHash);
        Expect(cutover.Status == D5CutoverStatusV7.CutOver && cutover.CutoverCommitted,
            "the completed D4 production handle must cut over to D5 in place");

        D5CampaignSnapshotV7 campaign = session.CopyD5CampaignSnapshot();
        Expect(campaign.D5Active && campaign.CampaignHash == cutover.CampaignHash &&
               campaign.CanonicalHead == cutover.D5CanonicalHead && campaign.Axes.Count == 5,
            "the same handle must publish one stamped, five-axis D5 campaign copy after cutover");
        D5ConsequenceV1 unresolved = session.CopyD5Consequence();
        IReadOnlyList<D5RoutePreviewV7> lockedRoutes = session.CopyD5RoutePreviews();
        Expect(unresolved.Choice == D5AftermathChoiceV1.Unresolved &&
               unresolved.RouteCondition == D5RouteConditionV1.LockedPendingAftermath &&
               !unresolved.RecoveryRouteAvailable && lockedRoutes.All(route => !route.Ready),
            "D5 must expose its unresolved confrontation and lock both routes before an explicit choice");
        D5DeceptionV1 presented = session.CopyD5Deception();
        Expect(presented.AccountabilityPerspectives.Count == 2 &&
               presented.AccountabilityPerspectives[0].Observer == D5AccountabilityObserverV1.Player &&
               presented.AccountabilityPerspectives[1].Observer == D5AccountabilityObserverV1.DeceiverFaction,
            "the pre-confrontation copy must omit harmed observers whose evidence is not yet available");
        D5ConfrontationReceiptV1 confrontation = session.ConfrontD5Deception(
            presented.CampaignHash, presented.EvidenceChainHead);
        D5DeceptionV1 confronted = session.CopyD5Deception();
        unresolved = session.CopyD5Consequence();
        D5AftermathReceiptV1 aftermath = session.ChooseD5Aftermath(
            D5AftermathChoiceV1.BindWitness, unresolved.CampaignHash,
            unresolved.ConsequenceHead);
        D5ConsequenceV1 selectedAftermath = session.CopyD5Consequence();
        D5DeceptionV1 repaired = session.CopyD5Deception();
        Expect(confrontation.Committed && presented.AvailableEvidenceCount == 1 &&
               confrontation.AvailableEvidenceCount == 2 &&
               confronted.AccountabilityPerspectives.Count == 4 &&
               confronted.AccountabilityPerspectives[2].Observer == D5AccountabilityObserverV1.HarmedFaction &&
               confronted.AccountabilityPerspectives[2].Complicity == 70 &&
               confronted.AccountabilityPerspectives[3].Observer == D5AccountabilityObserverV1.HarmedActor &&
               aftermath.Committed && aftermath.Status == D5ConsequenceStatusV1.Selected &&
               selectedAftermath.Choice == D5AftermathChoiceV1.BindWitness &&
               selectedAftermath.RouteCondition == D5RouteConditionV1.ConcordAvailable &&
               selectedAftermath.RecoveryRouteAvailable &&
               selectedAftermath.AffectedFactionStewardshipDelta == 1 &&
               selectedAftermath.AffectedScarEventId != 0 &&
               repaired.AccountabilityPerspectives[0].Repair == 70 &&
               repaired.AccountabilityPerspectives[1].Legitimacy == -40 &&
               repaired.AccountabilityPerspectives[2].Trust == 30 &&
               repaired.AccountabilityPerspectives[3].Grief == 80,
            "Bind Witness must publish exact actor, faction, scar, route, and plural accountability consequences");
        campaign = session.CopyD5CampaignSnapshot();
        D5SemanticProjectionV1 semantic = session.CopyD5SemanticProjection();
        Expect(semantic.CampaignHash == campaign.CampaignHash &&
               semantic.D5AuthorityHead == campaign.CanonicalHead && semantic.Tick == campaign.Tick &&
               semantic.Axes.Count == 5 && semantic.Axes[4].HiddenIn3dProjection &&
               semantic.Axes[4].Role == 2 && semantic.Routes.Count == 2 &&
               semantic.DimensionCue.Text != 0 && semantic.DimensionCue.Shape != 0 &&
               semantic.DimensionCue.Tone != 0 && semantic.DimensionCue.Haptic != 0,
            "the public D5 projection must copy one stamped, multimodal five-axis semantic view");
        CopyToSemanticRasterChainReusesWarmStorage(session);
        IReadOnlyList<D5RoutePreviewV7> routes = session.CopyD5RoutePreviews();
        Expect(routes.Count == 2 && routes[0].Ready && !routes[1].Ready &&
               routes[0].RequiredHiddenAxis == 4,
            "Bind Witness must disclose only its native x5-aware Concord route");

        D5RoutePreviewV7 selected = routes[0];
        D5IntentReceiptV7 select = session.SubmitD5Intent(
            D5IntentKindV7.SelectRoute, selected.RouteId, transitionId: 0,
            authorityHead: selected.AuthorityHead);
        Expect(select.Status == D5IntentStatusV7.Committed && select.Committed,
            "the player must be able to select a disclosed D5 route through the v7 same-handle intent boundary");

        D5CampaignSnapshotV7 afterSelect = session.CopyD5CampaignSnapshot();
        Expect(afterSelect.SelectedRouteId == selected.RouteId && afterSelect.CanonicalHead == select.CanonicalHead,
            "the selected-route observation must be copied from the post-intent native campaign head");

        D5RouteStepPreviewV7 step = session.AcquireD5RouteStepPreview(selected.RouteId, afterSelect.NextRouteStep);
        Expect(step.Ready && step.StepKind == D5RouteStepKindV7.OrdinaryEdge &&
               step.AuthorityHead == afterSelect.CanonicalHead && step.TransitionId != 0,
            "the selected route must disclose only its exact current native ordinary edge");
        D5IntentReceiptV7 traversed = session.SubmitD5RouteStep(step);
        Expect(traversed.Status == D5IntentStatusV7.Committed && traversed.Committed,
            "the player must traverse the exact native-issued ordinary D5 edge without synthesizing a transition");

        D5CampaignSnapshotV7 atSeam = session.CopyD5CampaignSnapshot();
        D5SeamPreviewV7 tampered = session.AcquireD5SeamPreview(selected.RouteId);
        TamperD5SeamDestinationAxis(tampered);
        ExpectNativeResult(ArenaResult.D5PreviewTampered, () => session.SubmitD5Intent(
            D5IntentKindV7.CommitSeam, tampered.RouteId, tampered.SeamId, tampered.AuthorityHead,
            tampered.ObservationTick, tampered),
            "a tampered copied seam preview must be rejected by native v7 validation");
        ExpectSameCampaign(atSeam, session.CopyD5CampaignSnapshot(),
            "a tampered D5 seam preview must leave the campaign head unchanged");

        D5SeamPreviewV7 exact = session.AcquireD5SeamPreview(selected.RouteId);
        D5IntentReceiptV7 committed = session.SubmitD5Intent(
            D5IntentKindV7.CommitSeam, exact.RouteId, exact.SeamId, exact.AuthorityHead,
            exact.ObservationTick, exact);
        Expect(committed.Status == D5IntentStatusV7.Committed && committed.Committed,
            "the exact native-issued seam preview must commit after the ordinary route edge");

        D5CampaignSnapshotV7 inTransit = session.CopyD5CampaignSnapshot();
        ExpectNativeResult(ArenaResult.D5PreviewStale, () => session.SubmitD5Intent(
            D5IntentKindV7.CommitSeam, exact.RouteId, exact.SeamId, exact.AuthorityHead,
            exact.ObservationTick, exact),
            "a seam preview retained across a committed transit must reject as stale");
        ExpectSameCampaign(inTransit, session.CopyD5CampaignSnapshot(),
            "a stale D5 seam preview must leave the transit campaign head unchanged");

        D5IntentReceiptV7 settled = session.SubmitD5Intent(
            D5IntentKindV7.SettleTransit, selected.RouteId, transitionId: 0,
            authorityHead: inTransit.CanonicalHead, targetTick: exact.ArrivalTick);
        Expect(settled.Status == D5IntentStatusV7.Committed && settled.Committed,
            "the native-declared D5 seam arrival tick must settle transit through the same handle");
        D5CampaignSnapshotV7 complete = session.CopyD5CampaignSnapshot();
        Expect(complete.ObjectiveComplete && complete.Axes[4] == 1,
            "the full v7 player journey must complete D5 at the declared x5=1 consequence");
        D6AdmissionReceiptV1 d6 = session.CutOverToD6(complete.CampaignHash);
        Expect(d6.Committed && d6.PredecessorCampaignHash == complete.CampaignHash && d6.D6CanonicalHash != 0,
            "managed D6 activation must consume the native product-trust boundary without caller trust material");
        NativeD6SemanticPacket packet = session.CopyD6SemanticPacket();
        var d6Adapter = new D6SemanticPresentationAdapter();
        var d6Rasterizer = new D6SemanticFrameRasterizer();
        Expect(packet.CanonicalHash == d6.D6CanonicalHash && packet.Axes.Count == 6 && packet.Routes.Count == 2 &&
               d6Adapter.Update(packet, D6SemanticPresentationOptions.Default) == D6SemanticPresentationStatus.Presented,
            "the same managed handle must expose the exact six-axis topology packet after product admission");
        D6SemanticRgbaFrame d6Frame = d6Rasterizer.Rasterize(d6Adapter.Frame);
        _ = session.CopyD6SemanticPacket(); // warm layout/marshalling path
        long d6Before = GC.GetAllocatedBytesForCurrentThread();
        for (int index = 0; index < 16; index++)
            Expect(ReferenceEquals(packet, session.CopyD6SemanticPacket()) &&
                   d6Adapter.Update(packet, D6SemanticPresentationOptions.Default) == D6SemanticPresentationStatus.Presented &&
                   ReferenceEquals(d6Frame, d6Rasterizer.Rasterize(d6Adapter.Frame)),
                "warm D6 copy-to-raster must reuse its fixed observation and pixel storage");
        Expect(GC.GetAllocatedBytesForCurrentThread() - d6Before == 0,
            "the real warm D6 P/Invoke copy, adapter, and raster path must allocate no managed frame storage");

        D6RouteSemanticFact d6Route = packet.Routes.First(route => route.Ready);
        D6IntentReceiptV1 d6Selected = session.SubmitD6Intent(D6IntentKindV1.SelectRoute,
            d6Route.RouteId, transitionId: 0, packet.CanonicalHead, targetTick: 0);
        Expect(d6Selected.Status == D6IntentStatusV1.Committed && d6Selected.Committed,
            "the managed D6 route selection must commit through the canonical native intent boundary");
        packet = session.CopyD6SemanticPacket();
        Expect(packet.CurrentTransition.TransitionId != 0 && packet.CurrentTransition.RouteId == d6Route.RouteId,
            "a selected managed D6 route must disclose the exact native transition before commit");
        int cooldownAdvances = 0;
        if (packet.CooldownUntilTick > packet.Tick)
        {
            D6IntentReceiptV1 advanced = session.SubmitD6Intent(D6IntentKindV1.AdvanceToCooldown,
                0, 0, packet.CanonicalHead, packet.CooldownUntilTick);
            Expect(advanced.Committed, "managed D6 must advance only to the exact inherited cooldown deadline");
            cooldownAdvances++;
            packet = session.CopyD6SemanticPacket();
        }
        ulong energyBefore = packet.CurrentEnergy;
        ulong energyCost = packet.CurrentTransition.PolicyExpectedEnergyCost;
        D6IntentReceiptV1 d6Committed = session.SubmitD6Intent(D6IntentKindV1.CommitTransition,
            packet.CurrentTransition.RouteId, packet.CurrentTransition.TransitionId,
            packet.CanonicalHead, packet.Tick);
        Expect(d6Committed.Status == D6IntentStatusV1.Committed && d6Committed.Committed,
            "the managed D6 transition commit must use the exact copied transition identity and authority head");
        packet = session.CopyD6SemanticPacket();
        Expect(packet.PendingTransit.TransitId != 0 && packet.PendingTransit.ArrivalTick != 0 &&
               packet.CurrentEnergy == energyBefore - energyCost &&
               packet.ConsequenceEnforcement == (D6ConsequenceEnforcementFlags.ArrivalTick |
                   D6ConsequenceEnforcementFlags.EnergySpend | D6ConsequenceEnforcementFlags.Cooldown),
            "a committed managed D6 transition exposes canonical energy, cooldown, and arrival consequences");
        D6IntentReceiptV1 d6Settled = session.SubmitD6Intent(D6IntentKindV1.SettleTransition,
            packet.SelectedRouteId, transitionId: 0, packet.CanonicalHead, packet.PendingTransit.ArrivalTick);
        Expect(d6Settled.Status == D6IntentStatusV1.Committed && d6Settled.Committed,
            "the managed D6 transit must settle only at the exact native-issued arrival tick");
        packet = session.CopyD6SemanticPacket();
        Expect(packet.TranscriptEntryCount == 3 + cooldownAdvances && packet.Tick == d6Settled.CommittedTick,
            "the managed select/commit/settle journey must advance the bounded canonical D6 transcript");
        int completedRouteSteps = 1;
        while (!packet.TopologyObjectiveComplete && completedRouteSteps < 8)
        {
            if (packet.CooldownUntilTick > packet.Tick)
            {
                D6IntentReceiptV1 advanced = session.SubmitD6Intent(D6IntentKindV1.AdvanceToCooldown,
                    0, 0, packet.CanonicalHead, packet.CooldownUntilTick);
                Expect(advanced.Committed, "each unfinished D6 step can advance to its exact cooldown deadline");
                cooldownAdvances++;
                packet = session.CopyD6SemanticPacket();
            }
            D6CurrentTransitionSemanticFact next = packet.CurrentTransition;
            Expect(next.TransitionId != 0 && next.RouteId == packet.SelectedRouteId,
                "each unfinished D6 route step must disclose exactly one next canonical transition");
            D6IntentReceiptV1 nextCommit = session.SubmitD6Intent(D6IntentKindV1.CommitTransition,
                next.RouteId, next.TransitionId, packet.CanonicalHead, packet.Tick);
            Expect(nextCommit.Committed, "each disclosed D6 route transition must commit through the native authority");
            packet = session.CopyD6SemanticPacket();
            D6IntentReceiptV1 nextSettle = session.SubmitD6Intent(D6IntentKindV1.SettleTransition,
                packet.SelectedRouteId, transitionId: 0, packet.CanonicalHead, packet.PendingTransit.ArrivalTick);
            Expect(nextSettle.Committed, "each D6 route step must settle only at its native-issued arrival tick");
            packet = session.CopyD6SemanticPacket();
            completedRouteSteps++;
        }
        Expect(packet.TopologyObjectiveComplete && packet.Axes[5].Coordinate == 1 &&
               packet.TranscriptEntryCount == 1 + 2 * completedRouteSteps + cooldownAdvances && packet.TranscriptEntryCount <= 25,
            "the managed public intent journey must complete the finite D6 x6 objective within its proven transcript bound");
        byte[] d6Wire = session.ExportD6Wire();
        using NativeArenaSession cold = NativeArenaSession.CreateProductionD4(
            new D4ProductionBootstrapConfiguration(contentRoot, configuration));
        D6AdmissionReceiptV1 coldReceipt = cold.ImportD6Wire(d6Wire);
        NativeD6SemanticPacket coldPacket = cold.CopyD6SemanticPacket();
        Expect(coldReceipt.Committed && coldReceipt.D6CanonicalHash == packet.CanonicalHash &&
               coldPacket.CanonicalHash == packet.CanonicalHash && cold.ExportD6Wire().SequenceEqual(d6Wire),
            "managed D6 wire export and product cold import must preserve the progressed canonical state and bytes");
    }

    /// <summary>
    /// Exercises the real same-handle D5 P/Invoke copy, consumer adapter, and
    /// fixed raster handoff together. The production fixture owns campaign
    /// activation; this check only observes it after one warm pass.
    /// </summary>
    private static void CopyToSemanticRasterChainReusesWarmStorage(NativeArenaSession session)
    {
        var adapter = new D5SemanticPresentationAdapter();
        var rasterizer = new D5SemanticFrameRasterizer();
        D5SemanticProjectionV1 first = session.CopyD5SemanticProjection();
        Expect(adapter.Update(first, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Presented,
            "the initial real D5 copied observation must publish to the semantic consumer");
        D5SemanticRgbaFrame frame = rasterizer.Rasterize(adapter.Frame); // JIT and marshal warm-up.

        long before = GC.GetAllocatedBytesForCurrentThread();
        for (int index = 0; index < 16; index++)
        {
            D5SemanticProjectionV1 copied = session.CopyD5SemanticProjection();
            Expect(ReferenceEquals(first, copied) &&
                   adapter.Update(copied, D5SemanticPresentationOptions.Default) == D5SemanticPresentationStatus.Presented &&
                   ReferenceEquals(frame, rasterizer.Rasterize(adapter.Frame)),
                "a warm D5 copy-to-raster pass must retain its fixed consumer storage");
        }
        Expect(GC.GetAllocatedBytesForCurrentThread() - before == 0,
            "the warm real D5 P/Invoke copy through semantic adapter and raster must allocate no managed bytes per frame");
    }

    private static void CompleteD4ThroughPublicPlayerAndEchoTicks(NativeArenaSession session)
    {
        ulong target = checked(session.CopySnapshot().Tick + 1);
        Expect(session.SubmitLiveGhostAiFixedTick(target++, SemanticActionV4.MovePositiveAxis0).Tick.Committed,
            "tick one public movement must commit");
        Expect(session.SubmitLiveGhostAiFixedTick(target++, SemanticActionV4.TransitionObservedSeam).Tick.Committed,
            "tick two public Return Vow forward seam must commit");
        Expect(session.SubmitLiveGhostAiFixedTick(target++).Tick.Committed,
            "tick three public Return Vow forward transit must settle");
        Expect(session.SubmitLiveGhostAiFixedTick(target++, SemanticActionV4.TransitionObservedSeam).Tick.Committed,
            "tick four public Return Vow inverse seam must commit");
        Expect(session.SubmitLiveGhostAiFixedTick(target++).Tick.Committed,
            "tick five public Return Vow inverse transit must settle");
        Expect(session.SubmitLiveGhostAiFixedTick(target++, SemanticActionV4.MoveNegativeAxis0).Tick.Committed,
            "tick six public movement must return to the D5 ingress coordinate");
        Expect(session.SubmitLiveGhostAiFixedTick(target++, SemanticActionV4.RoutePulse).Tick.Committed,
            "native Echo telegraph tick must commit after the Return Vow");
        Expect(session.SubmitLiveGhostAiFixedTick(target++, SemanticActionV4.RoutePulse).Tick.Committed,
            "W must submit the native-derived objective guard during the telegraph");
        Expect(session.SubmitLiveGhostAiFixedTick(target).Tick.Committed,
            "native Echo objective completion tick must commit after the player guard");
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

    private static void ExpectSameCampaign(D5CampaignSnapshotV7 expected, D5CampaignSnapshotV7 actual, string message)
    {
        if (expected.CanonicalHead != actual.CanonicalHead || expected.CampaignHash != actual.CampaignHash ||
            expected.Tick != actual.Tick)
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

    private static void TamperD5SeamDestinationAxis(D5SeamPreviewV7 preview)
    {
        PropertyInfo nativeValue = typeof(D5SeamPreviewV7).GetProperty("NativeValue",
            BindingFlags.Instance | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("The exact private native seam copy is required for the tamper negative control.");
        object boxed = nativeValue.GetValue(preview)
            ?? throw new InvalidOperationException("The acquired seam preview did not retain its native POD copy.");
        FieldInfo destinationAxes = boxed.GetType().GetField("DestinationAxes",
            BindingFlags.Instance | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("The native seam POD did not expose its fixed destination array for the test tamper control.");
        long[] axes = (long[])(destinationAxes.GetValue(boxed)
            ?? throw new InvalidOperationException("The native seam POD has no destination array."));
        axes[0] = checked(axes[0] + 1);
    }

    private static void ExpectNativeResult(ArenaResult expected, Action action, string message)
    {
        try
        {
            action();
        }
        catch (ArenaNativeException error) when (error.Result == expected)
        {
            return;
        }
        throw new InvalidOperationException(message);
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
