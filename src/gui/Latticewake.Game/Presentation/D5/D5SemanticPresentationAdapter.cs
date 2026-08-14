using Latticewake.Game.Interop;

namespace Latticewake.Game.Presentation.D5;

/// <summary>
/// Presentation-only preferences for the D5 semantic overlay.  These choices
/// select how copied facts are communicated; they are never native input.
/// </summary>
public readonly record struct D5SemanticPresentationOptions(
    bool HighContrast,
    bool ReducedMotion,
    bool ReducedFidelity)
{
    public static D5SemanticPresentationOptions Default => new(false, false, false);
}

/// <summary>Outcome of an attempt to publish a copied D5 observation.</summary>
public enum D5SemanticPresentationStatus
{
    Presented,
    Inactive,
    Stale,
}

/// <summary>
/// The complete non-colour semantic identity for one native-owned signal.
/// The numeric identities are copied verbatim; a renderer or device adapter
/// chooses its text, shape/pattern, tone, and haptic realization from them.
/// </summary>
public readonly record struct D5SemanticCueIdentity(ushort Text, ushort Shape, ushort Tone, ushort Haptic)
{
    internal static D5SemanticCueIdentity From(D5AccessibleCueV1 cue) =>
        new(cue.Text, cue.Shape, cue.Tone, cue.Haptic);
}

/// <summary>One labelled coordinate disclosure in the fixed five-axis D5 table.</summary>
public readonly record struct D5AxisSemanticSlot(
    byte AxisIndex,
    string Label,
    bool HiddenIn3dProjection,
    long Coordinate,
    D5SemanticCueIdentity Cue);

/// <summary>One of the two native-described D5 route choices.</summary>
public readonly record struct D5RouteSemanticSlot(
    byte RouteOrdinal,
    string Label,
    bool Ready,
    bool Selected,
    uint RequiredHiddenAxis,
    ulong RouteId,
    ulong AuthorityHead,
    ulong StartNodeId,
    ulong ObjectiveNodeId,
    ulong EnergyCost,
    ulong TransitTicks,
    ulong CooldownTicks,
    uint MaximumRiskBasisPoints,
    ushort OrdinarySteps,
    ushort AddedAxisSteps,
    D5SemanticCueIdentity Cue);

/// <summary>Current copied transit status, including its independent cue identity.</summary>
public readonly record struct D5TransitSemanticState(
    uint Phase,
    bool InTransit,
    ulong SelectedRouteId,
    uint NextRouteStep,
    ulong NodeId,
    ulong Energy,
    D5SemanticCueIdentity Cue);

/// <summary>
/// Copied seam consequence and timing. Destination axes are accessed by
/// index, preserving the ABI's five-axis bound without synthesizing a route.
/// </summary>
public readonly record struct D5SeamSemanticState(
    bool Ready,
    uint DestinationDimension,
    ulong RouteId,
    ulong AuthorityHead,
    ulong SeamId,
    ulong DepartureTick,
    ulong ArrivalTick,
    ulong ExpiresAtTick,
    ulong RemainingEnergy,
    D5SemanticCueIdentity Cue);

/// <summary>
/// A fixed-capacity D5 presentation frame. This is a consumer buffer over a
/// copied projection, not a scene graph, coordinate authority, or command
/// surface. Consumers must draw the five axis slots and two route slots by
/// index; no hidden coordinates or route consequences are inferred here.
/// </summary>
public sealed class D5SemanticPresentationFrame
{
    public const int AxisCount = 5;
    public const int RouteCount = 2;

    private static readonly string[] AxisLabels = { "x1", "x2", "x3", "x4", "x5" };
    private static readonly string[] RouteLabels = { "Route 1", "Route 2" };
    private readonly D5AxisSemanticSlot[] axes = new D5AxisSemanticSlot[AxisCount];
    private readonly D5RouteSemanticSlot[] routes = new D5RouteSemanticSlot[RouteCount];
    private readonly long[] destinationAxes = new long[AxisCount];

    internal D5SemanticPresentationFrame()
    {
        for (byte index = 0; index < AxisCount; index++)
        {
            axes[index] = new D5AxisSemanticSlot(index, AxisLabels[index], false, 0, default);
        }
        for (byte index = 0; index < RouteCount; index++)
        {
            routes[index] = new D5RouteSemanticSlot(index, RouteLabels[index], false, false, 0, 0, 0, 0, 0,
                0, 0, 0, 0, 0, 0, default);
        }
    }

    public bool IsActive { get; private set; }
    public ulong SourceGeneration { get; private set; }
    public ulong CampaignHash { get; private set; }
    public ulong D5AuthorityHead { get; private set; }
    public ulong Tick { get; private set; }
    public D5SemanticCueIdentity DimensionCue { get; private set; }
    public D5SemanticPresentationOptions Options { get; private set; }
    public D5TransitSemanticState Transit { get; private set; }
    public D5SeamSemanticState Seam { get; private set; }

    /// <summary>True when visual movement must be suppressed; cues remain available.</summary>
    public bool UsesStaticMotionCues => Options.ReducedMotion;

    /// <summary>True when a renderer should select its text/table-safe detail tier.</summary>
    public bool UsesLowFidelityTable => Options.ReducedFidelity;

    /// <summary>True when a renderer should select its high-contrast palette.</summary>
    public bool UsesHighContrastPalette => Options.HighContrast;

    public D5AxisSemanticSlot GetAxis(int index) => axes[ValidateIndex(index, AxisCount, nameof(index))];
    public D5RouteSemanticSlot GetRoute(int index) => routes[ValidateIndex(index, RouteCount, nameof(index))];
    public long GetDestinationAxis(int index) => destinationAxes[ValidateIndex(index, AxisCount, nameof(index))];

    internal void Publish(D5SemanticProjectionV1 projection, D5SemanticPresentationOptions options)
    {
        // The caller validates every bounded collection before this mutation.
        // Writes are complete before IsActive flips, keeping a renderer from
        // observing a partially refreshed semantic frame on the journey thread.
        IsActive = false;
        SourceGeneration = projection.SourceGeneration;
        CampaignHash = projection.CampaignHash;
        D5AuthorityHead = projection.D5AuthorityHead;
        Tick = projection.Tick;
        DimensionCue = D5SemanticCueIdentity.From(projection.DimensionCue);
        Options = options;

        for (int index = 0; index < AxisCount; index++)
        {
            D5AxisDisclosureV1 axis = projection.Axes[index];
            axes[index] = new D5AxisSemanticSlot(axis.AxisIndex, AxisLabels[index], axis.HiddenIn3dProjection,
                axis.Coordinate, D5SemanticCueIdentity.From(axis.Cue));
        }

        for (int index = 0; index < RouteCount; index++)
        {
            D5RouteDisclosureV1 route = projection.Routes[index];
            routes[index] = new D5RouteSemanticSlot((byte)index, RouteLabels[index], route.Ready,
                route.Ready && route.RouteId == projection.Transit.SelectedRouteId, route.RequiredHiddenAxis,
                route.RouteId, route.AuthorityHead, route.StartNodeId, route.ObjectiveNodeId, route.EnergyCost,
                route.TransitTicks, route.CooldownTicks, route.MaximumRiskBasisPoints, route.OrdinarySteps,
                route.AddedAxisSteps, D5SemanticCueIdentity.From(route.Cue));
        }

        Transit = new D5TransitSemanticState(projection.Transit.Phase, projection.Transit.InTransit,
            projection.Transit.SelectedRouteId, projection.Transit.NextRouteStep, projection.Transit.NodeId,
            projection.Transit.Energy, D5SemanticCueIdentity.From(projection.Transit.Cue));
        D5SeamArrivalDisclosureV1 seam = projection.SeamArrival;
        Seam = new D5SeamSemanticState(seam.Ready, seam.DestinationDimension, seam.RouteId, seam.AuthorityHead,
            seam.SeamId, seam.DepartureTick, seam.ArrivalTick, seam.ExpiresAtTick, seam.RemainingEnergy,
            D5SemanticCueIdentity.From(seam.Cue));
        for (int index = 0; index < AxisCount; index++)
        {
            destinationAxes[index] = seam.DestinationAxes[index];
        }

        IsActive = true;
    }

    internal void Deactivate()
    {
        // Do not turn an unavailable native observation into an invented D5
        // frame. The last source stamp remains available for stale detection.
        IsActive = false;
    }

    private static int ValidateIndex(int index, int count, string parameterName)
    {
        if ((uint)index >= (uint)count)
        {
            throw new ArgumentOutOfRangeException(parameterName);
        }
        return index;
    }
}

/// <summary>
/// Bounded bridge from <see cref="D5SemanticProjectionV1"/> to a renderer-neutral
/// frame. It owns no native handle and has no D5 input methods, so it cannot
/// activate a campaign, mutate a route, or manufacture coordinates.
/// </summary>
public sealed class D5SemanticPresentationAdapter
{
    private readonly D5SemanticPresentationFrame frame = new();
    private bool hasPublished;
    private ulong lastSourceGeneration;
    private ulong lastCampaignHash;
    private ulong lastAuthorityHead;
    private ulong lastTick;

    /// <summary>One fixed-capacity frame reused for every successful update.</summary>
    public D5SemanticPresentationFrame Frame => frame;

    /// <summary>
    /// Publishes a validated D5 copy atomically. A null observation is the
    /// explicit D4/not-active path. An older copy cannot replace the visible
    /// frame; a same-generation copy must identify the same native source.
    /// </summary>
    public D5SemanticPresentationStatus Update(D5SemanticProjectionV1? projection,
        D5SemanticPresentationOptions options)
    {
        if (projection is null)
        {
            frame.Deactivate();
            return D5SemanticPresentationStatus.Inactive;
        }

        ValidateProjection(projection);
        if (hasPublished && projection.SourceGeneration < lastSourceGeneration)
        {
            return D5SemanticPresentationStatus.Stale;
        }
        if (hasPublished && projection.SourceGeneration == lastSourceGeneration &&
            (projection.CampaignHash != lastCampaignHash || projection.D5AuthorityHead != lastAuthorityHead ||
             projection.Tick != lastTick))
        {
            return D5SemanticPresentationStatus.Stale;
        }

        frame.Publish(projection, options);
        hasPublished = true;
        lastSourceGeneration = projection.SourceGeneration;
        lastCampaignHash = projection.CampaignHash;
        lastAuthorityHead = projection.D5AuthorityHead;
        lastTick = projection.Tick;
        return D5SemanticPresentationStatus.Presented;
    }

    private static void ValidateProjection(D5SemanticProjectionV1 projection)
    {
        ArgumentNullException.ThrowIfNull(projection);
        if (projection.Tick == ulong.MaxValue || projection.SourceGeneration != projection.Tick + 1 ||
            projection.CampaignHash == 0 || projection.D5AuthorityHead == 0 || projection.Axes is null ||
            projection.Routes is null || projection.SeamArrival.DestinationAxes is null ||
            projection.Axes.Count != D5SemanticPresentationFrame.AxisCount ||
            projection.Routes.Count != D5SemanticPresentationFrame.RouteCount ||
            projection.SeamArrival.DestinationAxes.Count != D5SemanticPresentationFrame.AxisCount)
        {
            throw new InvalidOperationException("D5 presentation requires one complete copied D5 semantic projection.");
        }

        for (int index = 0; index < D5SemanticPresentationFrame.AxisCount; index++)
        {
            D5AxisDisclosureV1 axis = projection.Axes[index];
            if (axis.AxisIndex != index)
            {
                throw new InvalidOperationException("D5 axis disclosures must retain their native x1-x5 order.");
            }
        }
    }
}
