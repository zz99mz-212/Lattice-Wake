namespace Latticewake.Game.Interop;

/// <summary>Validates and copies a native-owned D5 projection into a bounded managed consumer buffer.</summary>
internal static class NativeD5Projection
{
    /// <summary>Allocating convenience conversion for one-off validation tools.</summary>
    internal static D5SemanticProjectionV1 FromNative(NativeD5ProjectionV1 native)
    {
        D5SemanticProjectionV1 target = D5SemanticProjectionV1.CreateReusable();
        CopyFromNative(native, target);
        return target;
    }

    /// <summary>
    /// Validates the whole ABI packet before publishing into <paramref name="target"/>.
    /// Failed validation leaves the prior complete managed observation untouched.
    /// </summary>
    internal static void CopyFromNative(NativeD5ProjectionV1 native, D5SemanticProjectionV1 target)
    {
        ArgumentNullException.ThrowIfNull(target);
        if (native.StructSize != AbiD5ProjectionV1Layout.ProjectionBytes || native.AbiVersion != AbiD5ProjectionV1Layout.Version ||
            native.Dimension != 5 || native.DisclosedAxisMask != 0x1f || native.ReservedMustBeZero != 0 ||
            native.Tick == ulong.MaxValue || native.SourceGeneration != native.Tick + 1 || native.CampaignHash == 0 ||
            native.D5AuthorityHead == 0 || native.D4AnchorDigest == 0 || native.D4CompletionDigest == 0 ||
            native.PolicyDigest == 0 || native.WorldgenEvidenceHead == 0 || !IsCue(native.DimensionCue, 1, 1, 1, 1))
            throw new InvalidOperationException("Native D5 semantic projection violated the v1 copied-view contract.");

        ulong selectedRouteId = native.Transit.SelectedRouteId;
        for (int index = 0; index < AbiD5ProjectionV1Layout.AxisCount; index++)
        {
            NativeD5AxisDisclosureV1 axis = native.GetAxis(index);
            if (axis.AxisIndex != index || axis.ReservedMustBeZero != 0 || axis.HiddenIn3dProjection > 1 ||
                (index == 4 && (axis.Role != 2 || axis.HiddenIn3dProjection != 1 || !IsCue(axis.Cue, 2, 2, 2, 2))) ||
                (index < 4 && (axis.Role != 1 || axis.HiddenIn3dProjection != 0 || !IsCue(axis.Cue, 0, 0, 0, 0))))
                throw new InvalidOperationException("Native D5 axis disclosure was malformed.");
        }
        for (int index = 0; index < AbiD5ProjectionV1Layout.RouteCount; index++)
        {
            NativeD5RouteDisclosureV1 route = native.GetRoute(index);
            bool selected = route.RouteId != 0 && route.RouteId == selectedRouteId;
            if (route.Ready > 1 || (route.Ready == 1 &&
                    (route.RequiredHiddenAxis != 4 || route.RouteId == 0 || route.AuthorityHead == 0 ||
                     route.StartNodeId == 0 || route.ObjectiveNodeId == 0 || route.EnergyCost == 0 ||
                     route.TransitTicks == 0 || route.CooldownTicks == 0 || route.OrdinarySteps == 0 || route.AddedAxisSteps == 0)) ||
                (route.Ready == 0 && (route.RequiredHiddenAxis != 0 || route.RouteId != 0 || route.AuthorityHead != 0 ||
                     route.StartNodeId != 0 || route.ObjectiveNodeId != 0 || route.EnergyCost != 0 || route.TransitTicks != 0 ||
                     route.CooldownTicks != 0 || route.MaximumRiskBasisPoints != 0 || route.OrdinarySteps != 0 || route.AddedAxisSteps != 0)) ||
                !IsRouteCue(route.Cue, index, selected))
                throw new InvalidOperationException("Native D5 route disclosure was malformed.");
        }

        bool inTransit = native.Transit.Phase == 2;
        if ((native.Transit.Phase != 1 && !inTransit) || native.Transit.InTransit > 1 ||
            (native.Transit.InTransit == 1) != inTransit || native.Transit.ReservedMustBeZero != 0 ||
            native.Transit.NodeId == 0 || native.Transit.Energy == 0 ||
            (selectedRouteId == 0 && (native.Transit.NextRouteStep != 0 || !IsRouteCue(native.Transit.Cue, 0, false))) ||
            (selectedRouteId != 0 && (!HasReadySelectedRoute(native, selectedRouteId) ||
                (inTransit ? !IsCue(native.Transit.Cue, 7, 7, 7, 7) : !IsRouteCue(native.Transit.Cue, 0, true)))) ||
            native.SeamArrival.Ready > 1 ||
            (native.SeamArrival.Ready == 0 && (native.SeamArrival.DestinationDimension != 0 || native.SeamArrival.RouteId != 0 ||
                native.SeamArrival.AuthorityHead != 0 || native.SeamArrival.SeamId != 0 || native.SeamArrival.DepartureTick != 0 ||
                native.SeamArrival.ArrivalTick != 0 || native.SeamArrival.ExpiresAtTick != 0 || native.SeamArrival.RemainingEnergy != 0 ||
                HasNonZeroDestinationAxis(native.SeamArrival) || !IsCue(native.SeamArrival.Cue, 0, 0, 0, 0))) ||
            (native.SeamArrival.Ready == 1 && (native.SeamArrival.DestinationDimension != 5 || native.SeamArrival.RouteId == 0 ||
                native.SeamArrival.AuthorityHead == 0 || native.SeamArrival.SeamId == 0 || native.SeamArrival.RemainingEnergy == 0 ||
                native.SeamArrival.DepartureTick > native.SeamArrival.ArrivalTick || native.SeamArrival.ArrivalTick > native.SeamArrival.ExpiresAtTick ||
                native.SeamArrival.RouteId != selectedRouteId || !IsCue(native.SeamArrival.Cue, 6, 6, 6, 6))))
            throw new InvalidOperationException("Native D5 transit disclosure was malformed.");

        target.Overwrite(native);
    }

    private static bool HasReadySelectedRoute(NativeD5ProjectionV1 native, ulong selectedRouteId)
    {
        for (int index = 0; index < AbiD5ProjectionV1Layout.RouteCount; index++)
        {
            NativeD5RouteDisclosureV1 route = native.GetRoute(index);
            if (route.Ready == 1 && route.RouteId == selectedRouteId) return true;
        }
        return false;
    }

    private static bool HasNonZeroDestinationAxis(NativeD5SeamArrivalDisclosureV1 seam)
    {
        for (int index = 0; index < AbiD5ProjectionV1Layout.AxisCount; index++)
            if (seam.GetDestinationAxis(index) != 0) return true;
        return false;
    }

    private static bool IsCue(NativeD5AccessibleCueV1 value, ushort text, ushort shape, ushort tone, ushort haptic) =>
        value.Text == text && value.Shape == shape && value.Tone == tone && value.Haptic == haptic;
    private static bool IsRouteCue(NativeD5AccessibleCueV1 value, int routeIndex, bool selected) => selected
        ? IsCue(value, 5, 5, 5, 5) : routeIndex == 0 ? IsCue(value, 3, 3, 3, 3) : IsCue(value, 4, 4, 4, 4);
}

/// <summary>
/// Fixed-capacity, session-owned copied observation. A session reuses this object on
/// each successful copy; consumers must use it during the current presentation pass
/// and must never treat it as campaign authority or a command payload.
/// </summary>
public sealed class D5SemanticProjectionV1
{
    private readonly D5AxisDisclosureV1[] axes;
    private readonly D5RouteDisclosureV1[] routes;
    private readonly long[] destinationAxes;

    public D5SemanticProjectionV1(ulong sourceGeneration, ulong campaignHash, ulong d5AuthorityHead, ulong tick,
        ulong d4AnchorDigest, ulong d4CompletionDigest, ulong policyDigest, ulong worldgenEvidenceHead, D5AccessibleCueV1 dimensionCue,
        IReadOnlyList<D5AxisDisclosureV1> axes, IReadOnlyList<D5RouteDisclosureV1> routes, D5TransitDisclosureV1 transit,
        D5SeamArrivalDisclosureV1 seamArrival)
    {
        ArgumentNullException.ThrowIfNull(axes); ArgumentNullException.ThrowIfNull(routes); ArgumentNullException.ThrowIfNull(seamArrival.DestinationAxes);
        this.axes = axes.ToArray(); this.routes = routes.ToArray(); destinationAxes = seamArrival.DestinationAxes.ToArray();
        SourceGeneration = sourceGeneration; CampaignHash = campaignHash; D5AuthorityHead = d5AuthorityHead; Tick = tick;
        D4AnchorDigest = d4AnchorDigest; D4CompletionDigest = d4CompletionDigest; PolicyDigest = policyDigest; WorldgenEvidenceHead = worldgenEvidenceHead;
        DimensionCue = dimensionCue; Transit = transit; SeamArrival = seamArrival with { DestinationAxes = destinationAxes };
    }

    public ulong SourceGeneration { get; private set; }
    public ulong CampaignHash { get; private set; }
    public ulong D5AuthorityHead { get; private set; }
    public ulong Tick { get; private set; }
    public ulong D4AnchorDigest { get; private set; }
    public ulong D4CompletionDigest { get; private set; }
    public ulong PolicyDigest { get; private set; }
    public ulong WorldgenEvidenceHead { get; private set; }
    public D5AccessibleCueV1 DimensionCue { get; private set; }
    public IReadOnlyList<D5AxisDisclosureV1> Axes => axes;
    public IReadOnlyList<D5RouteDisclosureV1> Routes => routes;
    public D5TransitDisclosureV1 Transit { get; private set; }
    public D5SeamArrivalDisclosureV1 SeamArrival { get; private set; }

    internal static D5SemanticProjectionV1 CreateReusable() => new(0, 0, 0, 0, 0, 0, 0, 0, default,
        new D5AxisDisclosureV1[AbiD5ProjectionV1Layout.AxisCount], new D5RouteDisclosureV1[AbiD5ProjectionV1Layout.RouteCount], default,
        new D5SeamArrivalDisclosureV1(false, 0, 0, 0, 0, 0, 0, 0, 0, new long[AbiD5ProjectionV1Layout.AxisCount], default));

    internal void Overwrite(NativeD5ProjectionV1 native)
    {
        SourceGeneration = native.SourceGeneration; CampaignHash = native.CampaignHash; D5AuthorityHead = native.D5AuthorityHead; Tick = native.Tick;
        D4AnchorDigest = native.D4AnchorDigest; D4CompletionDigest = native.D4CompletionDigest; PolicyDigest = native.PolicyDigest;
        WorldgenEvidenceHead = native.WorldgenEvidenceHead; DimensionCue = Cue(native.DimensionCue);
        for (int index = 0; index < axes.Length; index++)
        {
            NativeD5AxisDisclosureV1 axis = native.GetAxis(index);
            axes[index] = new D5AxisDisclosureV1(axis.AxisIndex, axis.Role, axis.HiddenIn3dProjection == 1, axis.Coordinate, Cue(axis.Cue));
        }
        for (int index = 0; index < routes.Length; index++)
        {
            NativeD5RouteDisclosureV1 route = native.GetRoute(index);
            routes[index] = new D5RouteDisclosureV1(route.Ready == 1, route.RequiredHiddenAxis, route.RouteId, route.AuthorityHead,
                route.StartNodeId, route.ObjectiveNodeId, route.EnergyCost, route.TransitTicks, route.CooldownTicks,
                route.MaximumRiskBasisPoints, route.OrdinarySteps, route.AddedAxisSteps, Cue(route.Cue));
        }
        Transit = new D5TransitDisclosureV1(native.Transit.Phase, native.Transit.InTransit == 1, native.Transit.SelectedRouteId,
            native.Transit.NextRouteStep, native.Transit.NodeId, native.Transit.Energy, Cue(native.Transit.Cue));
        for (int index = 0; index < destinationAxes.Length; index++) destinationAxes[index] = native.SeamArrival.GetDestinationAxis(index);
        SeamArrival = new D5SeamArrivalDisclosureV1(native.SeamArrival.Ready == 1, native.SeamArrival.DestinationDimension,
            native.SeamArrival.RouteId, native.SeamArrival.AuthorityHead, native.SeamArrival.SeamId, native.SeamArrival.DepartureTick,
            native.SeamArrival.ArrivalTick, native.SeamArrival.ExpiresAtTick, native.SeamArrival.RemainingEnergy, destinationAxes,
            Cue(native.SeamArrival.Cue));
    }

    private static D5AccessibleCueV1 Cue(NativeD5AccessibleCueV1 value) => new(value.Text, value.Shape, value.Tone, value.Haptic);
}

public readonly record struct D5AccessibleCueV1(ushort Text, ushort Shape, ushort Tone, ushort Haptic);
public readonly record struct D5AxisDisclosureV1(byte AxisIndex, byte Role, bool HiddenIn3dProjection, long Coordinate, D5AccessibleCueV1 Cue);
public readonly record struct D5RouteDisclosureV1(bool Ready, uint RequiredHiddenAxis, ulong RouteId, ulong AuthorityHead, ulong StartNodeId,
    ulong ObjectiveNodeId, ulong EnergyCost, ulong TransitTicks, ulong CooldownTicks, uint MaximumRiskBasisPoints,
    ushort OrdinarySteps, ushort AddedAxisSteps, D5AccessibleCueV1 Cue);
public readonly record struct D5TransitDisclosureV1(uint Phase, bool InTransit, ulong SelectedRouteId, uint NextRouteStep, ulong NodeId,
    ulong Energy, D5AccessibleCueV1 Cue);
public readonly record struct D5SeamArrivalDisclosureV1(bool Ready, uint DestinationDimension, ulong RouteId, ulong AuthorityHead, ulong SeamId,
    ulong DepartureTick, ulong ArrivalTick, ulong ExpiresAtTick, ulong RemainingEnergy, IReadOnlyList<long> DestinationAxes,
    D5AccessibleCueV1 Cue);
