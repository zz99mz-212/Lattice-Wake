namespace Latticewake.Game.Presentation;

/// <summary>
/// Immutable, bounded view data copied from the native public observation.
/// It is not a model of, nor an authority for, the universe.
/// </summary>
internal sealed record PlayerView(
    ulong Tick,
    ulong CanonicalHash,
    uint Dimension,
    uint PlayerPhase,
    long PlayerAxis0,
    long PlayerAxis1,
    long PlayerAxis2,
    long PlayerAxis3,
    long EchoAxis0,
    long EchoAxis1,
    long EchoAxis2,
    long EchoAxis3,
    int EchoVitalityMilliunits,
    uint EchoStatusCount,
    uint CombatEventCount,
    uint CausalEventCount,
    ulong DisclosureFlags,
    ulong UniverseTicks,
    ulong ProperSubticks,
    ulong LastCausalObservationTick,
    uint VisibleActorCount,
    long ProjectedPlayerAxis0,
    long ProjectedPlayerAxis1,
    long ProjectedPlayerAxis2,
    long ProjectedPlayerHiddenAxis,
    long ProjectedEchoAxis0,
    long ProjectedEchoAxis1,
    long ProjectedEchoAxis2,
    long ProjectedEchoHiddenAxis);

internal sealed record PreviewView(
    bool Ready,
    ulong ObservationTick,
    ulong CanonicalHash,
    ulong SeamId,
    ulong ExpiresAtTick,
    ulong ArrivalTick,
    long DestinationAxis0,
    long DestinationAxis1,
    long DestinationAxis2,
    long DestinationAxis3,
    uint Dimension,
    uint PlayerPhase);
