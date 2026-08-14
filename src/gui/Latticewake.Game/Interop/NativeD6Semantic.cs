using Latticewake.Game.Presentation.D6;

namespace Latticewake.Game.Interop;

internal static class NativeD6Semantic
{
    internal static void CopyFromNative(NativeD6SemanticV1 source, NativeD6SemanticPacket target)
    {
        Validate(source);
        target.Overwrite(source);
    }

    private static void Validate(NativeD6SemanticV1 value)
    {
        const ulong expectedCapabilities = 0x3f;
        const ulong traversalConsequences = 0x06;
        if (value.StructSize != AbiD6V1Layout.SemanticBytes || value.AbiVersion != AbiD6V1Layout.Version ||
            value.Dimension != 6 || value.SourceGeneration == 0 || value.Tick == ulong.MaxValue ||
            value.SourceGeneration != value.Tick + 1 || value.CanonicalHash == 0 || value.CanonicalHead == 0 ||
            value.PredecessorCampaignHash == 0 || value.PredecessorD5ImageDigest == 0 || value.ProposalDigest == 0 ||
            value.ActorIdentity == 0 || value.NodeId == 0 || value.TranscriptFinalCanonicalHash != value.CanonicalHash ||
            value.CapabilityFlags != expectedCapabilities || (value.UsedAxisMask & ~0x3f) != 0 || value.TopologyActive != 1 ||
            value.TopologyObjectiveComplete > 1 || value.TransitPending > 1 || value.ThreatResolutionOperational != 0 ||
            value.Reserved != 0 || value.ReservedByte0 != 0 || value.ReservedByte1 != 0 || value.ReservedByte2 != 0 ||
            value.ReservedByte3 != 0 || value.ReservedByte4 != 0 || value.ReservedByte5 != 0 || value.ReservedByte6 != 0 ||
            value.TranscriptEntryCount > 25)
            throw new InvalidOperationException($"Native D6 semantic header was malformed: size={value.StructSize} version={value.AbiVersion} dim={value.Dimension} generation={value.SourceGeneration} tick={value.Tick} hash={value.CanonicalHash:X} head={value.CanonicalHead:X} capabilities={value.CapabilityFlags:X} mask={value.UsedAxisMask:X} active={value.TopologyActive} threat={value.ThreatResolutionOperational} reserved={value.Reserved} transcript={value.TranscriptEntryCount}.");
        bool pending = value.PendingTransitionId != 0;
        if ((value.TransitPending != 0) != pending ||
            (!pending && (value.PendingArrivalTick != 0 || value.ConsequenceFlags != traversalConsequences)) ||
            (pending && (value.PendingArrivalTick == 0 || value.ConsequenceFlags != (traversalConsequences | 1))))
            throw new InvalidOperationException("Native D6 pending transit was malformed.");
        for (int index = 0; index < AbiD6V1Layout.AxisCount; index++)
        {
            NativeD6AxisV1 axis = value.GetAxis(index);
            if (axis.AxisIndex != index || axis.Role != 1 || axis.Reserved != 0)
                throw new InvalidOperationException("Native D6 axis disclosure was malformed.");
        }
        int selectedRoutes = 0;
        ulong firstReadyRoute = 0;
        for (int index = 0; index < AbiD6V1Layout.RouteCount; index++)
        {
            NativeD6RouteV1 route = value.GetRoute(index);
            bool empty = route.RouteId == 0 && route.AuthorityHead == 0 && route.PolicyDigest == 0 &&
                route.ProjectionSchemaId == 0 && route.PolicyExpectedEnergyCost == 0 && route.PolicyExpectedTransitTicks == 0 &&
                route.PolicyExpectedCooldownTicks == 0 && route.ExpiresAtTick == 0 && route.PolicyMaximumRiskBasisPoints == 0 &&
                route.RequiredAxisMask == 0 && route.TouchedAxisMask == 0 && route.FoldCount == 0 && route.AddedAxisSteps == 0 &&
                route.DistinctCutsetCount == 0 && Empty(route.Identity);
            if (route.Ready > 1 || route.Reserved0 != 0 || route.Reserved1 != 0 ||
                (route.Ready == 0 && !empty) || (route.RequiredAxisMask & ~0x3f) != 0 || (route.TouchedAxisMask & ~0x3f) != 0 ||
                (route.Ready != 0 && (route.RouteId == 0 || route.AuthorityHead != value.CanonicalHead ||
                 route.PolicyDigest == 0 || route.ProjectionSchemaId != value.Projection.SchemaId ||
                 route.PolicyExpectedEnergyCost == 0 || route.PolicyExpectedTransitTicks == 0 ||
                 route.PolicyExpectedCooldownTicks == 0 || route.FoldCount == 0 || route.AddedAxisSteps == 0 ||
                 route.RequiredAxisMask == 0 || route.TouchedAxisMask == 0 || route.PolicyMaximumRiskBasisPoints > 10_000 ||
                 route.ExpiresAtTick < value.Tick || Empty(route.Identity))))
                throw new InvalidOperationException("Native D6 route disclosure was malformed.");
            if (route.Ready != 0)
            {
                if (firstReadyRoute == route.RouteId) throw new InvalidOperationException("Native D6 route identities were duplicated.");
                if (firstReadyRoute == 0) firstReadyRoute = route.RouteId;
                if (route.RouteId == value.SelectedRouteId) selectedRoutes++;
            }
        }
        if (!pending && value.TopologyObjectiveComplete == 0 && value.SelectedRouteId != 0 && selectedRoutes != 1)
            throw new InvalidOperationException("Native D6 selected route was not present in the disclosed ready set.");
        NativeD6ProjectionV1 projection = value.Projection;
        if (projection.SourceVersion != 1 || projection.Reserved0 != 0 || projection.Reserved1 != 0 || projection.SchemaId == 0 ||
            projection.ViewAxis0 != 0 || projection.ViewAxis1 != 1 || projection.ViewAxis2 != 2 ||
            projection.ViewSign0 != 1 || projection.ViewSign1 != 1 || projection.ViewSign2 != 1 ||
            projection.HiddenAxisMask != 0x38 || projection.RequiredRoutePreviews != 2 || projection.MaximumSimultaneousChoices != 2 ||
            projection.Counterplay != 1 || projection.CounterplayWindowTicks == 0 || projection.DisclosureFlags == 0)
            throw new InvalidOperationException("Native D6 projection contract was malformed.");
        NativeD6TransitionV1 transition = value.TransitionPreview;
        bool emptyTransition = transition.RouteId == 0 && transition.TransitionId == 0 && transition.AuthorityHead == 0 &&
            transition.FromNodeId == 0 && transition.ToNodeId == 0 && transition.AffectedAxisMask == 0 &&
            transition.PolicyExpectedEnergyCost == 0 && transition.PolicyExpectedArrivalTick == 0 &&
            transition.PolicyExpectedCooldownTicks == 0 && transition.PolicyExpectedRiskBasisPoints == 0 && Empty(transition.Identity);
        if (transition.Ready > 1 || transition.Reserved0 != 0 || transition.Reserved1 != 0 ||
            (transition.Ready == 0 && !emptyTransition) ||
            (transition.Ready != 0 && (transition.RouteId != value.SelectedRouteId || transition.TransitionId == 0 ||
             transition.AuthorityHead != value.CanonicalHead || transition.FromNodeId == 0 || transition.ToNodeId == 0 ||
             transition.FromNodeId == transition.ToNodeId || transition.AffectedAxisMask == 0 ||
             (transition.AffectedAxisMask & ~0x3f) != 0 || transition.PolicyExpectedEnergyCost == 0 ||
             transition.PolicyExpectedArrivalTick < value.Tick || transition.PolicyExpectedCooldownTicks == 0 ||
             transition.PolicyExpectedRiskBasisPoints > 10_000 || Empty(transition.Identity))))
            throw new InvalidOperationException("Native D6 transition disclosure was malformed.");
        if ((pending || value.TopologyObjectiveComplete != 0) && (!emptyTransition || firstReadyRoute != 0))
            throw new InvalidOperationException("Native D6 terminal/transit state disclosed actionable previews.");
    }

    private static bool Empty(NativeD6IdentityV1 value) =>
        value.Text == 0 && value.Shape == 0 && value.Pattern == 0 && value.Audio == 0 && value.Haptic == 0;

    internal static D6SemanticCueIdentity Cue(NativeD6IdentityV1 value) => new(value.Text, value.Shape, value.Pattern, value.Audio, value.Haptic);
}

public sealed class NativeD6SemanticPacket : ID6SemanticPacket
{
    private readonly D6AxisSemanticFact[] axes = new D6AxisSemanticFact[AbiD6V1Layout.AxisCount];
    private readonly D6RouteSemanticFact[] routes = new D6RouteSemanticFact[AbiD6V1Layout.RouteCount];
    public ulong SourceGeneration { get; private set; }
    public ulong Tick { get; private set; }
    public ulong CanonicalHash { get; private set; }
    public ulong CapabilityFlags { get; private set; }
    public ulong CanonicalHead { get; private set; }
    public ulong PredecessorCampaignHash { get; private set; }
    public ulong PredecessorD5ImageDigest { get; private set; }
    public ulong ProposalDigest { get; private set; }
    public ulong ActorIdentity { get; private set; }
    public ulong NodeId { get; private set; }
    public ulong SelectedRouteId { get; private set; }
    public ulong CurrentEnergy { get; private set; }
    public ulong CooldownUntilTick { get; private set; }
    public ulong TranscriptFinalCanonicalHash { get; private set; }
    public uint TranscriptEntryCount { get; private set; }
    public ushort UsedAxisMask { get; private set; }
    public bool TopologyObjectiveComplete { get; private set; }
    public D6RuntimeScope RuntimeScope { get; private set; }
    public D6ConsequenceEnforcementFlags ConsequenceEnforcement { get; private set; }
    public D6SemanticCueIdentity DimensionCue { get; private set; }
    public IReadOnlyList<D6AxisSemanticFact> Axes => axes;
    public IReadOnlyList<D6RouteSemanticFact> Routes => routes;
    public D6CurrentTransitionSemanticFact CurrentTransition { get; private set; }
    public D6PendingTransitSemanticFact PendingTransit { get; private set; }
    public D6ProjectionContractSemanticFact ProjectionContract { get; private set; }

    internal void Overwrite(NativeD6SemanticV1 source)
    {
        SourceGeneration = source.SourceGeneration; Tick = source.Tick; CanonicalHash = source.CanonicalHash;
        CapabilityFlags = source.CapabilityFlags; CanonicalHead = source.CanonicalHead;
        PredecessorCampaignHash = source.PredecessorCampaignHash; PredecessorD5ImageDigest = source.PredecessorD5ImageDigest;
        ProposalDigest = source.ProposalDigest; ActorIdentity = source.ActorIdentity; NodeId = source.NodeId;
        SelectedRouteId = source.SelectedRouteId; CurrentEnergy = source.InheritedEnergy;
        CooldownUntilTick = source.InheritedCooldownUntilTick;
        TranscriptFinalCanonicalHash = source.TranscriptFinalCanonicalHash; TranscriptEntryCount = source.TranscriptEntryCount;
        UsedAxisMask = source.UsedAxisMask; TopologyObjectiveComplete = source.TopologyObjectiveComplete != 0;
        RuntimeScope = D6RuntimeScope.TraversalConsequences;
        ConsequenceEnforcement = (D6ConsequenceEnforcementFlags)source.ConsequenceFlags;
        DimensionCue = NativeD6Semantic.Cue(source.DimensionIdentity);
        for (int index = 0; index < axes.Length; index++)
        {
            NativeD6AxisV1 axis = source.GetAxis(index);
            axes[index] = new(axis.AxisIndex, axis.Role, axis.Coordinate, NativeD6Semantic.Cue(axis.Identity));
        }
        for (int index = 0; index < routes.Length; index++)
        {
            NativeD6RouteV1 route = source.GetRoute(index);
            routes[index] = new D6RouteSemanticFact(route.Ready != 0, route.RouteId != 0 && route.RouteId == source.SelectedRouteId,
                route.RouteId, route.AuthorityHead, route.RequiredAxisMask, route.TouchedAxisMask,
                route.PolicyExpectedEnergyCost, route.PolicyExpectedTransitTicks, route.PolicyExpectedCooldownTicks,
                route.PolicyMaximumRiskBasisPoints, NativeD6Semantic.Cue(route.Identity))
            { FoldCount = route.FoldCount, AddedAxisSteps = route.AddedAxisSteps,
              DistinctCutsetCount = route.DistinctCutsetCount, PolicyDigest = route.PolicyDigest,
              ProjectionSchemaId = route.ProjectionSchemaId, ExpiresAtTick = route.ExpiresAtTick };
        }
        NativeD6TransitionV1 transition = source.TransitionPreview;
        CurrentTransition = transition.Ready == 0 ? default : new D6CurrentTransitionSemanticFact(
            transition.TransitionId, transition.AffectedAxisMask, NativeD6Semantic.Cue(transition.Identity))
        { RouteId = transition.RouteId, AuthorityHead = transition.AuthorityHead, FromNodeId = transition.FromNodeId,
          ToNodeId = transition.ToNodeId, PolicyExpectedEnergyCost = transition.PolicyExpectedEnergyCost,
          PolicyExpectedArrivalTick = transition.PolicyExpectedArrivalTick,
          PolicyExpectedCooldownTicks = transition.PolicyExpectedCooldownTicks,
          PolicyExpectedRiskBasisPoints = transition.PolicyExpectedRiskBasisPoints };
        PendingTransit = new(source.PendingTransitionId, source.PendingArrivalTick, source.NextRouteStep);
        NativeD6ProjectionV1 projection = source.Projection;
        ProjectionContract = new(projection.SourceVersion, projection.SchemaId, projection.ViewAxis0, projection.ViewAxis1,
            projection.ViewAxis2, projection.ViewSign0, projection.ViewSign1, projection.ViewSign2,
            projection.HiddenAxisMask, projection.RequiredRoutePreviews, projection.MaximumSimultaneousChoices,
            (D6ProjectionCounterplay)projection.Counterplay, projection.CounterplayWindowTicks, projection.DisclosureFlags);
    }
}
