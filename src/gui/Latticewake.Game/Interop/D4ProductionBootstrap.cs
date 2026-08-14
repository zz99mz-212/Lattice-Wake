using System.Text;

namespace Latticewake.Game.Interop;

/// <summary>
/// Explicit installed-content input for the native v6 D4 factory. The root
/// names a staged content publication containing the cooker receipt and LTC1
/// object; managed code does not parse, select, or authorize that content.
/// </summary>
public sealed record D4ProductionBootstrapConfiguration(
    string ContentRoot,
    D4SessionConfiguration Session)
{
    internal string ResolveContentRoot()
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(ContentRoot);
        if (ContentRoot.IndexOf('\0') >= 0 || !Path.IsPathFullyQualified(ContentRoot))
        {
            throw new ArgumentException("The production content root must be a non-NUL absolute path.", nameof(ContentRoot));
        }

        string root = Path.GetFullPath(ContentRoot);
        if (!Directory.Exists(root))
        {
            throw new DirectoryNotFoundException($"The production content root does not exist: {root}");
        }

        byte[] bytes = Encoding.UTF8.GetBytes(root);
        if (bytes.Length == 0 || bytes.Length > AbiV6BootstrapLayout.ContentRootMaxBytes)
        {
            throw new ArgumentOutOfRangeException(nameof(ContentRoot),
                $"The UTF-8 content root must fit within {AbiV6BootstrapLayout.ContentRootMaxBytes} bytes.");
        }

        return root;
    }
}

/// <summary>
/// Copied native proof that a pinned receipt, catalog and climate proposal
/// admitted a live opaque handle. The receipt bytes remain opaque; they are
/// neither save data nor a managed reconstruction of universe state.
/// </summary>
public sealed record D4ProductionBootstrapReceipt(
    uint ContentGeneration,
    ulong CatalogDigest,
    ulong ClimateManifestDigest,
    ulong ClimateProposalOutputDigest,
    ulong SessionId,
    ulong MasterSeed,
    byte[] EncodedBootstrapReceipt);

/// <summary>Failure before v6 factory publication; no handle was returned.</summary>
public sealed class D4BootstrapException : InvalidOperationException
{
    internal D4BootstrapException(D4BootstrapStatusV6 status)
        : base($"Native D4 production bootstrap rejected the request: {status} ({(uint)status}).")
    {
        Status = status;
    }

    public D4BootstrapStatusV6 Status { get; }
}

internal static class D4ProductionBootstrapRequestBuilder
{
    private const ulong ExpectedCatalogDigest = 7_555_807_121_937_391_451UL;

    internal static NativeD4BootstrapRequestV6 Create(string contentRoot, D4SessionConfiguration configuration)
    {
        ArgumentNullException.ThrowIfNull(configuration);
        byte[] contentRootBytes = Encoding.UTF8.GetBytes(contentRoot);
        if (contentRootBytes.Length == 0 || contentRootBytes.Length > AbiV6BootstrapLayout.ContentRootMaxBytes)
        {
            throw new ArgumentOutOfRangeException(nameof(contentRoot));
        }

        var request = new NativeD4BootstrapRequestV6
        {
            StructSize = AbiV6BootstrapLayout.RequestBytes,
            AbiVersion = AbiV6BootstrapLayout.Version,
            ContentRootByteCount = checked((uint)contentRootBytes.Length),
            ContentRootBytes = new byte[AbiV6BootstrapLayout.ContentRootMaxBytes],
            SessionId = configuration.SessionId,
            MasterSeed = configuration.MasterSeed,
            RulesetGeneration = configuration.RulesetGeneration,
            ContentCompatibilityGeneration = configuration.ContentCompatibilityGeneration,
            TickPipelineVersion = configuration.TickPipelineVersion,
            Manifest = CreateManifest(),
            ProposalInputDigest = 11,
            ProposalOutputDigest = 12,
            ProposalUniverseTick = 1,
            DeterministicSeed = 13,
            ScalarCpuFallbackComplete = 1,
            Reserved2 = new byte[3],
            EmittedEventCount = 0,
            EmittedEvents = CreateArray<NativeD4BootstrapWeatherEventV6>(AbiV6BootstrapLayout.MaxProposalEvents),
        };
        Array.Copy(contentRootBytes, request.ContentRootBytes, contentRootBytes.Length);
        return request;
    }

    internal static void RequireReadyHandoff(NativeD4BootstrapHandoffV6 handoff,
        D4SessionConfiguration configuration)
    {
        if (handoff.StructSize != AbiV6BootstrapLayout.HandoffBytes ||
            handoff.AbiVersion != AbiV6BootstrapLayout.Version ||
            handoff.Status != D4BootstrapStatusV6.Ready || handoff.ContentGeneration != 1 ||
            handoff.CatalogDigest != ExpectedCatalogDigest || handoff.ClimateManifestDigest == 0 ||
            handoff.ClimateProposalOutputDigest != 12 || handoff.SessionId != configuration.SessionId ||
            handoff.MasterSeed != configuration.MasterSeed || handoff.BootstrapReceiptLe is not { Length: AbiV6BootstrapLayout.ReceiptBytes } ||
            handoff.BootstrapReceiptLe.All(static value => value == 0))
        {
            throw new InvalidOperationException("Native D4 bootstrap returned an invalid v6 handoff contract.");
        }
    }

    internal static D4ProductionBootstrapReceipt ToReceipt(NativeD4BootstrapHandoffV6 handoff) => new(
        handoff.ContentGeneration, handoff.CatalogDigest, handoff.ClimateManifestDigest,
        handoff.ClimateProposalOutputDigest, handoff.SessionId, handoff.MasterSeed,
        handoff.BootstrapReceiptLe.ToArray());

    private static NativeD4BootstrapManifestV6 CreateManifest()
    {
        NativeD4BootstrapEventTypeV6[] eventTypes = CreateArray<NativeD4BootstrapEventTypeV6>(AbiV6BootstrapLayout.MaxEventTypes);
        eventTypes[0] = CreateEventType();
        NativeD4BootstrapTopologyBindingV6[] bindings = CreateArray<NativeD4BootstrapTopologyBindingV6>(AbiV6BootstrapLayout.MaxTopologyBindings);
        bindings[0] = Binding(targetKind: 1, targetId: 1, safetyRuleId: 4, safetyRoles: 2);
        bindings[1] = Binding(targetKind: 2, targetId: 10, safetyRuleId: 7, safetyRoles: 1);
        bindings[2] = Binding(targetKind: 2, targetId: 11, safetyRuleId: 6, safetyRoles: 4);

        return new NativeD4BootstrapManifestV6
        {
            SchemaVersion = 2,
            ManifestId = 701,
            Generation = 3,
            UniverseId = 101,
            WorldId = 202,
            WorldHead = 1,
            UniverseLawHead = 1,
            CelestialSolutionHead = 1,
            TopologyHead = 1,
            MaterialHead = 1,
            FieldHead = 1,
            WeatherGrammarId = 1,
            ForecastModelId = 1,
            CpuFallbackId = 1,
            Calendar = new NativeD4BootstrapCalendarV6
            {
                CalendarId = 1, Mode = 2, Reserved0 = new byte[7], EpochUniverseTick = 0,
                CycleNumerator = 100, CycleDenominator = 1, SeasonCount = 1,
                Seasons = new NativeD4BootstrapSeasonV6[AbiV6BootstrapLayout.MaxSeasons],
            },
            ForcingCount = 1,
            ZoneCount = 1,
            EventTypeCount = 1,
            TopologyBindingCount = 3,
            Forcings = CreateForcings(),
            Zones = CreateZones(),
            EventTypes = eventTypes,
            TopologyBindings = bindings,
            ResidentBudget = new NativeD4BootstrapResidentBudgetV6
            {
                MaximumActiveRegions = 1, MaximumActiveFronts = 1, MaximumActiveBoundaries = 1,
                MaximumActiveSources = 1, MaximumObservers = 1, MaximumActiveEvents = 4,
                MaximumEventDurationTicks = 10, MaximumTopologyZoneBindings = 3,
            },
        } with { Calendar = CreateCalendar() };
    }

    private static NativeD4BootstrapCalendarV6 CreateCalendar()
    {
        var seasons = new NativeD4BootstrapSeasonV6[AbiV6BootstrapLayout.MaxSeasons];
        seasons[0] = new NativeD4BootstrapSeasonV6 { SeasonId = 1, StartPhaseNumerator = 0 };
        return new NativeD4BootstrapCalendarV6
        {
            CalendarId = 1, Mode = 2, Reserved0 = new byte[7], EpochUniverseTick = 0,
            CycleNumerator = 100, CycleDenominator = 1, SeasonCount = 1, Seasons = seasons,
        };
    }

    private static NativeD4BootstrapForcingV6[] CreateForcings()
    {
        var forcings = CreateArray<NativeD4BootstrapForcingV6>(AbiV6BootstrapLayout.MaxForcings);
        forcings[0] = new NativeD4BootstrapForcingV6
        {
            ForcingId = 2, Kind = 7, SeasonalDriver = 1, Reserved0 = new byte[6], SourceEntityId = 3,
            DriverHead = 1, LawHead = 1, ResponseFieldId = 4, UnitId = 5, MinimumValue = -10, MaximumValue = 10,
        };
        return forcings;
    }

    private static NativeD4BootstrapZoneV6[] CreateZones()
    {
        var zones = CreateArray<NativeD4BootstrapZoneV6>(AbiV6BootstrapLayout.MaxZones);
        zones[0] = new NativeD4BootstrapZoneV6
        {
            ZoneId = 20, TopologyRegionId = 30, TopologyHead = 1, ActiveAxisMask = 0x000f,
            EnvironmentalMediaMask = 1, HazardBudgetUnits = 10,
        };
        return zones;
    }

    private static NativeD4BootstrapEventTypeV6 CreateEventType()
    {
        NativeD4BootstrapEffectV6[] effects = CreateArray<NativeD4BootstrapEffectV6>(AbiV6BootstrapLayout.MaxEffects);
        effects[0] = new NativeD4BootstrapEffectV6
        {
            Kind = 1, DisclosedToPlayer = 1, TargetScope = 3, CombinationLaw = 1, UnitId = 1,
            MinimumValue = 1, MaximumValue = 1, TargetId = 10, AggregateMinimumValue = 0, AggregateMaximumValue = 10,
        };
        NativeD4BootstrapCueV6[] cues = CreateArray<NativeD4BootstrapCueV6>(AbiV6BootstrapLayout.MaxCues);
        cues[0] = new NativeD4BootstrapCueV6 { Kind = 2, Reserved0 = new byte[7], CueId = 1 };
        cues[1] = new NativeD4BootstrapCueV6 { Kind = 3, Reserved0 = new byte[7], CueId = 2 };
        cues[2] = new NativeD4BootstrapCueV6 { Kind = 5, Reserved0 = new byte[7], CueId = 3 };
        return new NativeD4BootstrapEventTypeV6
        {
            EventTypeId = 3, Family = 2, Severity = 2, RequiredRouteTargetKind = 2,
            ShelterTargetKind = 1, RecoveryRouteTargetKind = 2, Reserved0 = new byte[3], CauseForcingId = 2,
            MinimumWarningLeadTicks = 2, ShelterRuleId = 4, CounterplayRuleId = 5, RecoveryRouteRuleId = 6,
            EffectCount = 1, CueCount = 3, Effects = effects, Cues = cues, ZoneId = 20,
            RequiredRouteRuleId = 7, RequiredRouteTargetId = 10, ShelterTargetId = 1, RecoveryRouteTargetId = 11,
        };
    }

    private static NativeD4BootstrapTopologyBindingV6 Binding(byte targetKind, ulong targetId,
        ulong safetyRuleId, byte safetyRoles) => new()
    {
        TargetKind = targetKind, SafetyRoles = safetyRoles, PreservedDuringWeather = 1,
        Reserved0 = new byte[5], TargetId = targetId, TargetHead = 1, ZoneId = 20, SafetyRuleId = safetyRuleId,
    };

    private static T[] CreateArray<T>(int length) where T : struct => new T[length];
}
