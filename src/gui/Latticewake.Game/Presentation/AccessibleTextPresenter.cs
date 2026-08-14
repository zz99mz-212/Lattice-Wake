using System.Globalization;
using Latticewake.Game.Accessibility;
using Latticewake.Game.App;
using Latticewake.Game.Interop;
using Latticewake.Game.Interop.MixedSeven;

namespace Latticewake.Game.Presentation;

/// <summary>
/// Renderer-independent textual presentation. This is an accessibility and
/// reduced-fidelity fallback, not a second projection or a renderer claim.
/// </summary>
internal sealed class AccessibleTextPresenter
{
    internal const int MaximumLineLength = 420;

    internal IEnumerable<string> DescribeControls(PresentationSettings settings)
    {
        yield return "Controls: Right +x1; Left/A -x1; Q spectral strike; D causal bandage; P preview; Enter seam commit; C enter D5 after native completion; Esc cancel; . tick; Space pause; X quit.";
        yield return "Q Spectral Strike, W Route Pulse, and D Causal Bandage use versioned native actions. E/R abilities and F consumable remain unavailable; this client emits no substitute command.";
        yield return "Presentation: H high contrast; M reduced motion; G reduced fidelity; I reduced deception themes; Tab expanded coordinates. Bindings: --bind Key=PlayerIntent.";
        yield return DescribeSettings(settings);
    }

    internal string DescribeSettings(PresentationSettings settings) => Bound(string.Create(
        CultureInfo.InvariantCulture,
        $"Presentation only — high contrast: {OnOff(settings.HighContrast)}; reduced motion: {OnOff(settings.ReducedMotion)}; reduced fidelity: {OnOff(settings.ReducedFidelity)}; reduced deception themes: {OnOff(settings.ReducedDeceptionIntensity)}; expanded coordinates: {OnOff(settings.ExpandedCoordinates)}."));

    internal IEnumerable<string> DescribeView(PlayerView view, PresentationSettings settings)
    {
        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"D{view.Dimension} observation tick {view.Tick}; canonical hash {view.CanonicalHash:X16}; phase {view.PlayerPhase}; disclosed actors {view.VisibleActorCount}."));
        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"3D projection: Wayfarer ({view.ProjectedPlayerAxis0}, {view.ProjectedPlayerAxis1}, {view.ProjectedPlayerAxis2}), hidden x4 {view.ProjectedPlayerHiddenAxis}; Echo ({view.ProjectedEchoAxis0}, {view.ProjectedEchoAxis1}, {view.ProjectedEchoAxis2}), hidden x4 {view.ProjectedEchoHiddenAxis}."));
        if (settings.ExpandedCoordinates)
        {
            yield return Bound(string.Create(CultureInfo.InvariantCulture,
                $"Exact D4 Wayfarer ({view.PlayerAxis0}, {view.PlayerAxis1}, {view.PlayerAxis2}, {view.PlayerAxis3}); Echo ({view.EchoAxis0}, {view.EchoAxis1}, {view.EchoAxis2}, {view.EchoAxis3})."));
        }

        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"Time: universe ticks {view.UniverseTicks}; proper subticks {view.ProperSubticks}; last causal observation {view.LastCausalObservationTick}. Combat events {view.CombatEventCount}; Echo vitality {view.EchoVitalityMilliunits}; Echo statuses {view.EchoStatusCount}; causal events {view.CausalEventCount}."));
    }

    internal IEnumerable<string> DescribeMixedSeven(MixedSevenSemanticSnapshotV1 roster)
    {
        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"MixedSeven canonical roster at tick {roster.Tick}, state {roster.ResidentStateDigest:X16}: Wayfarer, allied champion, ordinary hostile, enemy champion, Echo, and a two-component boss."));
        foreach (MixedSevenLaneSemanticV1 lane in roster.Lanes)
        {
            string phase = lane.Team == MixedSevenTeamV1.Boss
                ? $"; boss parent {lane.BossParentIdentity:X16}, component {lane.BossComponentOrdinal + 1}, phase {lane.BossPhaseGeneration}, active {lane.BossActive}, retired {lane.BossRetired}"
                : string.Empty;
            yield return Bound(string.Create(CultureInfo.InvariantCulture,
                $"Lane {lane.Lane + 1}: {ContentName(lane.Content)} ({lane.Role}), team {lane.Team}, health {lane.CurrentHealth}/{lane.MaximumHealth}, x1-x4 ({lane.Axis0}, {lane.Axis1}, {lane.Axis2}, {lane.Axis3}), faction {FactionName(lane.Faction)} receipt {lane.FactionBindingIdentity:X16}, intent sequence {lane.IssuerSequence}{phase}."));
            yield return Bound(string.Create(CultureInfo.InvariantCulture,
                $"  Doctrine {DoctrineName(lane.Doctrine)}; action {ActionName(lane.PrimaryAction)}; readable tell {TellName(lane.PrimaryTell)}; counterplay {CounterplayText(lane.Counterplay)} Moral tension: {MoralTensionText(lane.MoralTension)} This is the actor's authored conflict, not an ethical verdict on every faction member."));
        }
    }

    private static string ContentName(MixedSevenContentSemanticV1 value) => value switch
    {
        MixedSevenContentSemanticV1.Pathfinder => "Pathfinder",
        MixedSevenContentSemanticV1.Ora => "Ora",
        MixedSevenContentSemanticV1.GardenRaider => "Garden Raider",
        MixedSevenContentSemanticV1.PrismHerald => "Prism Herald",
        MixedSevenContentSemanticV1.Counterfold => "Counterfold Echo",
        MixedSevenContentSemanticV1.CounterfoldJudgeForecastDais => "Counterfold Judge — Forecast Dais",
        MixedSevenContentSemanticV1.CounterfoldJudgeReturnWard => "Counterfold Judge — Return Ward",
        _ => "Unknown admitted resident",
    };
    private static string FactionName(MixedSevenFactionSemanticV1 value) => value switch
    {
        MixedSevenFactionSemanticV1.RouteSong => "Route-Song",
        MixedSevenFactionSemanticV1.Foldwardens => "Foldwardens",
        MixedSevenFactionSemanticV1.UnmooredCourt => "Unmoored Court",
        MixedSevenFactionSemanticV1.PrismCourt => "Prism Court",
        _ => "Unknown faction",
    };
    private static string DoctrineName(MixedSevenDoctrineSemanticV1 value) => value switch
    {
        MixedSevenDoctrineSemanticV1.PublicRiskWitness => "public risk witness",
        MixedSevenDoctrineSemanticV1.ReturnDebt => "return debt",
        MixedSevenDoctrineSemanticV1.AnchorExclusion => "anchor exclusion",
        MixedSevenDoctrineSemanticV1.ForecastOwnership => "forecast ownership",
        MixedSevenDoctrineSemanticV1.ReturnWitness => "return witness",
        MixedSevenDoctrineSemanticV1.ForecastAudit => "forecast audit",
        MixedSevenDoctrineSemanticV1.ReturnVerdict => "return verdict",
        _ => "unknown",
    };
    private static string ActionName(MixedSevenActionSemanticV1 value) => value switch
    {
        MixedSevenActionSemanticV1.SpectralStrike => "Spectral Strike",
        MixedSevenActionSemanticV1.ReturnWard => "Return Ward",
        MixedSevenActionSemanticV1.GardenPress => "Garden Press",
        MixedSevenActionSemanticV1.PrismShear => "Prism Shear",
        _ => "unknown",
    };
    private static string TellName(MixedSevenTellSemanticV1 value) => value switch
    {
        MixedSevenTellSemanticV1.SpectralStrike => "folded-light strike shape",
        MixedSevenTellSemanticV1.ReturnWard => "visible return pennant",
        MixedSevenTellSemanticV1.GardenPress => "fountain-hook pressure mark",
        MixedSevenTellSemanticV1.PrismShear => "angular forecast mantle",
        _ => "unknown",
    };
    private static string CounterplayText(MixedSevenCounterplaySemanticV1 value) => value switch
    {
        MixedSevenCounterplaySemanticV1.NameRisk => "name the observed risk before committing.",
        MixedSevenCounterplaySemanticV1.PreserveReturn => "keep the return edge readable.",
        MixedSevenCounterplaySemanticV1.LeaveFountainRing => "leave the marked fountain ring.",
        MixedSevenCounterplaySemanticV1.VerifyForecast => "compare the published forecast with visible route evidence.",
        MixedSevenCounterplaySemanticV1.InspectReturnEdge => "inspect the admitted return edge.",
        MixedSevenCounterplaySemanticV1.InterruptForecastDais => "interrupt the visible forecast dais.",
        MixedSevenCounterplaySemanticV1.ChallengeReturnVerdict => "present evidence against the visible return verdict.",
        _ => "unavailable.",
    };
    private static string MoralTensionText(MixedSevenMoralTensionSemanticV1 value) => value switch
    {
        MixedSevenMoralTensionSemanticV1.WitnessExclusion => "public proof can erase people who escaped before they were recorded.",
        MixedSevenMoralTensionSemanticV1.RetreatAbandonment => "protecting a retreat can abandon those still beyond it.",
        MixedSevenMoralTensionSemanticV1.AnchorOutsiderCost => "the anchor's certainty moves its cost onto outsiders.",
        MixedSevenMoralTensionSemanticV1.WithheldForecast => "a public forecast becomes coercive when contrary records are withheld.",
        MixedSevenMoralTensionSemanticV1.ReturnDebt => "a rescue promise can become a boundary imposed on others.",
        MixedSevenMoralTensionSemanticV1.ForecastAsLaw => "an audit can turn fallible prediction into law.",
        MixedSevenMoralTensionSemanticV1.AbandonedBeyondReturn => "a return verdict can preserve survivors by writing off those beyond the ward.",
        _ => "undisclosed.",
    };

    internal IEnumerable<string> DescribePreview(PreviewView preview)
    {
        if (!preview.Ready)
        {
            yield return "Transition preview is unavailable at this location/state. Cost, local time rate, threat, and return policy are unavailable in this ABI.";
            yield break;
        }

        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"Seam preview {preview.SeamId}: D{preview.Dimension} destination ({preview.DestinationAxis0}, {preview.DestinationAxis1}, {preview.DestinationAxis2}, {preview.DestinationAxis3}); arrival tick {preview.ArrivalTick}; expires tick {preview.ExpiresAtTick}; phase {preview.PlayerPhase}."));
        yield return "Cost, local time rate, threat, and return policy are unavailable in this ABI; no estimate is shown.";
    }

    internal string DescribeReceipt(ulong tick, ulong hash, bool committed, uint commandRejection, uint d4Rejection) => Bound(string.Create(CultureInfo.InvariantCulture,
        $"Native receipt: committed {committed}; tick {tick}; canonical hash {hash:X16}; command rejection {CommandRejectionLabel(commandRejection)} ({commandRejection}); D4 rejection {D4RejectionLabel(d4Rejection)} ({d4Rejection})."));

    internal IEnumerable<string> DescribeArtifactFileReceipt(ArtifactFileReceipt receipt)
    {
        ArgumentNullException.ThrowIfNull(receipt);
        string kind = receipt.Kind == ArtifactFileKind.ResumableSave ? "resumable save" : "replay";
        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"Native {kind} export copied {receipt.ArtifactBytes} bytes to {receipt.FullPath}."));
        if (receipt.PreviousArtifactPath is not null)
        {
            yield return Bound($"The prior opaque artifact was retained at {receipt.PreviousArtifactPath}.");
        }

        yield return Bound(receipt.GuaranteeBoundary);
    }

    internal string DescribeRestoreReceipt(PersistenceRestoreReceipt receipt) => Bound(string.Create(CultureInfo.InvariantCulture,
        $"Native resumable restore receipt: tick {receipt.Tick}; canonical hash {receipt.CanonicalHash:X16}; artifact bytes {receipt.ArtifactBytes}; next public issuer sequence {receipt.NextPublicIssuerSequence?.ToString(CultureInfo.InvariantCulture) ?? "exhausted"}."));

    internal IEnumerable<string> DescribeD5Campaign(D5CampaignSnapshotV7 campaign)
    {
        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"D5 campaign disclosure: active {campaign.D5Active}; objective complete {campaign.ObjectiveComplete}; campaign head {campaign.CanonicalHead:X16}; node {campaign.NodeId}; transit phase {campaign.TransitPhase}."));
        yield return Bound(string.Create(CultureInfo.InvariantCulture,
            $"Five-axis coordinate: ({campaign.Axes[0]}, {campaign.Axes[1]}, {campaign.Axes[2]}, {campaign.Axes[3]}, {campaign.Axes[4]}); energy {campaign.Energy}; selected route {campaign.SelectedRouteId}; next route step {campaign.NextRouteStep}."));
    }

    internal IEnumerable<string> DescribeD5Routes(IReadOnlyList<D5RoutePreviewV7> routes)
    {
        foreach (D5RoutePreviewV7 route in routes)
        {
            yield return Bound(string.Create(CultureInfo.InvariantCulture,
                $"D5 route {route.RouteId}: ready {route.Ready}; x{route.RequiredHiddenAxis + 1} requirement; ordinary steps {route.OrdinarySteps}; added-axis steps {route.AddedAxisSteps}; energy cost {route.EnergyCost}; maximum disclosed risk {route.MaximumRiskBasisPoints} basis points."));
        }
        yield return "Route selection is native-authorized. A route's undisclosed ordinary-edge transition facts are not guessed or synthesized by this presentation client.";
    }

    internal string DescribeD5RouteStep(D5RouteStepPreviewV7 step) => Bound(string.Create(CultureInfo.InvariantCulture,
        $"D5 ordinary-edge preview: route {step.RouteId}; step {step.StepIndex}; transition {step.TransitionId}; authority head {step.AuthorityHead:X16}; x{step.RequiredHiddenAxis + 1} requirement; target disclosed {step.TargetDisclosed}."));

    internal string DescribeD5SeamPreview(D5SeamPreviewV7 seam) => Bound(string.Create(CultureInfo.InvariantCulture,
        $"D5 seam preview {seam.SeamId}: route {seam.RouteId}; arrival tick {seam.ArrivalTick}; expires tick {seam.ExpiresAtTick}; authority head {seam.AuthorityHead:X16}; remaining energy {seam.RemainingEnergy}; return policy {seam.ReturnPolicy}."));

    internal string DescribeD5IntentReceipt(D5IntentReceiptV7 receipt) => Bound(string.Create(CultureInfo.InvariantCulture,
        $"Native D5 intent receipt: status {receipt.Status}; committed {receipt.Committed}; tick {receipt.CommittedTick}; campaign head {receipt.CanonicalHead:X16}; campaign hash {receipt.CampaignHash:X16}."));

    internal string DescribeError(string message) => Bound($"Input rejected: {message}");

    private static string OnOff(bool value) => value ? "on" : "off";

    private static string CommandRejectionLabel(uint value) => value switch
    {
        0 => "none",
        1 => "too-many-commands",
        3 => "wrong-session",
        4 => "stale-tick",
        5 => "future-tick",
        6 => "unauthorized-issuer",
        7 => "duplicate-sequence",
        10 => "unsupported-pipeline",
        11 => "unknown-actor",
        12 => "unknown-action",
        13 => "malformed-payload",
        14 => "tick-overflow",
        15 => "movement-overflow",
        _ => "native-command-rejection",
    };

    private static string D4RejectionLabel(uint value) => value switch
    {
        0 => "none",
        1 => "setup-unavailable",
        2 => "malformed-intent",
        3 => "illegal-movement",
        4 => "movement-overflow",
        5 => "duplicate-transition",
        6 => "wrong-seam-preview",
        7 => "stale-actor-preview",
        8 => "transition-rejected",
        9 => "illegal-combat",
        10 => "combat-rejected",
        11 => "causality-rejected",
        12 => "time-rejected",
        13 => "canonical-encoding-rejected",
        _ => "native-D4-rejection",
    };

    private static string Bound(string value) => value.Length <= MaximumLineLength
        ? value
        : value[..(MaximumLineLength - 1)] + "…";
}
