using Latticewake.Game.Rendering;
using Latticewake.Game.Scene3D;
using Latticewake.Game.Interop.MixedSeven;

namespace Latticewake.Game.Interop;

/// <summary>
/// Serialized managed consumer of one native deterministic D4 simulation.
/// It tracks protocol sequencing only.  Coordinates, combat, causality,
/// preview validity, and canonical hashes are native-owned copied facts.
/// </summary>
public sealed class NativeArenaSession : IDisposable
{
    // The v2 ABI reserves the zero issuer/actor pair as the public D4 local-player
    // command channel.  These are protocol routing values, not a reconstructed
    // canonical entity identifier; managed code must never infer entity identity.
    private const uint D4LocalPlayerChannel = 0;

    private readonly object _gate = new();
    private readonly ArenaSimulationSafeHandle _handle;
    private readonly D4SessionConfiguration _configuration;
    private readonly D4ProductionBootstrapReceipt? _productionBootstrapReceipt;
    private readonly MixedSevenProductionBootstrapReceipt? _mixedSevenBootstrapReceipt;
    private readonly NativeArenaSessionProfile _profile;
    private readonly object _previewOrigin = new();
    private readonly object _semanticPreviewOrigin = new();
    private readonly object _d5SeamPreviewOrigin = new();
    private readonly object _d5RouteStepPreviewOrigin = new();
    // The D5 presentation copy is a fixed-capacity ephemeral observation.
    // Keeping both the blittable ABI packet and converted values session-owned
    // prevents marshalling/record churn on the D5 render path.
    private NativeD5ProjectionV1 _d5ProjectionNativeCopy;
    private readonly D5SemanticProjectionV1 _d5ProjectionManagedCopy;
    private NativeD6SemanticV1 _d6SemanticNativeCopy;
    private readonly NativeD6SemanticPacket _d6SemanticManagedCopy;
    private MixedSeven.NativeMixedSevenSemanticV1 _mixedSevenSemanticNativeCopy;
    private readonly MixedSeven.MixedSevenSemanticSnapshotV1 _mixedSevenSemanticManagedCopy = new();
    private ulong _protocolTick;
    private ulong _nextIssuerSequence;
    private bool _d5CapabilitiesVerified;
    private bool _d6LayoutVerified;
    private bool _d6CapabilitiesVerified;
    private bool _disposed;

    private delegate ArenaResult ArtifactCopyNative(
        ulong handle, byte[] byteBuffer, uint byteBufferBytes, ref uint outRequiredBytes);

    private NativeArenaSession(ArenaSimulationSafeHandle handle, D4SessionConfiguration configuration,
        D4ProductionBootstrapReceipt? productionBootstrapReceipt = null,
        MixedSevenProductionBootstrapReceipt? mixedSevenBootstrapReceipt = null,
        NativeArenaSessionProfile profile = NativeArenaSessionProfile.LegacyPairD4)
    {
        _handle = handle;
        _configuration = configuration;
        _productionBootstrapReceipt = productionBootstrapReceipt;
        _mixedSevenBootstrapReceipt = mixedSevenBootstrapReceipt;
        _profile = profile;
        _d5ProjectionManagedCopy = D5SemanticProjectionV1.CreateReusable();
        _d6SemanticManagedCopy = new NativeD6SemanticPacket();
    }

    public static NativeArenaSession CreateDefaultD4() => CreateD4(D4SessionConfiguration.Default);

    /// <summary>
    /// Creates a live D4 session through the native v6 installed-content
    /// factory. This opt-in path validates the staged cooker receipt and the
    /// fixed climate proposal before an opaque handle can be published.
    /// </summary>
    public static NativeArenaSession CreateProductionD4(D4ProductionBootstrapConfiguration bootstrap)
    {
        ArgumentNullException.ThrowIfNull(bootstrap);
        ArgumentNullException.ThrowIfNull(bootstrap.Session);
        AbiV2Layout.VerifyManagedLayout();
        AbiV4Layout.VerifyManagedLayout();
        AbiV6BootstrapLayout.VerifyManagedLayout();
        AbiV6LiveGhostAiLayout.VerifyManagedLayout();
        AbiV7Layout.VerifyManagedLayout();
        AbiD5ProjectionV1Layout.VerifyManagedLayout();
        EnsureCapabilities();
        EnsureSemanticCapabilities();
        EnsureLiveGhostAiCapabilities();

        string contentRoot = bootstrap.ResolveContentRoot();
        NativeD4BootstrapRequestV6 request = D4ProductionBootstrapRequestBuilder.Create(contentRoot, bootstrap.Session);
        D4BootstrapStatusV6 status = NativeMethods.arena_simulation_create_d4_bootstrap_v6(
            ref request, AbiV6BootstrapLayout.RequestBytes, out ulong rawHandle, out NativeD4BootstrapHandoffV6 handoff,
            AbiV6BootstrapLayout.HandoffBytes);
        if (status != D4BootstrapStatusV6.Ready)
        {
            throw new D4BootstrapException(status);
        }
        if (rawHandle == 0)
        {
            throw new InvalidOperationException("Native D4 bootstrap returned READY with an invalid zero handle.");
        }

        D4ProductionBootstrapReceipt receipt;
        try
        {
            D4ProductionBootstrapRequestBuilder.RequireReadyHandoff(handoff, bootstrap.Session);
            receipt = D4ProductionBootstrapRequestBuilder.ToReceipt(handoff);
        }
        catch
        {
            _ = NativeMethods.arena_simulation_destroy(rawHandle);
            throw;
        }

        var session = new NativeArenaSession(new ArenaSimulationSafeHandle(rawHandle), bootstrap.Session, receipt,
            profile: NativeArenaSessionProfile.ProductionD4);
        try
        {
            session._protocolTick = session.CopySnapshot().Tick;
            return session;
        }
        catch
        {
            session.Dispose();
            throw;
        }
    }

    public static NativeArenaSession CreateD4(D4SessionConfiguration configuration)
    {
        ArgumentNullException.ThrowIfNull(configuration);
        AbiV2Layout.VerifyManagedLayout();
        AbiV4Layout.VerifyManagedLayout();
        AbiV7Layout.VerifyManagedLayout();
        AbiD5ProjectionV1Layout.VerifyManagedLayout();
        EnsureCapabilities();
        EnsureSemanticCapabilities();

        var nativeConfiguration = new NativeSimulationConfig
        {
            StructSize = 48,
            // Session creation remains the v1 config contract; the resulting
            // opaque handle is then consumed through the negotiated v2 calls.
            AbiVersion = AbiV2Layout.ConfigurationVersion,
            SessionId = configuration.SessionId,
            MasterSeed = configuration.MasterSeed,
            RulesetGeneration = configuration.RulesetGeneration,
            ContentCompatibilityGeneration = configuration.ContentCompatibilityGeneration,
            TickPipelineVersion = configuration.TickPipelineVersion,
            ReservedMustBeZero = 0,
        };
        ThrowOnFailure(NativeMethods.arena_simulation_create(ref nativeConfiguration, out ulong rawHandle), "create simulation");
        if (rawHandle == 0)
        {
            throw new InvalidOperationException("Native simulation returned an invalid zero handle.");
        }

        var session = new NativeArenaSession(new ArenaSimulationSafeHandle(rawHandle), configuration,
            profile: NativeArenaSessionProfile.LegacyPairD4);
        try
        {
            session._protocolTick = session.CopySnapshot().Tick;
            return session;
        }
        catch
        {
            session.Dispose();
            throw;
        }
    }

    /// <summary>
    /// Creates a fresh session with the same legacy compatibility envelope.
    /// This is intentionally not a state clone: callers must cold-admit an
    /// independently verified artifact before publishing the new handle.
    /// Installed-content profiles need their launch-owned factory so the
    /// content root is never guessed from a copied receipt.
    /// </summary>
    internal Func<NativeArenaSession> CreateCompatibleLegacyFactory()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            if (_profile != NativeArenaSessionProfile.LegacyPairD4)
            {
                throw new InvalidOperationException(
                    "A receipt-backed session must be recreated by its launch-owned compatible-session factory.");
            }

            D4SessionConfiguration configuration = _configuration;
            return () => CreateD4(configuration);
        }
    }

    /// <summary>
    /// A copied v6 admission receipt for sessions created by
    /// <see cref="CreateProductionD4"/>. Null means this is the legacy
    /// configuration-only test/development construction path.
    /// </summary>
    public D4ProductionBootstrapReceipt? ProductionBootstrapReceipt => _productionBootstrapReceipt;

    /// <summary>
    /// Copied native proof for the additive MixedSeven profile. It is kept
    /// separate from the legacy v6 D4 receipt so a caller cannot accidentally
    /// treat a generation-2 roster admission as the generation-1 climate
    /// bootstrap contract.
    /// </summary>
    public MixedSevenProductionBootstrapReceipt? MixedSevenBootstrapReceipt => _mixedSevenBootstrapReceipt;

    /// <summary>Describes which native admission profile owns this handle.</summary>
    public NativeArenaSessionProfile Profile => _profile;

    /// <summary>True only when the handle was admitted from the generation-2 MixedSeven profile.</summary>
    public bool UsesMixedSevenProfile => _profile == NativeArenaSessionProfile.MixedSevenD4;

    /// <summary>
    /// True only for a receipt-backed production handle whose bootstrap
    /// enabled the native-owned resident Echo policy. Legacy v1-v5-style
    /// construction deliberately keeps its existing v4 fixed-tick path.
    /// </summary>
    public bool UsesLiveGhostAiFixedTicks => _profile == NativeArenaSessionProfile.ProductionD4 &&
        _productionBootstrapReceipt is not null;

    /// <summary>
    /// Adopts the one native handle returned by the MixedSeven production
    /// factory. The SafeHandle is transferred exactly once and is never
    /// exposed to the presentation or caller as a raw public handle. The
    /// generation-2 receipt becomes the command envelope's content
    /// compatibility generation, and the startup snapshot is checked against
    /// the factory's canonical hash before the session is published.
    /// </summary>
    internal static NativeArenaSession AdoptMixedSeven(
        ArenaSimulationSafeHandle handle, MixedSevenProductionBootstrapReceipt receipt)
    {
        ArgumentNullException.ThrowIfNull(handle);
        ArgumentNullException.ThrowIfNull(receipt);
        NativeArenaSession? session = null;
        try
        {
            if (receipt.ContentGeneration != MixedSevenProductionBootstrap.RequiredContentGeneration ||
                receipt.SessionId == 0 || receipt.MasterSeed == 0 || receipt.CanonicalHash == 0)
            {
                throw new InvalidOperationException("MixedSeven bootstrap receipt is not a valid generation-2 startup envelope.");
            }

            D4SessionConfiguration configuration = new(
                receipt.SessionId,
                receipt.MasterSeed,
                RulesetGeneration: 1,
                ContentCompatibilityGeneration: receipt.ContentGeneration,
                TickPipelineVersion: AbiV2Layout.TickPipelineVersion);
            AbiV2Layout.VerifyManagedLayout();
            AbiV4Layout.VerifyManagedLayout();
            AbiV7Layout.VerifyManagedLayout();
            AbiD5ProjectionV1Layout.VerifyManagedLayout();
            AbiMixedSevenSemanticV1Layout.VerifyManagedLayout();
            EnsureCapabilities();
            EnsureSemanticCapabilities();

            session = new NativeArenaSession(handle, configuration,
                mixedSevenBootstrapReceipt: receipt, profile: NativeArenaSessionProfile.MixedSevenD4);
            D4Snapshot startup = session.CopySnapshot();
            if (startup.Tick != 0 || startup.Dimension != 4 || startup.CanonicalHash != receipt.CanonicalHash)
            {
                throw new InvalidOperationException(
                    "MixedSeven startup snapshot did not match the generation-2 bootstrap receipt.");
            }

            session._protocolTick = startup.Tick;
            return session;
        }
        catch
        {
            if (session is not null)
            {
                session.Dispose();
            }
            else
            {
                handle.Dispose();
            }

            throw;
        }
    }

    /// <summary>
    /// Verifies a MixedSeven factory handoff before the temporary bootstrap
    /// owner returns. This is intentionally a copied snapshot check; no
    /// canonical state is reconstructed in managed code.
    /// </summary>
    internal static void VerifyMixedSevenStartupSnapshot(
        ArenaSimulationSafeHandle handle, MixedSevenProductionBootstrapReceipt receipt)
    {
        ArgumentNullException.ThrowIfNull(handle);
        ArgumentNullException.ThrowIfNull(receipt);
        AbiV2Layout.VerifyManagedLayout();
        EnsureCapabilities();
        NativeSnapshotV2 native = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_copy_snapshot_v2(
            handle.OpaqueValue, ref native, 144, ref required), "copy MixedSeven startup snapshot");
        RequireOutput(required, 144, native.StructSize, native.AbiVersion, "MixedSeven startup snapshot");
        if (receipt.CanonicalHash == 0 || native.Tick != 0 || native.Dimension != 4 ||
            native.CanonicalHash != receipt.CanonicalHash)
        {
            throw new InvalidOperationException(
                "MixedSeven factory handoff canonical hash does not match its startup snapshot.");
        }
    }

    public D4Snapshot CopySnapshot()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            NativeSnapshotV2 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_snapshot_v2(
                _handle.OpaqueValue, ref native, 144, ref required), "copy D4 snapshot");
            RequireOutput(required, 144, native.StructSize, native.AbiVersion, "D4 snapshot");
            return ToSnapshot(native);
        }
    }

    public D4Projection CopyD4Projection()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            NativeProjectionV2 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_d4_projection_v2(
                _handle.OpaqueValue, ref native, 104, ref required), "copy D4 projection");
            RequireOutput(required, 104, native.StructSize, native.AbiVersion, "D4 projection");
            return ToProjection(native);
        }
    }

    /// <summary>
    /// Copies the native D5 semantic presentation view. This is a value-only
    /// observation; existing v7 preview and intent methods remain the sole D5
    /// command boundary.
    /// </summary>
    public D5SemanticProjectionV1 CopyD5SemanticProjection()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD5CapabilitiesForSession();
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_d5_projection_v1(
                _handle.OpaqueValue, ref _d5ProjectionNativeCopy, AbiD5ProjectionV1Layout.ProjectionBytes, ref required),
                "copy D5 semantic projection");
            if (required != AbiD5ProjectionV1Layout.ProjectionBytes)
                throw new InvalidOperationException("Native D5 semantic projection size mismatch.");
            NativeD5Projection.CopyFromNative(_d5ProjectionNativeCopy, _d5ProjectionManagedCopy);
            return _d5ProjectionManagedCopy;
        }
    }

    /// <summary>
    /// Copies the native-owned D5 continuity and aftermath state. The copy is
    /// disclosure only: it cannot select a choice or authorize a route.
    /// </summary>
    public D5ConsequenceV1 CopyD5Consequence()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            AbiD5ConsequenceV1Layout.VerifyManagedLayout();
            NativeD5ConsequenceV1 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_d5_consequence_v1(
                _handle.OpaqueValue, ref native, AbiD5ConsequenceV1Layout.ConsequenceBytes, ref required),
                "copy D5 consequence");
            RequireD5Consequence(required, native);
            return ToD5Consequence(native);
        }
    }

    /// <summary>Copies the bounded faction claim and currently available causal evidence.</summary>
    public D5DeceptionV1 CopyD5Deception()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            AbiD5ConsequenceV1Layout.VerifyManagedLayout();
            NativeD5DeceptionV2 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_d5_deception_v2(
                _handle.OpaqueValue, ref native, AbiD5ConsequenceV1Layout.DeceptionBytes, ref required),
                "copy D5 deception evidence");
            NativeD5DeceptionV1 source = native.Base;
            if (required != AbiD5ConsequenceV1Layout.DeceptionBytes ||
                source.StructSize != required || source.AbiVersion != AbiD5ConsequenceV1Layout.Version2 ||
                source.CampaignHash == 0 || source.DeceptionDigest == 0 ||
                source.EvidenceChainHead == 0 || source.ContinuityDigest == 0 ||
                source.TruthEventId == 0 || source.ConfrontationEventId == 0 ||
                source.DeceiverFactionContentId == 0 || source.HarmedFactionContentId == 0 ||
                source.DeceiverFactionContentId == source.HarmedFactionContentId ||
                source.AvailableEvidenceCount is < 1 or > 2 ||
                source.Phase > D5RevelationPhaseV1.Confronted ||
                source.Mode != D5DeceptionModeV1.ConcealDownstreamVictims ||
                source.PresentedClaimEvidenceId == 0 || source.RevelationEvidenceId == 0 ||
                source.CausalChainHead == 0 ||
                native.PerspectiveCount != (source.Phase == D5RevelationPhaseV1.Confronted ? 4 : 2) ||
                source.ReservedMustBeZero0 != 0 || source.ReservedMustBeZero1 != 0 ||
                source.ReservedMustBeZero2 != 0 || source.ReservedMustBeZero3 != 0 ||
                native.ReservedMustBeZero4 != 0 || native.ReservedMustBeZero5 != 0 ||
                native.ReservedMustBeZero6 != 0 || native.ReservedMustBeZero7 != 0 ||
                native.ReservedMustBeZero8 != 0 || native.ReservedMustBeZero9 != 0 ||
                native.ReservedMustBeZero10 != 0 ||
                !ValidD5AccountabilityPerspective(native.Perspective0,
                    D5AccountabilityObserverV1.Player, 0, 0) ||
                !ValidD5AccountabilityPerspective(native.Perspective1,
                    D5AccountabilityObserverV1.DeceiverFaction,
                    source.DeceiverFactionContentId, 0) ||
                (source.Phase == D5RevelationPhaseV1.Confronted &&
                 (!ValidD5AccountabilityPerspective(native.Perspective2,
                     D5AccountabilityObserverV1.HarmedFaction,
                     source.HarmedFactionContentId, 0) ||
                  !ValidD5AccountabilityPerspective(native.Perspective3,
                     D5AccountabilityObserverV1.HarmedActor,
                     source.HarmedActorUniverseGeneration,
                     source.HarmedActorSpawnSerial))))
            {
                throw new InvalidOperationException("Native D5 deception evidence is malformed.");
            }
            D5AccountabilityPerspectiveV1[] perspectives =
                new D5AccountabilityPerspectiveV1[native.PerspectiveCount];
            perspectives[0] = ToD5AccountabilityPerspective(native.Perspective0);
            perspectives[1] = ToD5AccountabilityPerspective(native.Perspective1);
            if (native.PerspectiveCount == 4)
            {
                perspectives[2] = ToD5AccountabilityPerspective(native.Perspective2);
                perspectives[3] = ToD5AccountabilityPerspective(native.Perspective3);
            }
            return new(source.SourceGeneration, source.CampaignHash, source.DeceptionDigest,
                source.EvidenceChainHead, source.ContinuityDigest, source.TruthEventId,
                source.ConfrontationEventId, source.DeceiverFactionContentId,
                source.HarmedFactionContentId, source.HarmedActorUniverseGeneration,
                source.HarmedActorSpawnSerial, source.Phase, source.Mode,
                source.AvailableEvidenceCount, source.PlayerBeliefConfidenceBasisPoints,
                source.DeceiverBeliefConfidenceBasisPoints,
                source.HarmedBeliefConfidenceBasisPoints, source.PresentedDisclosedFields,
                source.PresentedConcealedFields, source.PresentedClaimEvidenceId,
                source.RevelationEvidenceId, source.CausalChainHead, perspectives);
        }
    }

    /// <summary>Commits the harmed faction's confrontation and reveals the causal trace.</summary>
    public D5ConfrontationReceiptV1 ConfrontD5Deception(
        ulong expectedCampaignHash, ulong expectedEvidenceChainHead)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            AbiD5ConsequenceV1Layout.VerifyManagedLayout();
            NativeD5ConfrontationRequestV1 request = new()
            {
                StructSize = AbiD5ConsequenceV1Layout.ConfrontationRequestBytes,
                AbiVersion = AbiD5ConsequenceV1Layout.Version,
                ExpectedCampaignHash = expectedCampaignHash,
                ExpectedEvidenceChainHead = expectedEvidenceChainHead,
            };
            NativeD5ConfrontationReceiptV1 native = default;
            uint required = 0;
            ArenaResult result = NativeMethods.arena_simulation_confront_d5_deception_v1(
                _handle.OpaqueValue, ref request, ref native,
                AbiD5ConsequenceV1Layout.ConfrontationReceiptBytes, ref required);
            if (result is not ArenaResult.Ok and not ArenaResult.D5ConfrontationRejected)
                ThrowOnFailure(result, "confront D5 deception");
            bool committed = native.Committed != 0;
            if (required != AbiD5ConsequenceV1Layout.ConfrontationReceiptBytes ||
                native.StructSize != required || native.AbiVersion != AbiD5ConsequenceV1Layout.Version ||
                native.Status > D5ConfrontationStatusV1.Invalid ||
                committed != (native.Status == D5ConfrontationStatusV1.Committed) ||
                native.Phase > (byte)D5RevelationPhaseV1.Confronted ||
                native.AvailableEvidenceCount is < 1 or > 2 || native.CampaignHash == 0 ||
                native.DeceptionDigest == 0 || native.EvidenceChainHead == 0 ||
                native.TruthEventId == 0 || native.ConfrontationEventId == 0)
            {
                throw new InvalidOperationException("Native D5 confrontation receipt is malformed.");
            }
            return new(native.Status, committed, (D5RevelationPhaseV1)native.Phase,
                native.AvailableEvidenceCount, native.CampaignHash,
                native.DeceptionDigest, native.EvidenceChainHead,
                native.TruthEventId, native.ConfrontationEventId);
        }
    }

    /// <summary>
    /// Commits one of the two explicit D5 aftermath choices against exact
    /// copied campaign and consequence freshness. Native code remains the
    /// sole authority for its actor, faction, scar, and route consequences.
    /// </summary>
    public D5AftermathReceiptV1 ChooseD5Aftermath(
        D5AftermathChoiceV1 choice, ulong expectedCampaignHash,
        ulong expectedConsequenceHead)
    {
        if (choice is not D5AftermathChoiceV1.BindWitness and
            not D5AftermathChoiceV1.SealWake)
        {
            throw new ArgumentOutOfRangeException(nameof(choice));
        }
        lock (_gate)
        {
            ThrowIfDisposed();
            AbiD5ConsequenceV1Layout.VerifyManagedLayout();
            NativeD5AftermathRequestV1 request = new()
            {
                StructSize = AbiD5ConsequenceV1Layout.RequestBytes,
                AbiVersion = AbiD5ConsequenceV1Layout.Version,
                Choice = choice,
                ExpectedCampaignHash = expectedCampaignHash,
                ExpectedConsequenceHead = expectedConsequenceHead,
            };
            NativeD5AftermathReceiptV1 native = default;
            uint required = 0;
            ArenaResult result = NativeMethods.arena_simulation_choose_d5_aftermath_v1(
                _handle.OpaqueValue, ref request, ref native,
                AbiD5ConsequenceV1Layout.ReceiptBytes, ref required);
            if (result is not ArenaResult.Ok and not ArenaResult.D5AftermathRejected)
            {
                ThrowOnFailure(result, "choose D5 aftermath");
            }
            RequireD5AftermathReceipt(required, native, result);
            return new(native.Status, native.Committed != 0,
                (D5AftermathChoiceV1)native.Choice,
                (D5RouteConditionV1)native.RouteCondition,
                native.RecoveryRouteAvailable != 0, native.CampaignHash,
                native.ConsequenceDigest, native.ConsequenceHead,
                native.AffectedFactionContentId,
                native.AffectedFactionStewardshipDelta,
                native.AffectedScarEventId);
        }
    }

    /// <summary>Copies the active native D6 topology observation without reconstructing authority in managed code.</summary>
    public NativeD6SemanticPacket CopyD6SemanticPacket()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD6CapabilitiesForSession();
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_d6_semantic_v1(
                _handle.OpaqueValue, ref _d6SemanticNativeCopy, AbiD6V1Layout.SemanticBytes, ref required),
                "copy D6 semantic packet");
            if (required != AbiD6V1Layout.SemanticBytes)
                throw new InvalidOperationException("Native D6 semantic packet size mismatch.");
            NativeD6Semantic.CopyFromNative(_d6SemanticNativeCopy, _d6SemanticManagedCopy);
            return _d6SemanticManagedCopy;
        }
    }

    /// <summary>Copies all seven canonical D4 resident roles without exposing mutable native state.</summary>
    public MixedSevenSemanticSnapshotV1 CopyMixedSevenSemanticSnapshot()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            if (_profile != NativeArenaSessionProfile.MixedSevenD4)
                throw new InvalidOperationException("MixedSeven semantics require a MixedSeven-admitted handle.");
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_mixed_seven_semantic_v1(
                _handle.OpaqueValue, ref _mixedSevenSemanticNativeCopy,
                AbiMixedSevenSemanticV1Layout.SemanticBytes, ref required), "copy MixedSeven semantic roster");
            if (required != AbiMixedSevenSemanticV1Layout.SemanticBytes)
                throw new InvalidOperationException("Native MixedSeven semantic size mismatch.");
            _mixedSevenSemanticManagedCopy.Overwrite(_mixedSevenSemanticNativeCopy);
            return _mixedSevenSemanticManagedCopy;
        }
    }

    public D6AdmissionReceiptV1 CutOverToD6(ulong expectedD5CampaignHash, bool cancellationRequested = false)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD6CapabilitiesForSession();
            var request = new NativeD6CutoverRequestV1 { StructSize = AbiD6V1Layout.CutoverRequestBytes,
                AbiVersion = AbiD6V1Layout.Version, ExpectedD5CampaignHash = expectedD5CampaignHash,
                CancellationRequested = cancellationRequested ? 1U : 0U };
            NativeD6AdmissionReceiptV1 receipt = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_cut_over_to_d6_v1(_handle.OpaqueValue, ref request,
                ref receipt, AbiD6V1Layout.AdmissionReceiptBytes, ref required), "cut over to D6");
            if (required != AbiD6V1Layout.AdmissionReceiptBytes || receipt.StructSize != required ||
                receipt.AbiVersion != AbiD6V1Layout.Version || receipt.AdmissionKind != 1 || receipt.Committed != 1 ||
                receipt.PredecessorCampaignHash != expectedD5CampaignHash || receipt.PredecessorD5ImageDigest == 0 ||
                receipt.D6CanonicalHash == 0 || receipt.ProposalDigest == 0 || receipt.AuthorityHead == 0 ||
                receipt.SampledTick == 0)
                throw new InvalidOperationException("Native D6 admission receipt was malformed.");
            return new(true, receipt.PredecessorCampaignHash, receipt.PredecessorD5ImageDigest,
                receipt.D6CanonicalHash, receipt.ProposalDigest, receipt.AuthorityHead, receipt.SampledTick);
        }
    }

    public byte[] ExportD6Wire()
    {
        lock (_gate)
        {
            ThrowIfDisposed(); uint required = 0;
            ArenaResult negotiation = NativeMethods.arena_simulation_export_d6_wire_v1(_handle.OpaqueValue, null, 0, ref required);
            if (negotiation != ArenaResult.BufferTooSmall || required == 0 || required > 14_745_856)
                ThrowOnFailure(negotiation, "size D6 wire image");
            var bytes = new byte[required]; uint copied = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_export_d6_wire_v1(_handle.OpaqueValue, bytes, required, ref copied),
                "export D6 wire image");
            if (copied != required) throw new InvalidOperationException("Native D6 wire size changed during the serialized export.");
            return bytes;
        }
    }

    public D6AdmissionReceiptV1 ImportD6Wire(byte[] bytes, bool cancellationRequested = false)
    {
        ArgumentNullException.ThrowIfNull(bytes);
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD6CapabilitiesForSession();
            if (bytes.Length is 0 or > 14_745_856) throw new ArgumentOutOfRangeException(nameof(bytes));
            var request = new NativeD6ImportRequestV1 { StructSize = AbiD6V1Layout.ImportRequestBytes,
                AbiVersion = AbiD6V1Layout.Version, CancellationRequested = cancellationRequested ? 1U : 0U };
            NativeD6AdmissionReceiptV1 receipt = default; uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_import_d6_wire_v1(_handle.OpaqueValue, bytes,
                checked((uint)bytes.Length), ref request, ref receipt, AbiD6V1Layout.AdmissionReceiptBytes, ref required),
                "import D6 wire image");
            if (required != AbiD6V1Layout.AdmissionReceiptBytes || receipt.StructSize != required ||
                receipt.AbiVersion != AbiD6V1Layout.Version || receipt.AdmissionKind != 2 || receipt.Committed != 1 ||
                receipt.PredecessorCampaignHash == 0 || receipt.PredecessorD5ImageDigest == 0 ||
                receipt.D6CanonicalHash == 0 || receipt.ProposalDigest == 0 || receipt.AuthorityHead == 0 ||
                receipt.SampledTick == 0)
                throw new InvalidOperationException("Native D6 cold-admission receipt was malformed.");
            return new(true, receipt.PredecessorCampaignHash, receipt.PredecessorD5ImageDigest,
                receipt.D6CanonicalHash, receipt.ProposalDigest, receipt.AuthorityHead, receipt.SampledTick);
        }
    }

    public D6IntentReceiptV1 SubmitD6Intent(D6IntentKindV1 kind, ulong routeId, ulong transitionId,
        ulong authorityHead, ulong targetTick)
    {
        lock (_gate)
        {
            ThrowIfDisposed(); EnsureD6CapabilitiesForSession();
            var intent = new NativeD6IntentV1 { StructSize = AbiD6V1Layout.IntentBytes,
                AbiVersion = AbiD6V1Layout.Version, Kind = (uint)kind, RouteId = routeId,
                TransitionId = transitionId, AuthorityHead = authorityHead, TargetTick = targetTick };
            NativeD6IntentReceiptV1 receipt = default; uint required = 0;
            ArenaResult result = NativeMethods.arena_simulation_submit_d6_intent_v1(_handle.OpaqueValue,
                ref intent, ref receipt, AbiD6V1Layout.IntentReceiptBytes, ref required);
            if (result is not (ArenaResult.Ok or ArenaResult.D6IntentRejected)) ThrowOnFailure(result, "submit D6 intent");
            if (required != AbiD6V1Layout.IntentReceiptBytes || receipt.StructSize != required ||
                receipt.AbiVersion != AbiD6V1Layout.Version || receipt.Status > 11 || receipt.Committed > 1 ||
                (receipt.Committed == 1) != (receipt.Status == 0) || receipt.CanonicalHead == 0 ||
                (result == ArenaResult.Ok) != (receipt.Status == 0) ||
                (result == ArenaResult.D6IntentRejected) != (receipt.Status != 0))
                throw new InvalidOperationException("Native D6 intent receipt was malformed.");
            return new((D6IntentStatusV1)receipt.Status, receipt.Committed != 0, receipt.CanonicalHead, receipt.CommittedTick);
        }
    }

    private void EnsureD6CapabilitiesForSession()
    {
        if (_d6CapabilitiesVerified) return;
        if (!_d6LayoutVerified) { AbiD6V1Layout.VerifyManagedLayout(); _d6LayoutVerified = true; }
        NativeD6CapabilitiesV1 capabilities = default; uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_get_d6_capabilities_v1(
            ref capabilities, AbiD6V1Layout.CapabilitiesBytes, ref required), "query D6 capabilities");
        if (required != AbiD6V1Layout.CapabilitiesBytes || capabilities.StructSize != required ||
            capabilities.AbiVersion != AbiD6V1Layout.Version || capabilities.FeatureFlags != 0x6f ||
            capabilities.Dimension != 6 || capabilities.AxisCount != 6 || capabilities.RouteCount != 2 ||
            capabilities.TranscriptCapacity != 25 || capabilities.MaximumWireBytes != 14_745_856)
            throw new InvalidOperationException("Native D6 capabilities do not match the managed bounded contract.");
        _d6CapabilitiesVerified = true;
    }

    /// <summary>
    /// Copies the same-handle campaign observation.  This does not activate
    /// D5, create a world, or infer a fifth axis in managed code.
    /// </summary>
    public D5CampaignSnapshotV7 CopyD5CampaignSnapshot()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD5Capabilities();
            var native = new NativeD5CampaignSnapshotV7 { Axes = new long[AbiV7Layout.AxisCount] };
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_d5_campaign_snapshot_v7(
                _handle.OpaqueValue, ref native, AbiV7Layout.CampaignSnapshotBytes, ref required),
                "copy D5 campaign snapshot");
            RequireD5CampaignSnapshot(required, native);
            return ToD5CampaignSnapshot(native);
        }
    }

    /// <summary>
    /// Requests the native atomic D4-to-D5 handoff on this existing handle.
    /// The receipt is returned for expected cancellation, stale-source, and
    /// incomplete-completion outcomes; those outcomes publish no new D5
    /// authority. Transport and contract failures still throw.
    /// </summary>
    public D5CutoverReceiptV7 CutOverToD5(ulong expectedD4CanonicalHash = 0, bool cancellationRequested = false)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD5Capabilities();
            var request = new NativeD5CutoverRequestV7
            {
                StructSize = AbiV7Layout.CutoverRequestBytes,
                AbiVersion = AbiV7Layout.Version,
                ExpectedD4CanonicalHash = expectedD4CanonicalHash,
                CancellationRequested = cancellationRequested ? 1U : 0U,
                ReservedMustBeZero = 0,
            };
            NativeD5CutoverReceiptV7 native = default;
            uint required = 0;
            ArenaResult result = NativeMethods.arena_simulation_cut_over_to_d5_v7(
                _handle.OpaqueValue, ref request, ref native, AbiV7Layout.CutoverReceiptBytes, ref required);
            if (result is not ArenaResult.Ok and not ArenaResult.D5CutoverCompletionRequired and
                not ArenaResult.D5CutoverStale and not ArenaResult.D5CutoverCancelled and
                not ArenaResult.D5CutoverRejected)
            {
                ThrowOnFailure(result, "cut over to D5");
            }
            RequireD5CutoverReceipt(required, native, result);
            return ToD5CutoverReceipt(native);
        }
    }

    /// <summary>Copies at most two native-disclosed D5 route choices.</summary>
    public IReadOnlyList<D5RoutePreviewV7> CopyD5RoutePreviews()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD5Capabilities();
            NativeD5RoutePreviewsV7 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_copy_d5_route_previews_v7(
                _handle.OpaqueValue, ref native, AbiV7Layout.RoutePreviewsBytes, ref required),
                "copy D5 route previews");
            RequireD5RoutePreviews(required, native);
            return new[] { ToD5RoutePreview(native.Route0), ToD5RoutePreview(native.Route1) };
        }
    }

    /// <summary>
    /// Acquires the one ordinary edge currently authorized for the selected
    /// route. It is a native disclosure copy, not a topology import: managed
    /// code receives no route enumeration and may not substitute an edge.
    /// </summary>
    public D5RouteStepPreviewV7 AcquireD5RouteStepPreview(ulong routeId, uint stepIndex)
    {
        if (routeId == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(routeId));
        }

        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD5Capabilities();
            var native = new NativeD5RouteStepPreviewV7 { TargetAxes = new long[AbiV7Layout.AxisCount] };
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_acquire_d5_route_step_preview_v7(
                _handle.OpaqueValue, routeId, stepIndex, ref native, AbiV7Layout.RouteStepPreviewBytes, ref required),
                "acquire D5 route-step preview");
            RequireD5RouteStepPreview(required, native, routeId, stepIndex);
            if (native.Ready == 0 || native.StepKind != D5RouteStepKindV7.OrdinaryEdge)
            {
                throw new InvalidOperationException("Native D5 route-step preview did not disclose an ordinary edge at this campaign head.");
            }
            return ToD5RouteStepPreview(native, _d5RouteStepPreviewOrigin);
        }
    }

    /// <summary>
    /// Acquires an exact native seam preview.  The returned object is a copy,
    /// but its internal POD is retained solely so this same session can hand
    /// the unmodified bytes back to native for CommitSeam validation.
    /// </summary>
    public D5SeamPreviewV7 AcquireD5SeamPreview(ulong routeId)
    {
        if (routeId == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(routeId));
        }

        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD5Capabilities();
            var native = new NativeD5SeamPreviewV7 { DestinationAxes = new long[AbiV7Layout.AxisCount] };
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_acquire_d5_seam_preview_v7(
                _handle.OpaqueValue, routeId, ref native, AbiV7Layout.SeamPreviewBytes, ref required),
                "acquire D5 seam preview");
            RequireD5SeamPreview(required, native, routeId);
            if (native.Ready == 0)
            {
                throw new InvalidOperationException("Native D5 seam preview is unavailable at this campaign observation.");
            }
            return ToD5SeamPreview(native, _d5SeamPreviewOrigin);
        }
    }

    /// <summary>
    /// Submits one legal D5 intent with caller-provided facts only where the
    /// public v7 disclosure has actually supplied them.  CommitSeam accepts
    /// only an exact copied preview from this session; all other intents
    /// reject a preview.  This API cannot manufacture hidden route steps.
    /// </summary>
    public D5IntentReceiptV7 SubmitD5Intent(
        D5IntentKindV7 kind, ulong routeId, ulong transitionId, ulong authorityHead,
        ulong targetTick = 0, D5SeamPreviewV7? seamPreview = null)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            EnsureD5Capabilities();
            bool requiresPreview = kind == D5IntentKindV7.CommitSeam;
            if (requiresPreview != (seamPreview is not null))
            {
                throw new ArgumentException("Only CommitSeam requires an exact D5 seam preview.", nameof(seamPreview));
            }
            if (seamPreview is not null && !ReferenceEquals(seamPreview.Origin, _d5SeamPreviewOrigin))
            {
                throw new ArgumentException("The D5 seam preview belongs to another native session.", nameof(seamPreview));
            }

            var intent = new NativeD5IntentV7
            {
                StructSize = AbiV7Layout.IntentBytes,
                AbiVersion = AbiV7Layout.Version,
                Kind = kind,
                ReservedMustBeZero = 0,
                RouteId = routeId,
                TransitionId = transitionId,
                AuthorityHead = authorityHead,
                TargetTick = targetTick,
            };
            NativeD5IntentReceiptV7 native = default;
            uint required = 0;
            ArenaResult result;
            if (seamPreview is null)
            {
                result = NativeMethods.arena_simulation_submit_d5_intent_v7(
                    _handle.OpaqueValue, ref intent, IntPtr.Zero, ref native,
                    AbiV7Layout.IntentReceiptBytes, ref required);
            }
            else
            {
                NativeD5SeamPreviewV7 preview = seamPreview.NativeValue;
                result = NativeMethods.arena_simulation_submit_d5_intent_v7(
                    _handle.OpaqueValue, ref intent, ref preview, ref native,
                    AbiV7Layout.IntentReceiptBytes, ref required);
            }
            ThrowOnFailure(result, "submit D5 intent");
            RequireD5IntentReceipt(required, native);
            return ToD5IntentReceipt(native);
        }
    }

    /// <summary>
    /// Traverses only the exact current ordinary edge disclosed by native for
    /// this session. The ABI checks route, transition, and authority head;
    /// this origin check prevents cross-session preview substitution before a
    /// native command is even constructed.
    /// </summary>
    public D5IntentReceiptV7 SubmitD5RouteStep(D5RouteStepPreviewV7 step)
    {
        ArgumentNullException.ThrowIfNull(step);
        lock (_gate)
        {
            ThrowIfDisposed();
            if (!ReferenceEquals(step.Origin, _d5RouteStepPreviewOrigin))
            {
                throw new ArgumentException("The D5 route-step preview belongs to another native session.", nameof(step));
            }
            if (!step.Ready || step.StepKind != D5RouteStepKindV7.OrdinaryEdge)
            {
                throw new ArgumentException("Only a ready native ordinary-edge route-step preview can be submitted.", nameof(step));
            }
            return SubmitD5Intent(D5IntentKindV7.TraverseOrdinaryEdge, step.RouteId,
                step.TransitionId, step.AuthorityHead);
        }
    }

    /// <summary>
    /// Copies the fixed, caller-owned D4 Safe CPU frame and its receipt from
    /// native presentation.  It neither queues nor advances simulation work.
    /// The new frame is published only after the native result and every
    /// negotiated size/layout stamp have been verified.
    /// </summary>
    public D4SafeRgbaFrame RenderD4SafeFrame(D4CameraFrame camera, CancellationToken cancellationToken = default)
    {
        camera.Validate();

        lock (_gate)
        {
            ThrowIfDisposed();
            AbiV3Layout.VerifyManagedLayout();
            EnsureRenderCapabilities();

            var request = new NativeD4RenderRequestV3
            {
                StructSize = 48,
                AbiVersion = AbiV3Layout.Version,
                Width = AbiV3Layout.SafeWidth,
                Height = AbiV3Layout.SafeHeight,
                RowStrideBytes = AbiV3Layout.SafeRowBytes,
                CancellationRequested = cancellationToken.IsCancellationRequested ? 1U : 0U,
                CameraId = camera.CameraId,
                CameraRevision = camera.CameraRevision,
                CameraAxis0 = camera.Axis0,
                CameraAxis1 = camera.Axis1,
                CameraAxis2 = camera.Axis2,
                CameraSign0 = camera.Sign0,
                CameraSign1 = camera.Sign1,
                CameraSign2 = camera.Sign2,
                Reserved0 = 0,
                Reserved1 = 0,
            };
            byte[] rgba = new byte[AbiV3Layout.SafeRgbaBytes];
            NativeD4RenderReceiptV3 nativeReceipt = default;
            uint requiredRgba = 0;
            uint requiredReceipt = 0;
            ArenaResult result = NativeMethods.arena_simulation_render_d4_slice_v3(
                _handle.OpaqueValue, ref request, rgba, (uint)rgba.Length, ref nativeReceipt,
                AbiV3Layout.RenderReceiptBytes, ref requiredRgba, ref requiredReceipt);
            if (result == ArenaResult.RenderCancelled)
            {
                throw new OperationCanceledException("Native D4 Safe render was cancelled before frame publication.", cancellationToken);
            }

            ThrowOnFailure(result, "render D4 Safe frame");
            RequireRenderOutput(requiredRgba, requiredReceipt, nativeReceipt);
            return new D4SafeRgbaFrame(rgba, ToRenderReceipt(nativeReceipt), camera);
        }
    }

    /// <summary>
    /// Exports one exact portable resumable artifact from the authoritative
    /// native handle. The byte array is published only after the native
    /// size-negotiated copy succeeds; managed code never serializes a snapshot.
    /// </summary>
    public byte[] ExportResumableSave()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            NativeCapabilitiesV5 capabilities = EnsureV5Capabilities(AbiV5Layout.ResumableSaveExportFeature);
            return CopyArtifactLocked(capabilities.MaximumArtifactBytes,
                NativeMethods.arena_simulation_export_resumable_v5, "export resumable save");
        }
    }

    /// <summary>Exports the native-owned bounded replay witness as copied bytes.</summary>
    public byte[] ExportReplay()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            NativeCapabilitiesV5 capabilities = EnsureV5Capabilities(AbiV5Layout.ReplayExportFeature);
            return CopyArtifactLocked(capabilities.MaximumArtifactBytes,
                NativeMethods.arena_simulation_export_replay_v5, "export replay");
        }
    }

    /// <summary>
    /// Requests an atomic native replacement from an already-owned portable
    /// artifact. The input is never parsed or augmented in C#; failed decode,
    /// validation, or import leaves both native state and managed protocol
    /// publication unchanged.
    /// </summary>
    public PersistenceRestoreReceipt ReplaceFromResumableSave(byte[] artifact)
    {
        ArgumentNullException.ThrowIfNull(artifact);
        lock (_gate)
        {
            ThrowIfDisposed();
            NativeCapabilitiesV5 capabilities = EnsureV5Capabilities(AbiV5Layout.ResumableSaveReplaceFeature);
            if (artifact.Length is 0 || (uint)artifact.Length > capabilities.MaximumArtifactBytes)
            {
                throw new ArgumentOutOfRangeException(nameof(artifact), "The artifact exceeds the negotiated native save budget.");
            }

            NativeSimulationRestoreReceiptV5 nativeReceipt = default;
            uint requiredReceipt = 0;
            ArenaResult result = NativeMethods.arena_simulation_replace_from_resumable_v5(
                _handle.OpaqueValue, artifact, (uint)artifact.Length, ref nativeReceipt,
                AbiV5Layout.PersistenceRestoreReceiptBytes, ref requiredReceipt);
            ThrowOnFailure(result, "replace simulation from resumable save");
            RequireRestoreReceipt(requiredReceipt, nativeReceipt, (uint)artifact.Length);

            // Publication occurs after every native receipt check. The bridge
            // copies the exact public issuer-0 sequence; zero means exhausted.
            _protocolTick = nativeReceipt.Tick;
            _nextIssuerSequence = nativeReceipt.NextIssuer0Sequence == 0
                ? ulong.MaxValue
                : nativeReceipt.NextIssuer0Sequence - 1;
            return ToRestoreReceipt(nativeReceipt);
        }
    }

    /// <summary>
    /// Queries the active native Scene3D device envelope. A false return is a
    /// truthful request to retain the v3 Safe route; it is not a managed scene
    /// substitute and it sends no simulation command.
    /// </summary>
    public bool TryGetScene3dDeviceLimits(out Scene3dDeviceLimits limits)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            return TryGetScene3dDeviceLimitsLocked(out limits);
        }
    }

    /// <summary>
    /// Renders a native projection copy into the supplied reusable two-buffer
    /// slot. C# validates the request but cannot construct a projection; the
    /// native receipt is the only publication authority for pixels and their
    /// disclosed simulation correlation facts.
    /// </summary>
    public Scene3dRenderReceipt RenderScene3d(
        Scene3dRenderRequest request,
        Scene3dFrameUploadBuffer upload,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(upload);
        lock (_gate)
        {
            ThrowIfDisposed();
            if (!TryGetScene3dDeviceLimitsLocked(out Scene3dDeviceLimits limits))
            {
                throw new NotSupportedException("Native Scene3D is unavailable; retain the D4 Safe v3 presentation route.");
            }

            request = request with { CancellationRequested = cancellationToken.IsCancellationRequested || request.CancellationRequested };
            request.Validate(limits);
            uint requestedBytes = RequiredRgbaBytes(request.RequestedWidth, request.RequestedHeight,
                request.EffectiveRequestedRowStrideBytes);
            upload.EnsureNativeOutputCapacity(requestedBytes);
            var nativeRequest = new NativeScene3dRenderRequestV5
            {
                StructSize = AbiV5Layout.Scene3dRenderRequestBytes,
                AbiVersion = AbiV5Layout.Version,
                RequestedWidth = request.RequestedWidth,
                RequestedHeight = request.RequestedHeight,
                RequestedRowStrideBytes = request.EffectiveRequestedRowStrideBytes,
                DetailPreference = (uint)request.DetailPreference,
                AccessibilityFlags = request.AccessibilityFlags,
                CameraProjection = (uint)request.Camera.Projection,
                CameraView = (uint)request.Camera.View,
                FieldOfViewDegrees = request.Camera.FieldOfViewDegrees,
                NearPlaneUnits = request.Camera.NearPlaneUnits,
                FarPlaneUnits = request.Camera.FarPlaneUnits,
                OrthographicSpanUnits = request.Camera.OrthographicSpanUnits,
                CancellationRequested = request.CancellationRequested ? 1U : 0U,
                CameraId = request.Camera.CameraId,
                CameraRevision = request.Camera.CameraRevision,
                PresentationRevision = request.PresentationRevision,
            };
            NativeScene3dRenderReceiptV5 nativeReceipt = default;
            uint requiredRgba = 0;
            uint requiredReceipt = 0;
            ArenaResult result = NativeMethods.arena_simulation_render_scene3d_v5(
                _handle.OpaqueValue, ref nativeRequest, upload.NativeOutputArray,
                (uint)upload.NativeOutputArray.Length, ref nativeReceipt,
                AbiV5Layout.Scene3dRenderReceiptBytes, ref requiredRgba, ref requiredReceipt);
            if (result == ArenaResult.BufferTooSmall)
            {
                if (requiredRgba == 0 || requiredRgba > requestedBytes ||
                    requiredReceipt != AbiV5Layout.Scene3dRenderReceiptBytes)
                {
                    throw new InvalidOperationException("Native Scene3D size negotiation exceeded the requested output envelope.");
                }

                // Native promises that this result changed only the two
                // required-size words. Grow the unpublished side, then retry
                // once with the exact caller-owned output capacity.
                upload.EnsureNativeOutputCapacity(requiredRgba);
                nativeReceipt = default;
                requiredRgba = 0;
                requiredReceipt = 0;
                result = NativeMethods.arena_simulation_render_scene3d_v5(
                    _handle.OpaqueValue, ref nativeRequest, upload.NativeOutputArray,
                    (uint)upload.NativeOutputArray.Length, ref nativeReceipt,
                    AbiV5Layout.Scene3dRenderReceiptBytes, ref requiredRgba, ref requiredReceipt);
            }
            if (result == ArenaResult.RenderCancelled)
            {
                throw new OperationCanceledException("Native Scene3D render was cancelled before frame publication.", cancellationToken);
            }

            ThrowOnFailure(result, "render Scene3D frame");
            Scene3dRenderReceipt receipt = RequireScene3dRenderOutput(
                requiredRgba, requiredReceipt, nativeReceipt, request, limits);
            upload.EnsureCapacity(receipt.Layout);
            upload.CopyCommittedFrame(upload.NativeOutputArray.AsSpan(0, checked((int)requiredRgba)), receipt);
            return receipt;
        }
    }

    public D4TransitionPreview AcquireD4TransitionPreview()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            NativeTransitionPreviewV2 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_acquire_d4_transition_preview_v2(
                _handle.OpaqueValue, ref native, 112, ref required), "acquire D4 transition preview");
            RequireOutput(required, 112, native.StructSize, native.AbiVersion, "D4 transition preview");
            return ToPreview(native, _previewOrigin);
        }
    }

    public TickReceipt SubmitSemanticAndAdvance(SemanticAction action)
    {
        if (action is not SemanticAction.MovePositiveAxis0 and not SemanticAction.MoveNegativeAxis0 and not SemanticAction.QSpectralStrike)
        {
            throw new ArgumentOutOfRangeException(nameof(action));
        }

        lock (_gate)
        {
            ThrowIfDisposed();
            ulong issuerSequenceBeforeSubmission = _nextIssuerSequence;
            NativeCommandV2 command = NextCommand((uint)action);
            ThrowOnFailure(NativeMethods.arena_simulation_submit_commands_v2(_handle.OpaqueValue, ref command, 1), "submit semantic D4 command");
            _nextIssuerSequence = command.IssuerSequence;
            return AdvanceTransactionLocked(issuerSequenceBeforeSubmission);
        }
    }

    /// <summary>
    /// Submits only the exact unmodified receipt acquired from this session.
    /// Native code re-derives it under the handle lock and rejects stale or
    /// tampered data without enqueueing a command.
    /// </summary>
    public TickReceipt SubmitTransitionAndAdvance(D4TransitionPreview preview)
    {
        ArgumentNullException.ThrowIfNull(preview);
        lock (_gate)
        {
            ThrowIfDisposed();
            if (!ReferenceEquals(preview.Origin, _previewOrigin))
            {
                throw new ArgumentException("The D4 preview belongs to another native session.", nameof(preview));
            }

            ulong issuerSequenceBeforeSubmission = _nextIssuerSequence;
            NativeCommandV2 command = NextCommand(actionKind: 4);
            NativeTransitionPreviewV2 nativePreview = preview.NativeValue;
            ThrowOnFailure(NativeMethods.arena_simulation_submit_d4_transition_v2(
                _handle.OpaqueValue, ref command, ref nativePreview), "submit D4 transition receipt");
            _nextIssuerSequence = command.IssuerSequence;
            return AdvanceTransactionLocked(issuerSequenceBeforeSubmission);
        }
    }

    public TickReceipt AdvanceOneTick()
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            return AdvanceLocked();
        }
    }

    /// <summary>
    /// Acquires a copied v4 semantic preview from this handle.  The preview is
    /// displayable but not editable: the exact native-issued POD is passed
    /// back unchanged and is re-derived under the native handle lock.
    /// </summary>
    public D4SemanticActionPreview AcquireSemanticActionPreview(SemanticActionV4 action)
    {
        if (!NeedsSemanticPreview(action))
        {
            throw new ArgumentOutOfRangeException(nameof(action), "This semantic action has no native preview contract.");
        }

        lock (_gate)
        {
            ThrowIfDisposed();
            NativeSemanticActionPreviewV4 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_acquire_semantic_action_preview_v4(
                _handle.OpaqueValue, (uint)action, ref native, AbiV4Layout.SemanticPreviewBytes, ref required),
                "acquire v4 semantic action preview");
            RequireSemanticPreviewOutput(required, native, action, "v4 semantic action preview");
            RequireSemanticPreviewSession(native);
            return ToSemanticPreview(native, action, _semanticPreviewOrigin);
        }
    }

    /// <summary>
    /// Verifies and cancels an exact current seam preview through the native
    /// v4 lifecycle seam.  It submits no command and advances no tick.
    /// </summary>
    public void CancelSemanticSeamPreview(D4SemanticActionPreview preview)
    {
        ArgumentNullException.ThrowIfNull(preview);
        lock (_gate)
        {
            ThrowIfDisposed();
            RequireSemanticPreviewOwnership(preview, SemanticActionV4.TransitionObservedSeam);
            NativeSemanticActionPreviewV4 native = preview.NativeValue;
            ThrowOnFailure(NativeMethods.arena_simulation_cancel_semantic_seam_preview_v4(_handle.OpaqueValue, ref native),
                "cancel v4 semantic seam preview");
        }
    }

    /// <summary>
    /// Performs exactly one fixed native tick. A legal Wait is always queued;
    /// an optional player action joins that same canonical-tick command batch.
    /// Preview facts are freshly acquired from this handle and never recreated
    /// in managed code.
    /// </summary>
    public TickReceipt SubmitFixedTick(ulong targetTick, SemanticActionV4? action = null)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            RequireNextTargetTick(targetTick);
            // Native admission clears the whole pending batch on a rejected
            // receipt.  The locally mirrored issuer sequence is therefore a
            // transaction: it advances while constructing the batch, then is
            // published only if that exact native tick commits.
            ulong issuerSequenceBeforeSubmission = _nextIssuerSequence;
            D4SemanticActionPreview? preview = null;
            if (action is { } semanticAction)
            {
                if (semanticAction == SemanticActionV4.RoutePulse &&
                    TryAcquireReadySemanticPreviewLocked(SemanticActionV4.GuardObjective, out D4SemanticActionPreview? guard))
                {
                    semanticAction = SemanticActionV4.GuardObjective;
                    action = semanticAction;
                    preview = guard;
                }
                if (semanticAction == SemanticActionV4.Wait)
                {
                    throw new ArgumentOutOfRangeException(nameof(action), "Wait is already the fixed-tick command.");
                }

                preview ??= NeedsSemanticPreview(semanticAction)
                    ? AcquireSemanticActionPreviewLocked(semanticAction)
                    : null;
            }

            SubmitSemanticLocked(SemanticActionV4.Wait, targetTick, preview: null);
            if (action is { } submittedAction)
            {
                SubmitSemanticLocked(submittedAction, targetTick, preview);
            }

            return AdvanceTransactionLocked(issuerSequenceBeforeSubmission);
        }
    }

    /// <summary>
    /// Queues at most one optional public-player semantic command and asks the
    /// native v6 production handle to compose it with exactly one resident
    /// Echo policy/fallback command and advance once. The caller cannot
    /// choose, inject, or mutate the Echo intent. A nonzero expected hash is
    /// an optional stale-source guard only and is never policy input.
    /// </summary>
    public LiveGhostAiTickReceiptV6 SubmitLiveGhostAiFixedTick(
        ulong targetTick, SemanticActionV4? action = null, ulong expectedCanonicalHash = 0)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            if (_productionBootstrapReceipt is null)
            {
                throw new InvalidOperationException(
                    "Live Echo-AI ticks require a receipt-backed native v6 production bootstrap session.");
            }

            RequireNextTargetTick(targetTick);
            EnsureLiveGhostAiCapabilities();
            if (action is not null && expectedCanonicalHash != 0)
            {
                // Native keeps caller commands for a v6 preflight stale-hash
                // rejection. A managed caller must not combine that retryable
                // preflight with a newly queued player command because it
                // would otherwise have no ABI operation for removing it.
                throw new ArgumentException(
                    "A nonzero live-AI stale-source guard may be used only when no player command is queued.",
                    nameof(expectedCanonicalHash));
            }
            ulong issuerSequenceBeforeSubmission = _nextIssuerSequence;
            D4SemanticActionPreview? preview = null;
            if (action is { } semanticAction)
            {
                if (semanticAction == SemanticActionV4.RoutePulse &&
                    TryAcquireReadySemanticPreviewLocked(SemanticActionV4.GuardObjective, out D4SemanticActionPreview? guard))
                {
                    semanticAction = SemanticActionV4.GuardObjective;
                    action = semanticAction;
                    preview = guard;
                }
                if (semanticAction == SemanticActionV4.Wait)
                {
                    throw new ArgumentOutOfRangeException(nameof(action),
                        "A production live-AI tick uses the native Echo command as its mandatory fixed-tick participant.");
                }

                preview ??= NeedsSemanticPreview(semanticAction)
                    ? AcquireSemanticActionPreviewLocked(semanticAction)
                    : null;
                SubmitSemanticLocked(semanticAction, targetTick, preview);
            }

            var request = new NativeLiveGhostAiTickRequestV6
            {
                StructSize = AbiV6LiveGhostAiLayout.RequestBytes,
                AbiVersion = AbiV6LiveGhostAiLayout.Version,
                ExpectedCanonicalHash = expectedCanonicalHash,
            };
            NativeLiveGhostAiTickReceiptV6 native = default;
            uint required = 0;
            ThrowOnFailure(NativeMethods.arena_simulation_advance_live_ghost_ai_tick_v6(
                _handle.OpaqueValue, ref request, ref native, AbiV6LiveGhostAiLayout.ReceiptBytes, ref required),
                "advance live Echo-AI fixed tick");
            LiveGhostAiTickReceiptV6 receipt = RequireLiveGhostAiReceipt(required, native, action is not null);
            if (receipt.Tick.Committed)
            {
                _protocolTick = receipt.Tick.CommittedTick;
            }
            else if (receipt.Status == LiveGhostAiTickStatusV6.TickRejected)
            {
                // v6 consumes caller commands only after a native simulation
                // admission attempt. A rejected fixed batch must therefore
                // not publish its provisional public issuer sequence.
                _nextIssuerSequence = issuerSequenceBeforeSubmission;
            }

            // Preflight statuses intentionally retain any existing pending
            // caller command. Retaining its issuer sequence is required for a
            // later v6 retry to submit the same normal command batch.

            return receipt;
        }
    }

    /// <summary>
    /// Submits one v4 semantic action for the next canonical tick and advances
    /// it. This direct helper is retained for the non-windowed diagnostic.
    /// </summary>
    public TickReceipt SubmitSemanticV4AndAdvance(SemanticActionV4 action)
    {
        lock (_gate)
        {
            ThrowIfDisposed();
            ulong targetTick = checked(_protocolTick + 1);
            ulong issuerSequenceBeforeSubmission = _nextIssuerSequence;
            D4SemanticActionPreview? preview = NeedsSemanticPreview(action)
                ? AcquireSemanticActionPreviewLocked(action)
                : null;
            SubmitSemanticLocked(action, targetTick, preview);
            return AdvanceTransactionLocked(issuerSequenceBeforeSubmission);
        }
    }

    /// <summary>
    /// Submits one exact native-issued v4 preview on the next canonical tick.
    /// This is intentionally preview-only: callers cannot supply identifiers
    /// or a payload, and cross-session, stale, and tampered previews remain
    /// native admission failures.
    /// </summary>
    public TickReceipt SubmitSemanticPreviewAndAdvance(D4SemanticActionPreview preview)
    {
        ArgumentNullException.ThrowIfNull(preview);
        lock (_gate)
        {
            ThrowIfDisposed();
            if (!NeedsSemanticPreview(preview.Action))
            {
                throw new ArgumentException("This semantic action has no preview submission contract.", nameof(preview));
            }

            ulong targetTick = checked(_protocolTick + 1);
            ulong issuerSequenceBeforeSubmission = _nextIssuerSequence;
            SubmitSemanticLocked(preview.Action, targetTick, preview);
            return AdvanceTransactionLocked(issuerSequenceBeforeSubmission);
        }
    }

    /// <summary>Disposes the native handle. Disposal does not persist or mutate a save.</summary>
    public void Dispose()
    {
        lock (_gate)
        {
            if (_disposed)
            {
                return;
            }

            _disposed = true;
            _handle.Dispose();
        }

        GC.SuppressFinalize(this);
    }

    private TickReceipt AdvanceLocked()
    {
        NativeTickReceiptV2 native = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_advance_one_tick_v2(
            _handle.OpaqueValue, ref native, 96, ref required), "advance D4 tick");
        RequireOutput(required, 96, native.StructSize, native.AbiVersion, "D4 tick receipt");
        var receipt = ToReceipt(native);
        if (receipt.Committed)
        {
            _protocolTick = receipt.CommittedTick;
        }
        return receipt;
    }

    /// <summary>
    /// Commits the managed issuer mirror only when the native fixed tick
    /// commits. Native clears a rejected pending batch atomically, so retaining
    /// its provisional command sequences would make future canonical hashes
    /// diverge even though canonical time did not advance.
    /// </summary>
    private TickReceipt AdvanceTransactionLocked(ulong issuerSequenceBeforeSubmission)
    {
        TickReceipt receipt = AdvanceLocked();
        if (!receipt.Committed)
        {
            _nextIssuerSequence = issuerSequenceBeforeSubmission;
        }

        return receipt;
    }

    private NativeCommandV2 NextCommand(uint actionKind)
    {
        if (_protocolTick == ulong.MaxValue || _nextIssuerSequence == ulong.MaxValue)
        {
            throw new InvalidOperationException("The native D4 protocol counter cannot advance further.");
        }

        return new NativeCommandV2
        {
            StructSize = 64,
            AbiVersion = AbiV2Layout.Version,
            SessionId = _configuration.SessionId,
            TargetTick = _protocolTick + 1,
            IssuerId = D4LocalPlayerChannel,
            ActorId = D4LocalPlayerChannel,
            IssuerSequence = _nextIssuerSequence + 1,
            ActionKind = actionKind,
            TickPipelineVersion = _configuration.TickPipelineVersion,
            RulesetGeneration = _configuration.RulesetGeneration,
            ContentCompatibilityGeneration = _configuration.ContentCompatibilityGeneration,
        };
    }

    private D4SemanticActionPreview AcquireSemanticActionPreviewLocked(SemanticActionV4 action)
    {
        NativeSemanticActionPreviewV4 native = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_acquire_semantic_action_preview_v4(
            _handle.OpaqueValue, (uint)action, ref native, AbiV4Layout.SemanticPreviewBytes, ref required),
            "acquire v4 semantic action preview");
        RequireSemanticPreviewOutput(required, native, action, "v4 semantic action preview");
        RequireSemanticPreviewSession(native);
        if (native.Ready == 0)
        {
            throw new InvalidOperationException($"Native v4 {action} preview is unavailable at the observed tick.");
        }

        return ToSemanticPreview(native, action, _semanticPreviewOrigin);
    }

    private bool TryAcquireReadySemanticPreviewLocked(SemanticActionV4 action, out D4SemanticActionPreview? preview)
    {
        NativeSemanticActionPreviewV4 native = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_acquire_semantic_action_preview_v4(
            _handle.OpaqueValue, (uint)action, ref native, AbiV4Layout.SemanticPreviewBytes, ref required),
            "acquire optional v4 semantic action preview");
        RequireSemanticPreviewOutput(required, native, action, "optional v4 semantic action preview");
        RequireSemanticPreviewSession(native);
        preview = native.Ready == 0 ? null : ToSemanticPreview(native, action, _semanticPreviewOrigin);
        return preview is not null;
    }

    private void SubmitSemanticLocked(SemanticActionV4 action, ulong targetTick, D4SemanticActionPreview? preview)
    {
        NativeSemanticCommandV4 command = NextSemanticCommand(action, targetTick);
        if (NeedsSemanticPreview(action))
        {
            if (preview is null)
            {
                throw new ArgumentNullException(nameof(preview));
            }

            RequireSemanticPreviewOwnership(preview, action);
            NativeSemanticActionPreviewV4 nativePreview = preview.NativeValue;
            ThrowOnFailure(NativeMethods.arena_simulation_submit_semantic_action_v4(
                _handle.OpaqueValue, ref command, ref nativePreview), $"submit v4 {action}");
        }
        else
        {
            if (preview is not null)
            {
                throw new ArgumentException("This v4 semantic action does not accept a preview.", nameof(preview));
            }

            ThrowOnFailure(NativeMethods.arena_simulation_submit_semantic_action_v4(
                _handle.OpaqueValue, ref command, IntPtr.Zero), $"submit v4 {action}");
        }

        _nextIssuerSequence = command.IssuerSequence;
    }

    private NativeSemanticCommandV4 NextSemanticCommand(SemanticActionV4 action, ulong targetTick)
    {
        if (_nextIssuerSequence == ulong.MaxValue)
        {
            throw new InvalidOperationException("The native D4 protocol issuer sequence cannot advance further.");
        }

        return new NativeSemanticCommandV4
        {
            StructSize = AbiV4Layout.SemanticCommandBytes,
            AbiVersion = AbiV4Layout.Version,
            SessionId = _configuration.SessionId,
            TargetTick = targetTick,
            IssuerId = D4LocalPlayerChannel,
            ActorId = D4LocalPlayerChannel,
            IssuerSequence = _nextIssuerSequence + 1,
            ActionKind = (uint)action,
            TickPipelineVersion = _configuration.TickPipelineVersion,
            RulesetGeneration = _configuration.RulesetGeneration,
            ContentCompatibilityGeneration = _configuration.ContentCompatibilityGeneration,
        };
    }

    private void RequireNextTargetTick(ulong targetTick)
    {
        if (_protocolTick == ulong.MaxValue || targetTick != _protocolTick + 1)
        {
            throw new InvalidOperationException($"v4 fixed tick target {targetTick} does not match the next canonical tick.");
        }
    }

    private static bool NeedsSemanticPreview(SemanticActionV4 action) => action is
        SemanticActionV4.TraverseObservedEdge or SemanticActionV4.TransitionObservedSeam or
        SemanticActionV4.TargetedQStrike or SemanticActionV4.CausalBandage or
        SemanticActionV4.GuardObjective;

    private void RequireSemanticPreviewOwnership(D4SemanticActionPreview preview, SemanticActionV4 action)
    {
        if (!ReferenceEquals(preview.Origin, _semanticPreviewOrigin))
        {
            throw new ArgumentException("The v4 semantic preview belongs to another native session.", nameof(preview));
        }

        if (preview.Action != action)
        {
            throw new ArgumentException("The v4 semantic preview does not match the submitted action.", nameof(preview));
        }
    }

    private void RequireSemanticPreviewSession(NativeSemanticActionPreviewV4 preview)
    {
        if (preview.SessionId != _configuration.SessionId)
        {
            throw new InvalidOperationException("Native v4 semantic preview named a different session.");
        }
    }

    private byte[] CopyArtifactLocked(uint maximumArtifactBytes, ArtifactCopyNative nativeCopy, string operation)
    {
        uint required = 0;
        ArenaResult negotiation = nativeCopy(_handle.OpaqueValue, Array.Empty<byte>(), 0, ref required);
        if (negotiation != ArenaResult.BufferTooSmall)
        {
            ThrowOnFailure(negotiation, operation);
            throw new InvalidOperationException($"Native {operation} succeeded without publishing an artifact size.");
        }

        if (required == 0 || required > maximumArtifactBytes)
        {
            throw new InvalidOperationException($"Native {operation} exceeded its negotiated artifact byte budget.");
        }

        byte[] candidate = GC.AllocateUninitializedArray<byte>(checked((int)required));
        uint copied = 0;
        ThrowOnFailure(nativeCopy(_handle.OpaqueValue, candidate, required, ref copied), operation);
        if (copied != required)
        {
            throw new InvalidOperationException($"Native {operation} changed its artifact size during atomic copy.");
        }

        return candidate;
    }

    private static uint RequiredRgbaBytes(uint width, uint height, uint rowStrideBytes)
    {
        if (width == 0 || height == 0 || rowStrideBytes < checked(width * 4U))
        {
            throw new ArgumentOutOfRangeException(nameof(rowStrideBytes));
        }

        ulong required = ((ulong)(height - 1U) * rowStrideBytes) + ((ulong)width * 4U);
        if (required > uint.MaxValue)
        {
            throw new ArgumentOutOfRangeException(nameof(rowStrideBytes));
        }

        return (uint)required;
    }

    private NativeCapabilitiesV5 EnsureV5Capabilities(ulong requiredFeature)
    {
        if (NativeMethods.arena_simulation_abi_version() < AbiV5Layout.Version)
        {
            throw new NotSupportedException("The native library does not support Arena Simulation ABI v5.");
        }

        NativeCapabilitiesV5 capabilities = QueryV5Capabilities();
        if ((capabilities.FeatureFlags & requiredFeature) != requiredFeature)
        {
            throw new NotSupportedException("The native library does not advertise the requested v5 consumer route.");
        }

        return capabilities;
    }

    private static NativeCapabilitiesV5 QueryV5Capabilities()
    {
        AbiV5Layout.VerifyManagedLayout();
        NativeCapabilitiesV5 capabilities = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_get_capabilities_v5(
            ref capabilities, AbiV5Layout.CapabilitiesBytes, ref required), "query v5 capabilities");
        if (required != AbiV5Layout.CapabilitiesBytes || capabilities.StructSize != AbiV5Layout.CapabilitiesBytes ||
            capabilities.AbiVersion != AbiV5Layout.Version || capabilities.MaximumAbiVersion < AbiV5Layout.Version ||
            capabilities.MaximumOperationalDimension < 4 || capabilities.MaximumArtifactBytes == 0 ||
            capabilities.ReservedMustBeZero != 0 || capabilities.ReservedPaddingMustBeZero != 0)
        {
            throw new NotSupportedException("The native library returned an invalid v5 consumer capability contract.");
        }

        return capabilities;
    }

    private bool TryGetScene3dDeviceLimitsLocked(out Scene3dDeviceLimits limits)
    {
        limits = default;
        if (NativeMethods.arena_simulation_abi_version() < AbiV5Layout.Version)
        {
            return false;
        }

        NativeCapabilitiesV5 bridge = QueryV5Capabilities();
        if ((bridge.FeatureFlags & AbiV5Layout.Scene3dRenderFeature) == 0)
        {
            return false;
        }

        NativeScene3dCapabilitiesV5 native = default;
        uint required = 0;
        ArenaResult result = NativeMethods.arena_simulation_get_scene3d_capabilities_v5(
            ref native, AbiV5Layout.Scene3dCapabilitiesBytes, ref required);
        if (result == ArenaResult.Scene3dUnavailable)
        {
            return false;
        }

        ThrowOnFailure(result, "query Scene3D capabilities");
        RequireScene3dCapabilities(required, native);
        limits = ToScene3dDeviceLimits(native);
        return true;
    }

    private static void RequireRestoreReceipt(
        uint required, NativeSimulationRestoreReceiptV5 receipt, uint artifactBytes)
    {
        if (required != AbiV5Layout.PersistenceRestoreReceiptBytes ||
            receipt.StructSize != AbiV5Layout.PersistenceRestoreReceiptBytes ||
            receipt.AbiVersion != AbiV5Layout.Version || receipt.ArtifactKind != 1 || receipt.Restored != 1 ||
            receipt.ArtifactBytes != artifactBytes)
        {
            throw new InvalidOperationException("Native resumable replacement did not return the v5 atomic restore receipt.");
        }
    }

    private static void RequireScene3dCapabilities(uint required, NativeScene3dCapabilitiesV5 capabilities)
    {
        if (required != AbiV5Layout.Scene3dCapabilitiesBytes ||
            capabilities.StructSize != AbiV5Layout.Scene3dCapabilitiesBytes ||
            capabilities.AbiVersion != AbiV5Layout.Version ||
            capabilities.MaximumAbiVersion < AbiV5Layout.Version || capabilities.MaximumOperationalDimension < 4 ||
            (capabilities.FeatureFlags & AbiV5Layout.RequiredScene3dFeatures) != AbiV5Layout.RequiredScene3dFeatures ||
            capabilities.MinimumWidth == 0 || capabilities.MinimumHeight == 0 ||
            capabilities.MaximumWidth < capabilities.MinimumWidth ||
            capabilities.MaximumHeight < capabilities.MinimumHeight || capabilities.MaximumRgbaBytes == 0 ||
            capabilities.SupportedDetailMask == 0 || capabilities.SupportedCameraMask == 0 ||
            capabilities.MaximumFramesInFlight == 0)
        {
            throw new NotSupportedException("The native library returned an invalid Scene3D v5 capability contract.");
        }
    }

    private static Scene3dRenderReceipt RequireScene3dRenderOutput(
        uint requiredRgba, uint requiredReceipt, NativeScene3dRenderReceiptV5 receipt,
        Scene3dRenderRequest request, Scene3dDeviceLimits limits)
    {
        if (requiredReceipt != AbiV5Layout.Scene3dRenderReceiptBytes ||
            receipt.StructSize != AbiV5Layout.Scene3dRenderReceiptBytes || receipt.AbiVersion != AbiV5Layout.Version ||
            receipt.Width == 0 || receipt.Height == 0 || receipt.Width > request.RequestedWidth ||
            receipt.Height > request.RequestedHeight || receipt.RowStrideBytes != request.EffectiveRequestedRowStrideBytes ||
            receipt.RgbaBytes != requiredRgba || receipt.RgbaBytes > limits.MaximumRgbaBytes ||
            receipt.EffectiveDetail > (uint)Scene3dDetailPreference.Accessibility ||
            (limits.SupportedDetailMask & (1U << checked((int)receipt.EffectiveDetail))) == 0 ||
            (receipt.EffectiveAccessibilityFlags & ~limits.SupportedAccessibilityFlags) != 0 ||
            receipt.ReducedFidelity > 1 || receipt.SpirvDispatched > 1 ||
            (receipt.SpirvDispatched != 0 && !limits.SupportsSpirv))
        {
            throw new InvalidOperationException("Native Scene3D output did not satisfy the negotiated v5 contract.");
        }

        var layout = new Scene3dFrameLayout(receipt.Width, receipt.Height, receipt.RowStrideBytes, receipt.RgbaBytes);
        layout.Validate();
        if (layout.RequiredRgbaBytes != requiredRgba)
        {
            throw new InvalidOperationException("Native Scene3D receipt named a different RGBA copy length.");
        }

        return ToScene3dReceipt(receipt, layout);
    }

    private static void EnsureLiveGhostAiCapabilities()
    {
        if (NativeMethods.arena_simulation_abi_version() < AbiV6LiveGhostAiLayout.Version)
        {
            throw new NotSupportedException("The native library does not support Arena Simulation ABI v6 live Echo-AI ticks.");
        }

        AbiV6LiveGhostAiLayout.VerifyManagedLayout();
        NativeCapabilitiesV6 capabilities = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_get_capabilities_v6(
            ref capabilities, AbiV6LiveGhostAiLayout.CapabilitiesBytes, ref required),
            "query v6 live Echo-AI capabilities");
        if (required != AbiV6LiveGhostAiLayout.CapabilitiesBytes ||
            capabilities.StructSize != AbiV6LiveGhostAiLayout.CapabilitiesBytes ||
            capabilities.AbiVersion != AbiV6LiveGhostAiLayout.Version ||
            capabilities.MaximumAbiVersion < AbiV6LiveGhostAiLayout.Version ||
            capabilities.MaximumOperationalDimension < 4 ||
            (capabilities.FeatureFlags & AbiV6LiveGhostAiLayout.LiveGhostAiFixedTickFeature) == 0 ||
            capabilities.MaximumCommandsPerTick < 2 ||
            capabilities.MaximumTickPhaseCount != AbiV6LiveGhostAiLayout.TickPhaseCount ||
            capabilities.MaximumWorkBudgetUnits == 0 ||
            capabilities.ReservedMustBeZero != 0 || capabilities.ReservedPaddingMustBeZero != 0)
        {
            throw new NotSupportedException("The native library returned an invalid v6 live Echo-AI fixed-tick capability contract.");
        }
    }

    private static void EnsureD5Capabilities()
    {
        if (NativeMethods.arena_simulation_abi_version() < AbiV7Layout.Version)
        {
            throw new NotSupportedException("The native library does not support Arena Simulation ABI v7 D5 campaigns.");
        }

        AbiV7Layout.VerifyManagedLayout();
        NativeCapabilitiesV7 capabilities = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_get_capabilities_v7(
            ref capabilities, AbiV7Layout.CapabilitiesBytes, ref required), "query v7 D5 capabilities");
        if (required != AbiV7Layout.CapabilitiesBytes || capabilities.StructSize != AbiV7Layout.CapabilitiesBytes ||
            capabilities.AbiVersion != AbiV7Layout.Version || capabilities.MaximumAbiVersion < AbiV7Layout.Version ||
            capabilities.MaximumOperationalDimension < 5 ||
            (capabilities.FeatureFlags & AbiV7Layout.RequiredFeatures) != AbiV7Layout.RequiredFeatures ||
            capabilities.RoutePreviewCount != AbiV7Layout.RoutePreviewCount ||
            capabilities.MaximumAxesPerCampaignSnapshot != AbiV7Layout.AxisCount ||
            capabilities.MaximumSeamPreviewBytes != AbiV7Layout.SeamPreviewBytes ||
            capabilities.ReservedMustBeZero != 0)
        {
            throw new NotSupportedException("The native library lacks the exact bounded D5 v7 campaign contract.");
        }
    }

    /// <summary>
    /// D5 capability probing is an admission check, not a per-frame fact.
    /// The native library is process-fixed and this session serializes D5
    /// calls under <see cref="_gate"/>, so a successful probe can be reused
    /// without allocating a fresh capability mirror during presentation.
    /// </summary>
    private void EnsureD5CapabilitiesForSession()
    {
        if (_d5CapabilitiesVerified) return;
        EnsureD5Capabilities();
        _d5CapabilitiesVerified = true;
    }

    private static void RequireD5CutoverReceipt(uint required, NativeD5CutoverReceiptV7 receipt, ArenaResult result)
    {
        if (required != AbiV7Layout.CutoverReceiptBytes || receipt.StructSize != AbiV7Layout.CutoverReceiptBytes ||
            receipt.AbiVersion != AbiV7Layout.Version || !Enum.IsDefined(receipt.Status) ||
            receipt.CutoverCommitted > 1 || receipt.ReservedMustBeZero != 0 ||
            (result == ArenaResult.Ok && receipt.Status is not D5CutoverStatusV7.CutOver and not D5CutoverStatusV7.AlreadyInD5) ||
            (receipt.Status == D5CutoverStatusV7.CutOver) != (receipt.CutoverCommitted != 0))
        {
            throw new InvalidOperationException("Native D5 cutover did not satisfy its frozen copied receipt contract.");
        }
    }

    private static void RequireD5CampaignSnapshot(uint required, NativeD5CampaignSnapshotV7 snapshot)
    {
        if (required != AbiV7Layout.CampaignSnapshotBytes || snapshot.StructSize != AbiV7Layout.CampaignSnapshotBytes ||
            snapshot.AbiVersion != AbiV7Layout.Version || snapshot.D5Active > 1 || snapshot.ObjectiveComplete > 1 ||
            snapshot.Axes is not { Length: AbiV7Layout.AxisCount } || snapshot.ReservedMustBeZero != 0)
        {
            throw new InvalidOperationException("Native D5 campaign snapshot did not satisfy its frozen copied contract.");
        }
    }

    private static void RequireD5Consequence(uint required, NativeD5ConsequenceV1 value)
    {
        bool choiceValid = value.Choice is D5AftermathChoiceV1.Unresolved or
            D5AftermathChoiceV1.BindWitness or D5AftermathChoiceV1.SealWake;
        bool routeValid = value.RouteCondition is D5RouteConditionV1.LockedPendingAftermath or
            D5RouteConditionV1.ConcordAvailable or D5RouteConditionV1.VeilAvailable;
        bool coherent = value.Choice switch
        {
            D5AftermathChoiceV1.Unresolved =>
                value.RouteCondition == D5RouteConditionV1.LockedPendingAftermath &&
                value.RecoveryRouteAvailable == 0,
            D5AftermathChoiceV1.BindWitness =>
                value.RouteCondition == D5RouteConditionV1.ConcordAvailable &&
                value.RecoveryRouteAvailable == 1,
            D5AftermathChoiceV1.SealWake =>
                value.RouteCondition == D5RouteConditionV1.VeilAvailable &&
                value.RecoveryRouteAvailable == 1,
            _ => false,
        };
        if (required != AbiD5ConsequenceV1Layout.ConsequenceBytes ||
            value.StructSize != AbiD5ConsequenceV1Layout.ConsequenceBytes ||
            value.AbiVersion != AbiD5ConsequenceV1Layout.Version ||
            value.SourceGeneration == 0 || value.CampaignHash == 0 ||
            value.ConsequenceDigest == 0 || value.ConsequenceHead == 0 ||
            value.ContinuityDigest == 0 || value.AdmittedOverlayDigest == 0 ||
            value.ParentD4AnchorDigest == 0 || value.RecoveryRouteAvailable > 1 ||
            value.ReservedMustBeZero != 0 || value.ReservedMustBeZero1 != 0 ||
            !choiceValid || !routeValid || !coherent)
        {
            throw new InvalidOperationException("Native D5 consequence copy did not satisfy its frozen v1 contract.");
        }
    }

    private static void RequireD5AftermathReceipt(
        uint required, NativeD5AftermathReceiptV1 value, ArenaResult result)
    {
        bool statusValid = value.Status <= D5ConsequenceStatusV1.AllocationFailure;
        bool committed = value.Committed != 0;
        if (required != AbiD5ConsequenceV1Layout.ReceiptBytes ||
            value.StructSize != AbiD5ConsequenceV1Layout.ReceiptBytes ||
            value.AbiVersion != AbiD5ConsequenceV1Layout.Version ||
            value.Committed > 1 || value.RecoveryRouteAvailable > 1 ||
            value.ReservedMustBeZero != 0 || value.ReservedMustBeZero1 != 0 ||
            !statusValid || committed != (value.Status == D5ConsequenceStatusV1.Selected) ||
            (result == ArenaResult.Ok) != committed || value.CampaignHash == 0 ||
            value.ConsequenceDigest == 0 || value.ConsequenceHead == 0)
        {
            throw new InvalidOperationException("Native D5 aftermath receipt did not satisfy its frozen v1 contract.");
        }
    }

    private static void RequireD5RoutePreview(NativeD5RoutePreviewV7 preview)
    {
        if (preview.StructSize != AbiV7Layout.RoutePreviewBytes || preview.AbiVersion != AbiV7Layout.Version ||
            preview.Ready > 1 || preview.RequiredHiddenAxis >= AbiV7Layout.AxisCount ||
            preview.ReservedMustBeZero != 0)
        {
            throw new InvalidOperationException("Native D5 route preview did not satisfy its frozen copied contract.");
        }
    }

    private static void RequireD5RoutePreviews(uint required, NativeD5RoutePreviewsV7 previews)
    {
        if (required != AbiV7Layout.RoutePreviewsBytes || previews.StructSize != AbiV7Layout.RoutePreviewsBytes ||
            previews.AbiVersion != AbiV7Layout.Version || previews.RouteCount != AbiV7Layout.RoutePreviewCount ||
            previews.ReservedMustBeZero != 0)
        {
            throw new InvalidOperationException("Native D5 route preview set did not satisfy its frozen copied contract.");
        }
        RequireD5RoutePreview(previews.Route0);
        RequireD5RoutePreview(previews.Route1);
    }

    private static void RequireD5RouteStepPreview(
        uint required, NativeD5RouteStepPreviewV7 preview, ulong requestedRouteId, uint requestedStepIndex)
    {
        if (required != AbiV7Layout.RouteStepPreviewBytes || preview.StructSize != AbiV7Layout.RouteStepPreviewBytes ||
            preview.AbiVersion != AbiV7Layout.Version || preview.Ready > 1 || preview.TargetDisclosed > 1 ||
            !Enum.IsDefined(preview.StepKind) || preview.RouteId != requestedRouteId ||
            preview.StepIndex != requestedStepIndex || preview.RequiredHiddenAxis >= AbiV7Layout.AxisCount ||
            preview.TargetAxes is not { Length: AbiV7Layout.AxisCount } || preview.ReservedMustBeZero != 0 ||
            preview.Reserved2MustBeZero != 0)
        {
            throw new InvalidOperationException("Native D5 route-step preview did not satisfy its frozen copied contract.");
        }
        if (preview.TargetDisclosed == 0 && (preview.TargetNodeId != 0 || preview.TargetAxes.Any(axis => axis != 0)))
        {
            throw new InvalidOperationException("Native D5 route-step preview exposed coordinate labels outside its declared disclosure policy.");
        }
    }

    private static void RequireD5SeamPreview(uint required, NativeD5SeamPreviewV7 preview, ulong requestedRouteId)
    {
        if (required != AbiV7Layout.SeamPreviewBytes || preview.StructSize != AbiV7Layout.SeamPreviewBytes ||
            preview.AbiVersion != AbiV7Layout.Version || preview.Ready > 1 || preview.RouteId != requestedRouteId ||
            preview.DestinationAxes is not { Length: AbiV7Layout.AxisCount })
        {
            throw new InvalidOperationException("Native D5 seam preview did not satisfy its frozen copied contract.");
        }
    }

    private static void RequireD5IntentReceipt(uint required, NativeD5IntentReceiptV7 receipt)
    {
        if (required != AbiV7Layout.IntentReceiptBytes || receipt.StructSize != AbiV7Layout.IntentReceiptBytes ||
            receipt.AbiVersion != AbiV7Layout.Version || !Enum.IsDefined(receipt.Status) || receipt.Committed > 1 ||
            receipt.ReservedMustBeZero != 0 || (receipt.Status == D5IntentStatusV7.Committed) != (receipt.Committed != 0))
        {
            throw new InvalidOperationException("Native D5 intent did not satisfy its frozen copied receipt contract.");
        }
    }

    private static LiveGhostAiTickReceiptV6 RequireLiveGhostAiReceipt(
        uint required, NativeLiveGhostAiTickReceiptV6 native, bool playerCommandWasQueued)
    {
        if (required != AbiV6LiveGhostAiLayout.ReceiptBytes ||
            native.StructSize != AbiV6LiveGhostAiLayout.ReceiptBytes ||
            native.AbiVersion != AbiV6LiveGhostAiLayout.Version ||
            native.ContractVersion != AbiV6LiveGhostAiLayout.Version ||
            !Enum.IsDefined(native.Status) || native.TickPhases is null ||
            native.TickPhaseCount > AbiV6LiveGhostAiLayout.TickPhaseCount ||
            native.UsedPolicyCommand > 1 || native.UsedWaitFallback > 1 || native.TickCommitted > 1 ||
            native.CallerCommandCount > 2 || native.SubmittedCommandCount > 3)
        {
            throw new InvalidOperationException("Native v6 live Echo-AI tick did not satisfy its frozen copied receipt contract.");
        }

        bool committed = native.TickCommitted != 0;
        bool policy = native.UsedPolicyCommand != 0;
        bool fallback = native.UsedWaitFallback != 0;
        bool committedStatus = native.Status is LiveGhostAiTickStatusV6.PolicyCommandCommitted or
            LiveGhostAiTickStatusV6.FallbackCommandCommitted;
        bool admissionAttempted = committedStatus || native.Status == LiveGhostAiTickStatusV6.TickRejected;
        if (policy && fallback || committed != committedStatus ||
            (native.Status == LiveGhostAiTickStatusV6.PolicyCommandCommitted && !policy) ||
            (native.Status == LiveGhostAiTickStatusV6.FallbackCommandCommitted && !fallback) ||
            (committed && (native.TickCommittedTick != native.SourceTick + 1 ||
                           native.TickCanonicalHash == 0 || native.SubmittedCommandCount != native.CallerCommandCount + 1)) ||
            (native.Status == LiveGhostAiTickStatusV6.TickRejected &&
             (!policy && !fallback || native.TickCommittedTick != native.SourceTick ||
              native.TickCanonicalHash != native.SourceCanonicalHash ||
              native.SubmittedCommandCount != native.CallerCommandCount + 1)) ||
            (!admissionAttempted &&
             (policy || fallback || native.TickCommittedTick != 0 || native.TickCanonicalHash != 0 ||
              native.TickPhaseCount != 0 || native.SubmittedCommandCount != 0 || native.TickCommandRejection != 0)) ||
            (playerCommandWasQueued && native.CallerCommandCount != 1))
        {
            throw new InvalidOperationException("Native v6 live Echo-AI receipt violated its fixed-tick admission invariants.");
        }

        uint[] phases = native.TickPhases.Take(checked((int)native.TickPhaseCount)).ToArray();
        TickReceipt tick = new(
            committed,
            native.TickCommandRejection,
            native.TickCommittedTick,
            native.TickCanonicalHash,
            native.TickPhaseCount,
            phases,
            0);
        return new LiveGhostAiTickReceiptV6(
            native.Status, native.PolicyIdentity, native.CatalogDigest, native.SourceCanonicalHash,
            native.SourceStateDigest, native.SourceTick, native.WorkBudgetUnits, native.OperationsExamined,
            native.CallerCommandCount, native.SubmittedCommandCount, policy, fallback, tick);
    }

    private static void EnsureCapabilities()
    {
        if (NativeMethods.arena_simulation_abi_version() < AbiV2Layout.Version)
        {
            throw new NotSupportedException("The native library does not support Arena Simulation ABI v2.");
        }

        NativeCapabilitiesV2 capabilities = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_get_capabilities_v2(ref capabilities, 32, ref required), "query v2 capabilities");
        RequireOutput(required, 32, capabilities.StructSize, capabilities.AbiVersion, "v2 capabilities");
        if (capabilities.MaximumAbiVersion < AbiV2Layout.Version ||
            capabilities.MaximumOperationalDimension < 4 ||
            (capabilities.FeatureFlags & AbiV2Layout.RequiredD4Features) != AbiV2Layout.RequiredD4Features ||
            capabilities.MaximumCommandsPerTick < AbiV2Layout.MaxCommandsPerTick ||
            capabilities.ReservedMustBeZero != 0)
        {
            throw new NotSupportedException("The native library lacks the required bounded D4 v2 consumer features.");
        }
    }

    private static void EnsureRenderCapabilities()
    {
        if (NativeMethods.arena_simulation_abi_version() < AbiV3Layout.Version)
        {
            throw new NotSupportedException("The native library does not support Arena Simulation ABI v3 rendering.");
        }

        NativeCapabilitiesV3 capabilities = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_get_capabilities_v3(ref capabilities, 40, ref required), "query v3 render capabilities");
        if (required != 40 || capabilities.StructSize != 40 || capabilities.AbiVersion != AbiV3Layout.Version ||
            capabilities.MaximumAbiVersion < AbiV3Layout.Version || capabilities.MaximumOperationalDimension < 4 ||
            (capabilities.FeatureFlags & AbiV3Layout.RequiredD4RenderFeatures) != AbiV3Layout.RequiredD4RenderFeatures ||
            capabilities.SafeWidth != AbiV3Layout.SafeWidth || capabilities.SafeHeight != AbiV3Layout.SafeHeight ||
            capabilities.SafeRowBytes != AbiV3Layout.SafeRowBytes || capabilities.SafeRgbaBytes != AbiV3Layout.SafeRgbaBytes)
        {
            throw new NotSupportedException("The native library lacks the exact bounded D4 Safe v3 render contract.");
        }
    }

    private static void EnsureSemanticCapabilities()
    {
        if (NativeMethods.arena_simulation_abi_version() < AbiV4Layout.Version)
        {
            throw new NotSupportedException("The native library does not support Arena Simulation ABI v4 semantic actions.");
        }

        NativeCapabilitiesV4 capabilities = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_simulation_get_capabilities_v4(
            ref capabilities, AbiV4Layout.CapabilitiesBytes, ref required), "query v4 semantic capabilities");
        if (required != AbiV4Layout.CapabilitiesBytes || capabilities.StructSize != AbiV4Layout.CapabilitiesBytes ||
            capabilities.AbiVersion != AbiV4Layout.Version || capabilities.MaximumAbiVersion < AbiV4Layout.Version ||
            capabilities.MaximumOperationalDimension < 4 ||
            (capabilities.FeatureFlags & AbiV4Layout.RequiredSemanticFeatures) != AbiV4Layout.RequiredSemanticFeatures ||
            capabilities.MaximumCommandsPerTick < 2 || capabilities.SemanticPreviewBytes != AbiV4Layout.SemanticPreviewBytes ||
            capabilities.ReservedMustBeZero != 0 || capabilities.ReservedPaddingMustBeZero != 0)
        {
            throw new NotSupportedException("The native library lacks the exact bounded D4 v4 semantic-action contract.");
        }
    }

    private static void RequireOutput(uint required, uint expectedSize, uint structSize, uint abiVersion, string operation)
    {
        if (required != expectedSize || structSize != expectedSize || abiVersion != AbiV2Layout.Version)
        {
            throw new InvalidOperationException($"Native {operation} contract did not match frozen ABI v2 layout.");
        }
    }

    private static void RequireRenderOutput(uint requiredRgba, uint requiredReceipt, NativeD4RenderReceiptV3 receipt)
    {
        if (requiredRgba != AbiV3Layout.SafeRgbaBytes || requiredReceipt != AbiV3Layout.RenderReceiptBytes ||
            receipt.StructSize != AbiV3Layout.RenderReceiptBytes || receipt.AbiVersion != AbiV3Layout.Version ||
            receipt.Width != AbiV3Layout.SafeWidth || receipt.Height != AbiV3Layout.SafeHeight ||
            receipt.RowStrideBytes != AbiV3Layout.SafeRowBytes)
        {
            throw new InvalidOperationException("Native D4 Safe render did not satisfy its frozen v3 output contract.");
        }
    }

    private static void RequireSemanticPreviewOutput(
        uint required, NativeSemanticActionPreviewV4 preview, SemanticActionV4 action, string operation)
    {
        if (required != AbiV4Layout.SemanticPreviewBytes || preview.StructSize != AbiV4Layout.SemanticPreviewBytes ||
            preview.AbiVersion != AbiV4Layout.Version || preview.ReservedMustBeZero != 0 ||
            preview.ReservedPaddingMustBeZero != 0 || preview.ActionKind != (uint)action)
        {
            throw new InvalidOperationException($"Native {operation} did not satisfy its frozen v4 output contract.");
        }
    }

    private static void ThrowOnFailure(ArenaResult result, string operation)
    {
        if (result != ArenaResult.Ok)
        {
            throw new ArenaNativeException(operation, result);
        }
    }

    private void ThrowIfDisposed()
    {
        ObjectDisposedException.ThrowIf(_disposed, this);
        if (_handle.IsInvalid || _handle.IsClosed)
        {
            throw new ObjectDisposedException(nameof(NativeArenaSession));
        }
    }

    private static D4Snapshot ToSnapshot(NativeSnapshotV2 value) => new(
        value.Tick,
        value.CanonicalHash,
        value.Dimension,
        value.PlayerPhase,
        Axes4(value.PlayerAxis0, value.PlayerAxis1, value.PlayerAxis2, value.PlayerAxis3),
        Axes4(value.GhostAxis0, value.GhostAxis1, value.GhostAxis2, value.GhostAxis3),
        value.GhostVitalityMilliunits,
        value.GhostStatusCount,
        value.CombatEventCount,
        value.CausalEventCount,
        value.DisclosureFlags,
        value.UniverseTicks,
        value.ProperSubticks,
        value.LastCausalObservationTick);

    private static D5CutoverReceiptV7 ToD5CutoverReceipt(NativeD5CutoverReceiptV7 value) => new(
        value.Status, value.CampaignPhase, value.SourceD4CanonicalHash, value.CampaignHash,
        value.D4AnchorDigest, value.D5CanonicalHead, value.CutoverCommitted != 0);

    private static D5CampaignSnapshotV7 ToD5CampaignSnapshot(NativeD5CampaignSnapshotV7 value) => new(
        value.CampaignPhase, value.D5Active != 0, value.ObjectiveComplete != 0, value.TransitPhase,
        value.CampaignHash, value.D4AnchorDigest, value.D4CompletionDigest, value.PolicyDigest,
        value.WorldCandidateDigest, value.WorldAdmissionEvidenceHead, value.Tick, value.CanonicalHead,
        value.NodeId, Axes5(value.Axes), value.Energy, value.SelectedRouteId, value.NextRouteStep);

    private static D5ConsequenceV1 ToD5Consequence(NativeD5ConsequenceV1 value) => new(
        value.SourceGeneration, value.CampaignHash, value.ConsequenceDigest,
        value.ConsequenceHead, value.ContinuityDigest, value.AdmittedOverlayDigest,
        value.ParentD4AnchorDigest, value.Choice, value.RouteCondition,
        value.RecoveryRouteAvailable != 0, value.RosterCount, value.FactionCount,
        value.ScarCount, value.AffectedActorUniverseGeneration,
        value.AffectedActorSpawnSerial, value.AffectedActorAftermath,
        value.AffectedFactionAftermath, value.AffectedFactionContentId,
        value.AffectedFactionSourceContentHead,
        value.AffectedFactionStewardshipDelta, value.AffectedScarAftermath,
        value.AffectedScarEventId, value.AffectedScarNodeId,
        value.AffectedScarObservationTick);

    private static bool ValidD5AccountabilityPerspective(
        NativeD5AccountabilityPerspectiveV1 value,
        D5AccountabilityObserverV1 expectedObserver,
        ulong expectedPrimaryId, ulong expectedSecondaryId) =>
        value.ObserverKind == expectedObserver && value.KnownFields != 0 &&
        value.ObserverPrimaryId == expectedPrimaryId &&
        value.ObserverSecondaryId == expectedSecondaryId &&
        value.ConfidenceBasisPoints is > 0 and <= 10000;

    private static D5AccountabilityPerspectiveV1 ToD5AccountabilityPerspective(
        NativeD5AccountabilityPerspectiveV1 value) => new(
        value.ObserverKind, value.KnownFields, value.ObserverPrimaryId,
        value.ObserverSecondaryId, value.Trust, value.Fear, value.Obligation,
        value.Grief, value.Legitimacy, value.Complicity, value.Repair,
        value.ConfidenceBasisPoints);

    private static D5RoutePreviewV7 ToD5RoutePreview(NativeD5RoutePreviewV7 value) => new(
        value.Ready != 0, value.RequiredHiddenAxis, value.RouteId, value.AuthorityHead, value.StartNodeId,
        value.ObjectiveNodeId, value.EnergyCost, value.TransitTicks, value.CooldownTicks,
        value.MaximumRiskBasisPoints, value.OrdinarySteps, value.AddedAxisSteps);

    private static D5RouteStepPreviewV7 ToD5RouteStepPreview(NativeD5RouteStepPreviewV7 value, object origin) => new(
        value.Ready != 0, value.StepIndex, value.StepKind, value.TargetDisclosed != 0, value.RequiredHiddenAxis,
        value.RouteId, value.AuthorityHead, value.TransitionId, value.FromNodeId, value.TargetNodeId,
        Axes5(value.TargetAxes), value.RouteEnergyCost, value.RouteTransitTicks, value.RouteCooldownTicks,
        value.RouteMaximumRiskBasisPoints, value.ProjectionDisclosureFlags, value, origin);

    private static D5SeamPreviewV7 ToD5SeamPreview(NativeD5SeamPreviewV7 value, object origin) => new(
        value.Ready != 0, value.TransitStatus, value.RouteId, value.AuthorityHead, value.SeamId,
        value.ObservationTick, value.ArrivalTick, value.ExpiresAtTick, value.RemainingEnergy,
        value.CooldownUntilTick, Axes5(value.DestinationAxes), value.ReturnPolicy, value.SourceTransitPhase,
        value, origin);

    private static D5IntentReceiptV7 ToD5IntentReceipt(NativeD5IntentReceiptV7 value) => new(
        value.Status, value.Committed != 0, value.CanonicalHead, value.CommittedTick, value.CampaignHash);

    private static PersistenceRestoreReceipt ToRestoreReceipt(NativeSimulationRestoreReceiptV5 value) => new(
        value.Tick, value.CanonicalHash, value.ArtifactBytes,
        value.NextIssuer0Sequence == 0 ? null : value.NextIssuer0Sequence);

    private static Scene3dDeviceLimits ToScene3dDeviceLimits(NativeScene3dCapabilitiesV5 value) => new(
        value.MinimumWidth, value.MinimumHeight, value.MaximumWidth, value.MaximumHeight,
        value.MaximumRgbaBytes, value.SupportedDetailMask, value.SupportedCameraMask,
        value.SupportedAccessibilityFlags, value.MaximumFramesInFlight,
        (value.FeatureFlags & AbiV5Layout.Scene3dSpirvCertifiedFeature) != 0,
        (value.FeatureFlags & AbiV5Layout.Scene3dCpuFallbackFeature) != 0);

    private static Scene3dRenderReceipt ToScene3dReceipt(
        NativeScene3dRenderReceiptV5 value, Scene3dFrameLayout layout) => new(
        value.SourceGeneration, value.SimulationTick, value.CanonicalHash, value.ProjectionHash,
        value.RgbaHash, layout, (Scene3dDetailPreference)value.EffectiveDetail,
        value.EffectiveAccessibilityFlags, value.SegmentCount, value.ActorCount, value.CueCount,
        value.PortalPreviewCount, value.ReducedFidelity != 0, value.SpirvDispatched != 0);

    private static D4Projection ToProjection(NativeProjectionV2 value) => new(
        value.ObservationTick,
        value.CanonicalHash,
        value.Dimension,
        value.VisibleActorCount,
        Axes3(value.PlayerSpatialAxis0, value.PlayerSpatialAxis1, value.PlayerSpatialAxis2),
        Axes3(value.GhostSpatialAxis0, value.GhostSpatialAxis1, value.GhostSpatialAxis2),
        value.PlayerHiddenAxis,
        value.GhostHiddenAxis,
        value.DisclosureFlags);

    private static D4RenderReceipt ToRenderReceipt(NativeD4RenderReceiptV3 value) => new(
        value.SourceGeneration,
        value.SimulationTick,
        value.CanonicalHash,
        value.ProjectionHash,
        value.RgbaHash,
        value.Width,
        value.Height,
        value.RowStrideBytes,
        value.SegmentCount,
        value.ActorCount,
        value.PortalPreviewCount,
        value.DrawRecordCount);

    private static D4TransitionPreview ToPreview(NativeTransitionPreviewV2 value, object origin) => new(
        value.SessionId,
        value.ObservationTick,
        value.CanonicalHash,
        value.SeamId,
        value.ActorStateHead,
        value.ExpiresAtTick,
        value.ArrivalTick,
        Axes4(value.DestinationAxis0, value.DestinationAxis1, value.DestinationAxis2, value.DestinationAxis3),
        value.Dimension,
        value.PlayerPhase,
        value.Ready != 0,
        value,
        origin);

    private static D4SemanticActionPreview ToSemanticPreview(
        NativeSemanticActionPreviewV4 value, SemanticActionV4 action, object origin) => new(
        value.SessionId, value.ObservationTick, value.CanonicalHash, action, value.Ready != 0,
        value.PrimaryId, value.SecondaryId, value, origin);

    private static TickReceipt ToReceipt(NativeTickReceiptV2 value) => new(
        value.Committed != 0,
        value.CommandRejection,
        value.CommittedTick,
        value.CanonicalHash,
        value.PhaseCount,
        Phases(value),
        value.D4Rejection);

    private static AxisValues Axes3(long axis0, long axis1, long axis2) => new(axis0, axis1, axis2);

    private static AxisValues Axes4(long axis0, long axis1, long axis2, long axis3) => new(axis0, axis1, axis2, axis3);

    private static AxisValues5 Axes5(long[] axes)
    {
        if (axes is not { Length: AbiV7Layout.AxisCount })
        {
            throw new InvalidOperationException("Native D5 axis copy did not have exactly five coordinates.");
        }
        return new AxisValues5(axes[0], axes[1], axes[2], axes[3], axes[4]);
    }

    private static PhaseValues Phases(NativeTickReceiptV2 value)
    {
        if (value.PhaseCount > 13)
        {
            throw new InvalidOperationException("Native D4 receipt exceeds the frozen phase budget.");
        }

        return new PhaseValues(value.PhaseCount, value.Phase0, value.Phase1, value.Phase2, value.Phase3,
            value.Phase4, value.Phase5, value.Phase6, value.Phase7, value.Phase8, value.Phase9,
            value.Phase10, value.Phase11, value.Phase12);
    }
}

/// <summary>Inputs needed to create a native session; this is not canonical state.</summary>
public sealed record D4SessionConfiguration(
    ulong SessionId,
    ulong MasterSeed,
    ulong RulesetGeneration,
    ulong ContentCompatibilityGeneration,
    uint TickPipelineVersion)
{
    public static D4SessionConfiguration Default { get; } = new(
        SessionId: 77,
        MasterSeed: 0x123456789abcdef0UL,
        RulesetGeneration: 1,
        ContentCompatibilityGeneration: 1,
        TickPipelineVersion: AbiV2Layout.TickPipelineVersion);
}

/// <summary>
/// Native admission profile attached to a managed session. This is metadata
/// about the owning native contract, never a managed simulation model.
/// </summary>
public enum NativeArenaSessionProfile : byte
{
    LegacyPairD4 = 1,
    ProductionD4 = 2,
    MixedSevenD4 = 3,
}

/// <summary>
/// Copied native proof that a resumable artifact atomically replaced the
/// authoritative handle. The nullable next sequence exposes protocol routing
/// only; it is not an actor identifier or reconstructed state container.
/// </summary>
public sealed record PersistenceRestoreReceipt(
    ulong Tick,
    ulong CanonicalHash,
    ulong ArtifactBytes,
    ulong? NextPublicIssuerSequence);

public sealed record D4Snapshot(
    ulong Tick,
    ulong CanonicalHash,
    uint Dimension,
    uint PlayerPhase,
    IReadOnlyList<long> PlayerAxes,
    IReadOnlyList<long> GhostAxes,
    int GhostVitalityMilliunits,
    uint GhostStatusCount,
    uint CombatEventCount,
    uint CausalEventCount,
    ulong DisclosureFlags,
    ulong UniverseTicks,
    ulong ProperSubticks,
    ulong LastCausalObservationTick);

public sealed record D4Projection(
    ulong ObservationTick,
    ulong CanonicalHash,
    uint Dimension,
    uint VisibleActorCount,
    IReadOnlyList<long> PlayerSpatialAxes,
    IReadOnlyList<long> GhostSpatialAxes,
    long PlayerHiddenAxis,
    long GhostHiddenAxis,
    ulong DisclosureFlags);

/// <summary>Copied D5 cutover outcome from the same native handle.</summary>
public sealed record D5CutoverReceiptV7(
    D5CutoverStatusV7 Status,
    uint CampaignPhase,
    ulong SourceD4CanonicalHash,
    ulong CampaignHash,
    ulong D4AnchorDigest,
    ulong D5CanonicalHead,
    bool CutoverCommitted);

/// <summary>
/// Bounded D5 campaign observation. This is a display copy, never a mutable
/// campaign model or a substitute for the native D5 projection contract.
/// </summary>
public sealed record D5CampaignSnapshotV7(
    uint CampaignPhase,
    bool D5Active,
    bool ObjectiveComplete,
    uint TransitPhase,
    ulong CampaignHash,
    ulong D4AnchorDigest,
    ulong D4CompletionDigest,
    ulong PolicyDigest,
    ulong WorldCandidateDigest,
    ulong WorldAdmissionEvidenceHead,
    ulong Tick,
    ulong CanonicalHead,
    ulong NodeId,
    AxisValues5 Axes,
    ulong Energy,
    ulong SelectedRouteId,
    uint NextRouteStep);

/// <summary>One of the two disclosed native D5 route choices.</summary>
public sealed record D5RoutePreviewV7(
    bool Ready,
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
    ushort AddedAxisSteps);

/// <summary>
/// Exact copied disclosure of the selected route's current ordinary edge.
/// Target coordinates are meaningful only when <see cref="TargetDisclosed"/>
/// is true; the native projection contract controls that disclosure.
/// </summary>
public sealed record D5RouteStepPreviewV7
{
    internal D5RouteStepPreviewV7(
        bool ready, uint stepIndex, D5RouteStepKindV7 stepKind, bool targetDisclosed, uint requiredHiddenAxis,
        ulong routeId, ulong authorityHead, ulong transitionId, ulong fromNodeId, ulong targetNodeId,
        AxisValues5 targetAxes, ulong routeEnergyCost, ulong routeTransitTicks, ulong routeCooldownTicks,
        uint routeMaximumRiskBasisPoints, ulong projectionDisclosureFlags,
        NativeD5RouteStepPreviewV7 nativeValue, object origin)
    {
        Ready = ready;
        StepIndex = stepIndex;
        StepKind = stepKind;
        TargetDisclosed = targetDisclosed;
        RequiredHiddenAxis = requiredHiddenAxis;
        RouteId = routeId;
        AuthorityHead = authorityHead;
        TransitionId = transitionId;
        FromNodeId = fromNodeId;
        TargetNodeId = targetNodeId;
        TargetAxes = targetAxes;
        RouteEnergyCost = routeEnergyCost;
        RouteTransitTicks = routeTransitTicks;
        RouteCooldownTicks = routeCooldownTicks;
        RouteMaximumRiskBasisPoints = routeMaximumRiskBasisPoints;
        ProjectionDisclosureFlags = projectionDisclosureFlags;
        NativeValue = nativeValue;
        Origin = origin;
    }

    public bool Ready { get; }
    public uint StepIndex { get; }
    public D5RouteStepKindV7 StepKind { get; }
    public bool TargetDisclosed { get; }
    public uint RequiredHiddenAxis { get; }
    public ulong RouteId { get; }
    public ulong AuthorityHead { get; }
    public ulong TransitionId { get; }
    public ulong FromNodeId { get; }
    public ulong TargetNodeId { get; }
    public AxisValues5 TargetAxes { get; }
    public ulong RouteEnergyCost { get; }
    public ulong RouteTransitTicks { get; }
    public ulong RouteCooldownTicks { get; }
    public uint RouteMaximumRiskBasisPoints { get; }
    public ulong ProjectionDisclosureFlags { get; }
    internal NativeD5RouteStepPreviewV7 NativeValue { get; }
    internal object Origin { get; }
}

/// <summary>
/// Exact copied native D5 seam preview. The internal POD is intentionally not
/// public; only <see cref="NativeArenaSession"/> may return it unchanged to
/// the v7 CommitSeam boundary.
/// </summary>
public sealed record D5SeamPreviewV7
{
    internal D5SeamPreviewV7(
        bool ready, uint transitStatus, ulong routeId, ulong authorityHead, ulong seamId,
        ulong observationTick, ulong arrivalTick, ulong expiresAtTick, ulong remainingEnergy,
        ulong cooldownUntilTick, AxisValues5 destinationAxes, uint returnPolicy, uint sourceTransitPhase,
        NativeD5SeamPreviewV7 nativeValue, object origin)
    {
        Ready = ready;
        TransitStatus = transitStatus;
        RouteId = routeId;
        AuthorityHead = authorityHead;
        SeamId = seamId;
        ObservationTick = observationTick;
        ArrivalTick = arrivalTick;
        ExpiresAtTick = expiresAtTick;
        RemainingEnergy = remainingEnergy;
        CooldownUntilTick = cooldownUntilTick;
        DestinationAxes = destinationAxes;
        ReturnPolicy = returnPolicy;
        SourceTransitPhase = sourceTransitPhase;
        NativeValue = nativeValue;
        Origin = origin;
    }

    public bool Ready { get; }
    public uint TransitStatus { get; }
    public ulong RouteId { get; }
    public ulong AuthorityHead { get; }
    public ulong SeamId { get; }
    public ulong ObservationTick { get; }
    public ulong ArrivalTick { get; }
    public ulong ExpiresAtTick { get; }
    public ulong RemainingEnergy { get; }
    public ulong CooldownUntilTick { get; }
    public AxisValues5 DestinationAxes { get; }
    public uint ReturnPolicy { get; }
    public uint SourceTransitPhase { get; }
    internal NativeD5SeamPreviewV7 NativeValue { get; }
    internal object Origin { get; }
}

public sealed record D5IntentReceiptV7(
    D5IntentStatusV7 Status,
    bool Committed,
    ulong CanonicalHead,
    ulong CommittedTick,
    ulong CampaignHash);

/// <summary>
/// A copied, native-issued transition receipt.  Its fields are display facts,
/// and the native ABI checks the private exact receipt again at submission.
/// </summary>
public sealed record D4TransitionPreview
{
    internal D4TransitionPreview(
        ulong sessionId, ulong observationTick, ulong canonicalHash, ulong seamId, ulong actorStateHead,
        ulong expiresAtTick, ulong arrivalTick, IReadOnlyList<long> destinationAxes, uint dimension,
        uint playerPhase, bool ready, NativeTransitionPreviewV2 nativeValue, object origin)
    {
        SessionId = sessionId;
        ObservationTick = observationTick;
        CanonicalHash = canonicalHash;
        SeamId = seamId;
        ActorStateHead = actorStateHead;
        ExpiresAtTick = expiresAtTick;
        ArrivalTick = arrivalTick;
        DestinationAxes = destinationAxes;
        Dimension = dimension;
        PlayerPhase = playerPhase;
        Ready = ready;
        NativeValue = nativeValue;
        Origin = origin;
    }

    public ulong SessionId { get; }
    public ulong ObservationTick { get; }
    public ulong CanonicalHash { get; }
    public ulong SeamId { get; }
    public ulong ActorStateHead { get; }
    public ulong ExpiresAtTick { get; }
    public ulong ArrivalTick { get; }
    public IReadOnlyList<long> DestinationAxes { get; }
    public uint Dimension { get; }
    public uint PlayerPhase { get; }
    public bool Ready { get; }
    internal NativeTransitionPreviewV2 NativeValue { get; }
    internal object Origin { get; }
}

/// <summary>
/// A copied, native-issued v4 semantic preview. Its identifiers are disclosed
/// display facts only; managed code cannot compose them into a command payload.
/// </summary>
public sealed record D4SemanticActionPreview
{
    internal D4SemanticActionPreview(
        ulong sessionId, ulong observationTick, ulong canonicalHash, SemanticActionV4 action, bool ready,
        ulong primaryId, ulong secondaryId, NativeSemanticActionPreviewV4 nativeValue, object origin)
    {
        SessionId = sessionId;
        ObservationTick = observationTick;
        CanonicalHash = canonicalHash;
        Action = action;
        Ready = ready;
        PrimaryId = primaryId;
        SecondaryId = secondaryId;
        NativeValue = nativeValue;
        Origin = origin;
    }

    public ulong SessionId { get; }
    public ulong ObservationTick { get; }
    public ulong CanonicalHash { get; }
    public SemanticActionV4 Action { get; }
    public bool Ready { get; }
    public ulong PrimaryId { get; }
    public ulong SecondaryId { get; }
    internal NativeSemanticActionPreviewV4 NativeValue { get; }
    internal object Origin { get; }
}

public sealed record TickReceipt(
    bool Committed,
    uint CommandRejection,
    ulong CommittedTick,
    ulong CanonicalHash,
    uint PhaseCount,
    IReadOnlyList<uint> Phases,
    uint D4Rejection);

/// <summary>
/// Immutable copy of the native v6 resident-Echo fixed-tick receipt. The
/// policy identity and work facts explain the already-admitted native choice;
/// they do not permit a managed consumer to reproduce or alter that choice.
/// </summary>
public sealed record LiveGhostAiTickReceiptV6(
    LiveGhostAiTickStatusV6 Status,
    ulong PolicyIdentity,
    ulong CatalogDigest,
    ulong SourceCanonicalHash,
    ulong SourceStateDigest,
    ulong SourceTick,
    ulong WorkBudgetUnits,
    ulong OperationsExamined,
    uint CallerCommandCount,
    uint SubmittedCommandCount,
    bool UsedPolicyCommand,
    bool UsedWaitFallback,
    TickReceipt Tick);

/// <summary>A tiny immutable native-axis copy with no backing array allocation.</summary>
public readonly struct AxisValues : IReadOnlyList<long>
{
    private readonly long _axis0;
    private readonly long _axis1;
    private readonly long _axis2;
    private readonly long _axis3;

    internal AxisValues(long axis0, long axis1, long axis2)
        : this(axis0, axis1, axis2, 0, 3)
    {
    }

    internal AxisValues(long axis0, long axis1, long axis2, long axis3)
        : this(axis0, axis1, axis2, axis3, 4)
    {
    }

    private AxisValues(long axis0, long axis1, long axis2, long axis3, int count)
    {
        _axis0 = axis0;
        _axis1 = axis1;
        _axis2 = axis2;
        _axis3 = axis3;
        Count = count;
    }

    public int Count { get; }

    public long this[int index] => index switch
    {
        0 when Count >= 1 => _axis0,
        1 when Count >= 2 => _axis1,
        2 when Count >= 3 => _axis2,
        3 when Count >= 4 => _axis3,
        _ => throw new ArgumentOutOfRangeException(nameof(index)),
    };

    public IEnumerator<long> GetEnumerator()
    {
        for (int index = 0; index < Count; index++)
        {
            yield return this[index];
        }
    }

    System.Collections.IEnumerator System.Collections.IEnumerable.GetEnumerator() => GetEnumerator();
}

/// <summary>A tiny immutable five-axis native copy with no backing array authority.</summary>
public readonly struct AxisValues5 : IReadOnlyList<long>
{
    private readonly long axis0;
    private readonly long axis1;
    private readonly long axis2;
    private readonly long axis3;
    private readonly long axis4;

    internal AxisValues5(long axis0, long axis1, long axis2, long axis3, long axis4)
    {
        this.axis0 = axis0;
        this.axis1 = axis1;
        this.axis2 = axis2;
        this.axis3 = axis3;
        this.axis4 = axis4;
    }

    public int Count => AbiV7Layout.AxisCount;

    public long this[int index] => index switch
    {
        0 => axis0,
        1 => axis1,
        2 => axis2,
        3 => axis3,
        4 => axis4,
        _ => throw new ArgumentOutOfRangeException(nameof(index)),
    };

    public IEnumerator<long> GetEnumerator()
    {
        yield return axis0;
        yield return axis1;
        yield return axis2;
        yield return axis3;
        yield return axis4;
    }

    System.Collections.IEnumerator System.Collections.IEnumerable.GetEnumerator() => GetEnumerator();
}

/// <summary>A tiny immutable receipt-phase copy with no backing array allocation.</summary>
public readonly struct PhaseValues : IReadOnlyList<uint>
{
    private readonly uint _phase0;
    private readonly uint _phase1;
    private readonly uint _phase2;
    private readonly uint _phase3;
    private readonly uint _phase4;
    private readonly uint _phase5;
    private readonly uint _phase6;
    private readonly uint _phase7;
    private readonly uint _phase8;
    private readonly uint _phase9;
    private readonly uint _phase10;
    private readonly uint _phase11;
    private readonly uint _phase12;

    internal PhaseValues(uint count, uint phase0, uint phase1, uint phase2, uint phase3, uint phase4,
        uint phase5, uint phase6, uint phase7, uint phase8, uint phase9, uint phase10, uint phase11, uint phase12)
    {
        Count = checked((int)count);
        _phase0 = phase0;
        _phase1 = phase1;
        _phase2 = phase2;
        _phase3 = phase3;
        _phase4 = phase4;
        _phase5 = phase5;
        _phase6 = phase6;
        _phase7 = phase7;
        _phase8 = phase8;
        _phase9 = phase9;
        _phase10 = phase10;
        _phase11 = phase11;
        _phase12 = phase12;
    }

    public int Count { get; }

    public uint this[int index] => index switch
    {
        0 when Count >= 1 => _phase0,
        1 when Count >= 2 => _phase1,
        2 when Count >= 3 => _phase2,
        3 when Count >= 4 => _phase3,
        4 when Count >= 5 => _phase4,
        5 when Count >= 6 => _phase5,
        6 when Count >= 7 => _phase6,
        7 when Count >= 8 => _phase7,
        8 when Count >= 9 => _phase8,
        9 when Count >= 10 => _phase9,
        10 when Count >= 11 => _phase10,
        11 when Count >= 12 => _phase11,
        12 when Count >= 13 => _phase12,
        _ => throw new ArgumentOutOfRangeException(nameof(index)),
    };

    public IEnumerator<uint> GetEnumerator()
    {
        for (int index = 0; index < Count; index++)
        {
            yield return this[index];
        }
    }

    System.Collections.IEnumerator System.Collections.IEnumerable.GetEnumerator() => GetEnumerator();
}

public sealed class ArenaNativeException : InvalidOperationException
{
    public ArenaNativeException(string operation, ArenaResult result)
        : base($"Native arena simulation failed to {operation}: {result} ({(uint)result}).")
    {
        Result = result;
    }

    public ArenaResult Result { get; }
}
