using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Frozen, pointer-free host-layout mirror for the opt-in D4 production
/// bootstrap. It is an admission request only: the native core copies and
/// validates it before publishing an opaque simulation handle.
/// </summary>
internal static class AbiV6BootstrapLayout
{
    internal const uint Version = 6;
    internal const uint RequestBytes = 48_504;
    internal const uint HandoffBytes = 160;
    internal const int ContentRootMaxBytes = 4_096;
    internal const int ReceiptBytes = 104;
    internal const int MaxProposalEvents = 4;
    internal const int MaxSeasons = 8;
    internal const int MaxForcings = 16;
    internal const int MaxZones = 32;
    internal const int MaxEventTypes = 32;
    internal const int MaxEffects = 12;
    internal const int MaxCues = 8;
    internal const int MaxTopologyBindings = 256;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeD4BootstrapHandoffV6>(HandoffBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Status", 8),
            ("ContentGeneration", 12), ("CatalogDigest", 16),
            ("SessionId", 40), ("BootstrapReceiptLe", 56));
        Verify<NativeD4BootstrapForcingV6>(104,
            ("ForcingId", 0), ("Kind", 8), ("SourceEntityId", 16),
            ("MinimumValue", 56), ("FactionOwnerId", 96));
        Verify<NativeD4BootstrapEventTypeV6>(904,
            ("EventTypeId", 0), ("Family", 8), ("CauseForcingId", 16),
            ("Effects", 64), ("Cues", 736), ("ZoneId", 864));
        Verify<NativeD4BootstrapManifestV6>(42_456,
            ("SchemaVersion", 0), ("ManifestId", 8), ("Calendar", 112),
            ("ForcingCount", 288), ("Forcings", 304), ("Zones", 1968),
            ("EventTypes", 3248), ("TopologyBindings", 32176),
            ("ResidentBudget", 42416));
        Verify<NativeD4BootstrapWeatherEventV6>(464,
            ("EventId", 0), ("ManifestId", 8), ("Effects", 168),
            ("ManifestSchemaVersion", 456));
        Verify<NativeD4BootstrapRequestV6>(RequestBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("ContentRootByteCount", 8),
            ("ContentRootBytes", 16), ("SessionId", 4112), ("Manifest", 4152),
            ("ProposalInputDigest", 46608), ("EmittedEvents", 46648));
    }

    private static void Verify<T>(uint expectedSize, params (string Name, int Offset)[] fields)
        where T : struct
    {
        if (Marshal.SizeOf<T>() != expectedSize)
        {
            throw new TypeLoadException($"{typeof(T).Name} has size {Marshal.SizeOf<T>()}, expected {expectedSize}.");
        }

        foreach ((string name, int expectedOffset) in fields)
        {
            int actualOffset = checked((int)Marshal.OffsetOf<T>(name));
            if (actualOffset != expectedOffset)
            {
                throw new TypeLoadException($"{typeof(T).Name}.{name} has offset {actualOffset}, expected {expectedOffset}.");
            }
        }
    }
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapHandoffV6
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal D4BootstrapStatusV6 Status;
    internal uint ContentGeneration;
    internal ulong CatalogDigest;
    internal ulong ClimateManifestDigest;
    internal ulong ClimateProposalOutputDigest;
    internal ulong SessionId;
    internal ulong MasterSeed;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.ReceiptBytes)]
    internal byte[] BootstrapReceiptLe;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapSeasonV6
{
    internal ulong SeasonId;
    internal ulong StartPhaseNumerator;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapCalendarV6
{
    internal ulong CalendarId;
    internal byte Mode;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 7)] internal byte[] Reserved0;
    internal ulong EpochUniverseTick;
    internal ulong CycleNumerator;
    internal ulong CycleDenominator;
    internal uint SeasonCount;
    internal uint Reserved1MustBeZero;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxSeasons)]
    internal NativeD4BootstrapSeasonV6[] Seasons;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapForcingV6
{
    internal ulong ForcingId;
    internal byte Kind;
    internal byte SeasonalDriver;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 6)] internal byte[] Reserved0;
    internal ulong SourceEntityId;
    internal ulong DriverHead;
    internal ulong LawHead;
    internal ulong ResponseFieldId;
    internal ulong UnitId;
    internal long MinimumValue;
    internal long MaximumValue;
    internal ulong ControllerEntityId;
    internal ulong EnergySourceId;
    internal ulong FailureModeId;
    internal ulong FactionOwnerId;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapZoneV6
{
    internal ulong ZoneId;
    internal ulong TopologyRegionId;
    internal ulong TopologyHead;
    internal ushort ActiveAxisMask;
    internal ushort Reserved0MustBeZero;
    internal uint EnvironmentalMediaMask;
    internal ulong HazardBudgetUnits;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapEffectV6
{
    internal byte Kind;
    internal byte DisclosedToPlayer;
    internal byte TargetScope;
    internal byte CombinationLaw;
    internal uint Reserved0MustBeZero;
    internal ulong UnitId;
    internal long MinimumValue;
    internal long MaximumValue;
    internal ulong TargetId;
    internal long AggregateMinimumValue;
    internal long AggregateMaximumValue;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapCueV6
{
    internal byte Kind;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 7)] internal byte[] Reserved0;
    internal ulong CueId;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapEventTypeV6
{
    internal ulong EventTypeId;
    internal byte Family;
    internal byte Severity;
    internal byte RequiredRouteTargetKind;
    internal byte ShelterTargetKind;
    internal byte RecoveryRouteTargetKind;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 3)] internal byte[] Reserved0;
    internal ulong CauseForcingId;
    internal ulong MinimumWarningLeadTicks;
    internal ulong ShelterRuleId;
    internal ulong CounterplayRuleId;
    internal ulong RecoveryRouteRuleId;
    internal uint EffectCount;
    internal uint CueCount;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxEffects)]
    internal NativeD4BootstrapEffectV6[] Effects;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxCues)]
    internal NativeD4BootstrapCueV6[] Cues;
    internal ulong ZoneId;
    internal ulong RequiredRouteRuleId;
    internal ulong RequiredRouteTargetId;
    internal ulong ShelterTargetId;
    internal ulong RecoveryRouteTargetId;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapTopologyBindingV6
{
    internal byte TargetKind;
    internal byte SafetyRoles;
    internal byte PreservedDuringWeather;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 5)] internal byte[] Reserved0;
    internal ulong TargetId;
    internal ulong TargetHead;
    internal ulong ZoneId;
    internal ulong SafetyRuleId;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapResidentBudgetV6
{
    internal uint MaximumActiveRegions;
    internal uint MaximumActiveFronts;
    internal uint MaximumActiveBoundaries;
    internal uint MaximumActiveSources;
    internal uint MaximumObservers;
    internal uint MaximumActiveEvents;
    internal ulong MaximumEventDurationTicks;
    internal uint MaximumTopologyZoneBindings;
    internal uint Reserved0MustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapManifestV6
{
    internal uint SchemaVersion;
    internal uint Reserved0MustBeZero;
    internal ulong ManifestId;
    internal ulong Generation;
    internal ulong UniverseId;
    internal ulong WorldId;
    internal ulong WorldHead;
    internal ulong UniverseLawHead;
    internal ulong CelestialSolutionHead;
    internal ulong TopologyHead;
    internal ulong MaterialHead;
    internal ulong FieldHead;
    internal ulong WeatherGrammarId;
    internal ulong ForecastModelId;
    internal ulong CpuFallbackId;
    internal NativeD4BootstrapCalendarV6 Calendar;
    internal uint ForcingCount;
    internal uint ZoneCount;
    internal uint EventTypeCount;
    internal uint TopologyBindingCount;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxForcings)]
    internal NativeD4BootstrapForcingV6[] Forcings;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxZones)]
    internal NativeD4BootstrapZoneV6[] Zones;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxEventTypes)]
    internal NativeD4BootstrapEventTypeV6[] EventTypes;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxTopologyBindings)]
    internal NativeD4BootstrapTopologyBindingV6[] TopologyBindings;
    internal NativeD4BootstrapResidentBudgetV6 ResidentBudget;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapWeatherEffectV6
{
    internal byte Kind;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 7)] internal byte[] Reserved0;
    internal ulong UnitId;
    internal long Value;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapWeatherEventV6
{
    internal ulong EventId;
    internal ulong ManifestId;
    internal ulong ManifestGeneration;
    internal ulong ManifestDigest;
    internal ulong UniverseId;
    internal ulong WorldId;
    internal ulong WorldHead;
    internal ulong LawHead;
    internal ulong TopologyHead;
    internal ulong EventTypeId;
    internal ulong CauseForcingId;
    internal ulong SeasonId;
    internal ulong ZoneId;
    internal ulong StartUniverseTick;
    internal ulong EndUniverseTick;
    internal ulong UpdateCadenceTicks;
    internal ulong ForecastModelId;
    internal ulong ForecastIssuedUniverseTick;
    internal ulong ForecastEarliestStartTick;
    internal ulong ForecastLatestStartTick;
    internal uint ForecastConfidenceBasisPoints;
    internal uint EffectCount;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxEffects)]
    internal NativeD4BootstrapWeatherEffectV6[] Effects;
    internal uint ManifestSchemaVersion;
    internal uint Reserved0MustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4BootstrapRequestV6
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint ContentRootByteCount;
    internal uint Reserved0MustBeZero;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.ContentRootMaxBytes)]
    internal byte[] ContentRootBytes;
    internal ulong SessionId;
    internal ulong MasterSeed;
    internal ulong RulesetGeneration;
    internal ulong ContentCompatibilityGeneration;
    internal uint TickPipelineVersion;
    internal uint Reserved1MustBeZero;
    internal NativeD4BootstrapManifestV6 Manifest;
    internal ulong ProposalInputDigest;
    internal ulong ProposalOutputDigest;
    internal ulong ProposalUniverseTick;
    internal ulong DeterministicSeed;
    internal byte ScalarCpuFallbackComplete;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 3)] internal byte[] Reserved2;
    internal uint EmittedEventCount;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6BootstrapLayout.MaxProposalEvents)]
    internal NativeD4BootstrapWeatherEventV6[] EmittedEvents;
}

/// <summary>Stable result codes for the v6 production bootstrap factory.</summary>
public enum D4BootstrapStatusV6 : uint
{
    Ready = 0,
    InvalidRequest = 1,
    ContentReceiptRejected = 2,
    ForeignContentHead = 3,
    ClimateRejected = 4,
    AdmissionRejected = 5,
    AllocationFailure = 6,
    CandidateConsumed = 7,
    HandleCapacity = 8,
    HandlePublicationRejected = 9,
}
