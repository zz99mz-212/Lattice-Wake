using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

internal static class AbiD5ConsequenceV1Layout
{
    internal const uint Version = 1;
    internal const uint Version2 = 2;
    internal const uint ConsequenceBytes = 152;
    internal const uint RequestBytes = 32;
    internal const uint ReceiptBytes = 64;
    internal const uint DeceptionV1Bytes = 152;
    internal const uint DeceptionBytes = 320;
    internal const uint ConfrontationRequestBytes = 24;
    internal const uint ConfrontationReceiptBytes = 56;

    internal static void VerifyManagedLayout()
    {
        if (Marshal.SizeOf<NativeD5ConsequenceV1>() != ConsequenceBytes ||
            Marshal.SizeOf<NativeD5AftermathRequestV1>() != RequestBytes ||
            Marshal.SizeOf<NativeD5AftermathReceiptV1>() != ReceiptBytes ||
            Marshal.SizeOf<NativeD5DeceptionV1>() != DeceptionV1Bytes ||
            Marshal.SizeOf<NativeD5DeceptionV2>() != DeceptionBytes ||
            Marshal.SizeOf<NativeD5AccountabilityPerspectiveV1>() != 40 ||
            Marshal.SizeOf<NativeD5ConfrontationRequestV1>() != ConfrontationRequestBytes ||
            Marshal.SizeOf<NativeD5ConfrontationReceiptV1>() != ConfrontationReceiptBytes ||
            Marshal.OffsetOf<NativeD5ConsequenceV1>(nameof(NativeD5ConsequenceV1.Choice)).ToInt32() != 64 ||
            Marshal.OffsetOf<NativeD5ConsequenceV1>(nameof(NativeD5ConsequenceV1.AffectedScarEventId)).ToInt32() != 128 ||
            Marshal.OffsetOf<NativeD5DeceptionV2>(nameof(NativeD5DeceptionV2.PerspectiveCount)).ToInt32() != 152 ||
            Marshal.OffsetOf<NativeD5DeceptionV2>(nameof(NativeD5DeceptionV2.Perspective0)).ToInt32() != 160)
        {
            throw new TypeLoadException("Managed D5 consequence ABI layout does not match the frozen native v1 contract.");
        }
    }
}

public enum D5AftermathChoiceV1 : uint
{
    Unresolved = 0,
    BindWitness = 1,
    SealWake = 2,
}

public enum D5RouteConditionV1 : uint
{
    LockedPendingAftermath = 0,
    ConcordAvailable = 1,
    VeilAvailable = 2,
}

public enum D5ConsequenceStatusV1 : uint
{
    Selected = 0,
    Stale = 1,
    MissingChoice = 2,
    UnknownChoice = 3,
    DuplicateChoice = 4,
    Invalid = 5,
    AllocationFailure = 6,
    ConfrontationRequired = 7,
}

public enum D5RevelationPhaseV1 : uint
{
    AwaitingConfrontation = 0,
    Confronted = 1,
}

public enum D5DeceptionModeV1 : uint
{
    ConcealDownstreamVictims = 1,
}

public enum D5ConfrontationStatusV1 : uint
{
    Committed = 0,
    Stale = 1,
    Duplicate = 2,
    Invalid = 3,
}

public enum D5AccountabilityObserverV1 : uint
{
    Player = 0,
    DeceiverFaction = 1,
    HarmedFaction = 2,
    HarmedActor = 3,
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5AccountabilityPerspectiveV1
{
    internal D5AccountabilityObserverV1 ObserverKind;
    internal uint KnownFields;
    internal ulong ObserverPrimaryId;
    internal ulong ObserverSecondaryId;
    internal short Trust;
    internal short Fear;
    internal short Obligation;
    internal short Grief;
    internal short Legitimacy;
    internal short Complicity;
    internal short Repair;
    internal ushort ConfidenceBasisPoints;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5ConsequenceV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong SourceGeneration;
    internal ulong CampaignHash;
    internal ulong ConsequenceDigest;
    internal ulong ConsequenceHead;
    internal ulong ContinuityDigest;
    internal ulong AdmittedOverlayDigest;
    internal ulong ParentD4AnchorDigest;
    internal D5AftermathChoiceV1 Choice;
    internal D5RouteConditionV1 RouteCondition;
    internal byte RecoveryRouteAvailable;
    internal byte RosterCount;
    internal byte FactionCount;
    internal byte ScarCount;
    internal uint ReservedMustBeZero;
    internal ulong AffectedActorUniverseGeneration;
    internal ulong AffectedActorSpawnSerial;
    internal uint AffectedActorAftermath;
    internal uint AffectedFactionAftermath;
    internal ulong AffectedFactionContentId;
    internal ulong AffectedFactionSourceContentHead;
    internal short AffectedFactionStewardshipDelta;
    internal ushort ReservedMustBeZero1;
    internal uint AffectedScarAftermath;
    internal ulong AffectedScarEventId;
    internal ulong AffectedScarNodeId;
    internal ulong AffectedScarObservationTick;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5AftermathRequestV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal D5AftermathChoiceV1 Choice;
    internal uint ReservedMustBeZero;
    internal ulong ExpectedCampaignHash;
    internal ulong ExpectedConsequenceHead;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5AftermathReceiptV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal D5ConsequenceStatusV1 Status;
    internal byte Committed;
    internal byte Choice;
    internal byte RouteCondition;
    internal byte RecoveryRouteAvailable;
    internal ulong CampaignHash;
    internal ulong ConsequenceDigest;
    internal ulong ConsequenceHead;
    internal ulong AffectedFactionContentId;
    internal short AffectedFactionStewardshipDelta;
    internal ushort ReservedMustBeZero;
    internal uint ReservedMustBeZero1;
    internal ulong AffectedScarEventId;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5DeceptionV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong SourceGeneration;
    internal ulong CampaignHash;
    internal ulong DeceptionDigest;
    internal ulong EvidenceChainHead;
    internal ulong ContinuityDigest;
    internal ulong TruthEventId;
    internal ulong ConfrontationEventId;
    internal ulong DeceiverFactionContentId;
    internal ulong HarmedFactionContentId;
    internal ulong HarmedActorUniverseGeneration;
    internal ulong HarmedActorSpawnSerial;
    internal D5RevelationPhaseV1 Phase;
    internal D5DeceptionModeV1 Mode;
    internal byte AvailableEvidenceCount;
    internal byte ReservedMustBeZero0;
    internal byte ReservedMustBeZero1;
    internal byte ReservedMustBeZero2;
    internal ushort PlayerBeliefConfidenceBasisPoints;
    internal ushort DeceiverBeliefConfidenceBasisPoints;
    internal ushort HarmedBeliefConfidenceBasisPoints;
    internal ushort ReservedMustBeZero3;
    internal uint PresentedDisclosedFields;
    internal uint PresentedConcealedFields;
    internal ulong PresentedClaimEvidenceId;
    internal ulong RevelationEvidenceId;
    internal ulong CausalChainHead;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5DeceptionV2
{
    internal NativeD5DeceptionV1 Base;
    internal byte PerspectiveCount;
    internal byte ReservedMustBeZero4;
    internal byte ReservedMustBeZero5;
    internal byte ReservedMustBeZero6;
    internal byte ReservedMustBeZero7;
    internal byte ReservedMustBeZero8;
    internal byte ReservedMustBeZero9;
    internal byte ReservedMustBeZero10;
    internal NativeD5AccountabilityPerspectiveV1 Perspective0;
    internal NativeD5AccountabilityPerspectiveV1 Perspective1;
    internal NativeD5AccountabilityPerspectiveV1 Perspective2;
    internal NativeD5AccountabilityPerspectiveV1 Perspective3;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5ConfrontationRequestV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong ExpectedCampaignHash;
    internal ulong ExpectedEvidenceChainHead;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeD5ConfrontationReceiptV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal D5ConfrontationStatusV1 Status;
    internal byte Committed;
    internal byte Phase;
    internal byte AvailableEvidenceCount;
    internal byte ReservedMustBeZero;
    internal ulong CampaignHash;
    internal ulong DeceptionDigest;
    internal ulong EvidenceChainHead;
    internal ulong TruthEventId;
    internal ulong ConfrontationEventId;
}

public sealed record D5ConsequenceV1(
    ulong SourceGeneration,
    ulong CampaignHash,
    ulong ConsequenceDigest,
    ulong ConsequenceHead,
    ulong ContinuityDigest,
    ulong AdmittedOverlayDigest,
    ulong ParentD4AnchorDigest,
    D5AftermathChoiceV1 Choice,
    D5RouteConditionV1 RouteCondition,
    bool RecoveryRouteAvailable,
    byte RosterCount,
    byte FactionCount,
    byte ScarCount,
    ulong AffectedActorUniverseGeneration,
    ulong AffectedActorSpawnSerial,
    uint AffectedActorAftermath,
    uint AffectedFactionAftermath,
    ulong AffectedFactionContentId,
    ulong AffectedFactionSourceContentHead,
    short AffectedFactionStewardshipDelta,
    uint AffectedScarAftermath,
    ulong AffectedScarEventId,
    ulong AffectedScarNodeId,
    ulong AffectedScarObservationTick);

public sealed record D5AftermathReceiptV1(
    D5ConsequenceStatusV1 Status,
    bool Committed,
    D5AftermathChoiceV1 Choice,
    D5RouteConditionV1 RouteCondition,
    bool RecoveryRouteAvailable,
    ulong CampaignHash,
    ulong ConsequenceDigest,
    ulong ConsequenceHead,
    ulong AffectedFactionContentId,
    short AffectedFactionStewardshipDelta,
    ulong AffectedScarEventId);

public sealed record D5DeceptionV1(
    ulong SourceGeneration,
    ulong CampaignHash,
    ulong DeceptionDigest,
    ulong EvidenceChainHead,
    ulong ContinuityDigest,
    ulong TruthEventId,
    ulong ConfrontationEventId,
    ulong DeceiverFactionContentId,
    ulong HarmedFactionContentId,
    ulong HarmedActorUniverseGeneration,
    ulong HarmedActorSpawnSerial,
    D5RevelationPhaseV1 Phase,
    D5DeceptionModeV1 Mode,
    byte AvailableEvidenceCount,
    ushort PlayerBeliefConfidenceBasisPoints,
    ushort DeceiverBeliefConfidenceBasisPoints,
    ushort HarmedBeliefConfidenceBasisPoints,
    uint PresentedDisclosedFields,
    uint PresentedConcealedFields,
    ulong PresentedClaimEvidenceId,
    ulong RevelationEvidenceId,
    ulong CausalChainHead,
    IReadOnlyList<D5AccountabilityPerspectiveV1> AccountabilityPerspectives);

public sealed record D5AccountabilityPerspectiveV1(
    D5AccountabilityObserverV1 Observer,
    uint KnownFields,
    ulong ObserverPrimaryId,
    ulong ObserverSecondaryId,
    short Trust,
    short Fear,
    short Obligation,
    short Grief,
    short Legitimacy,
    short Complicity,
    short Repair,
    ushort ConfidenceBasisPoints);

public sealed record D5ConfrontationReceiptV1(
    D5ConfrontationStatusV1 Status,
    bool Committed,
    D5RevelationPhaseV1 Phase,
    byte AvailableEvidenceCount,
    ulong CampaignHash,
    ulong DeceptionDigest,
    ulong EvidenceChainHead,
    ulong TruthEventId,
    ulong ConfrontationEventId);
