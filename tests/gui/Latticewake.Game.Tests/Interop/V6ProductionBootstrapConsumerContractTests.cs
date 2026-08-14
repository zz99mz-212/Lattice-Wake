using Latticewake.Game.Interop;

namespace Latticewake.Game.Tests.Interop;

/// <summary>
/// Consumer-side negatives for the pointer-free v6 factory. The optional
/// positive route is exercised only when root validation supplies a staged
/// publication; this harness never fabricates an LTC1 package in managed
/// code.
/// </summary>
public static class V6ProductionBootstrapConsumerContractTests
{
    public static void Run()
    {
        InvalidRootRejectsBeforeCreation();
        MissingPublicationRejectsAtomically();
        LegacySessionsKeepTheV4FixedTickRoute();
        ExerciseConfiguredPublicationIfPresent();
    }

    private static void InvalidRootRejectsBeforeCreation()
    {
        ExpectThrows<DirectoryNotFoundException>(() => NativeArenaSession.CreateProductionD4(
            new D4ProductionBootstrapConfiguration("/definitely-not-a-latticewake-content-root",
                Configuration(6101, 0x6101))),
            "a missing production root must reject before factory publication");
    }

    private static void MissingPublicationRejectsAtomically()
    {
        using var session = NativeArenaSession.CreateD4(Configuration(6102, 0x6102));
        D4Snapshot before = session.CopySnapshot();
        string emptyRoot = Directory.CreateTempSubdirectory("latticewake-v6-empty-").FullName;
        try
        {
            try
            {
                _ = NativeArenaSession.CreateProductionD4(new D4ProductionBootstrapConfiguration(emptyRoot,
                    Configuration(6103, 0x6103)));
                throw new InvalidOperationException("An empty content root unexpectedly produced a live handle.");
            }
            catch (D4BootstrapException error) when (error.Status == D4BootstrapStatusV6.ContentReceiptRejected)
            {
                ExpectSameSnapshot(before, session.CopySnapshot(),
                    "a rejected v6 factory request must not mutate an existing native authority");
            }
        }
        finally
        {
            Directory.Delete(emptyRoot, recursive: true);
        }
    }

    private static void ExerciseConfiguredPublicationIfPresent()
    {
        string? contentRoot = Environment.GetEnvironmentVariable("LATTICEWAKE_CONTENT_ROOT");
        if (string.IsNullOrWhiteSpace(contentRoot))
        {
            return;
        }

        using NativeArenaSession session = NativeArenaSession.CreateProductionD4(
            new D4ProductionBootstrapConfiguration(contentRoot, Configuration(6104, 0x6104)));
        D4ProductionBootstrapReceipt receipt = session.ProductionBootstrapReceipt
            ?? throw new InvalidOperationException("Production-created session did not retain its copied v6 handoff.");
        Expect(receipt.ContentGeneration == 1 && receipt.CatalogDigest == 7_555_807_121_937_391_451UL &&
               receipt.ClimateManifestDigest != 0 && receipt.EncodedBootstrapReceipt.Length == 104,
            "the optional staged publication must return the pinned v6 handoff facts");
        Expect(session.CopySnapshot().Dimension == 4,
            "the native v6 factory must return a live D4 authoritative handle");
        Expect(session.UsesLiveGhostAiFixedTicks,
            "only receipt-backed production handles may expose the native live ghost-AI fixed-tick route");

        D4Snapshot before = session.CopySnapshot();
        LiveGhostAiTickReceiptV6 combined = session.SubmitLiveGhostAiFixedTick(
            before.Tick + 1, SemanticActionV4.RoutePulse);
        Expect(combined.Status is LiveGhostAiTickStatusV6.PolicyCommandCommitted or
               LiveGhostAiTickStatusV6.FallbackCommandCommitted,
            "the production bootstrap must commit its native-owned ghost policy or identity-bound fallback");
        Expect(combined.Tick.Committed && combined.SourceTick == before.Tick &&
               combined.Tick.CommittedTick == before.Tick + 1 &&
               combined.CallerCommandCount == 1 && combined.SubmittedCommandCount == 2 &&
               combined.Tick.CanonicalHash == session.CopySnapshot().CanonicalHash,
            "the combined fixed tick must compose exactly one public player command and one native ghost command atomically");

        LiveGhostAiTickReceiptV6 guarded = session.SubmitLiveGhostAiFixedTick(
            combined.Tick.CommittedTick + 1, SemanticActionV4.RoutePulse);
        Expect(guarded.Tick.Committed && guarded.CallerCommandCount == 1 &&
               guarded.SubmittedCommandCount == 2,
            "W/Route Pulse must become the exact objective-bound guard during the disclosed telegraph window");
        LiveGhostAiTickReceiptV6 resolved = session.SubmitLiveGhostAiFixedTick(
            guarded.Tick.CommittedTick + 1);
        Expect(resolved.Status == LiveGhostAiTickStatusV6.PolicyCommandCommitted &&
               resolved.Tick.Committed && resolved.UsedPolicyCommand,
            "the native resident Echo must commit its guarded objective strike on the following fixed tick");

        D4Snapshot staleBefore = session.CopySnapshot();
        LiveGhostAiTickReceiptV6 stale = session.SubmitLiveGhostAiFixedTick(
            staleBefore.Tick + 1, expectedCanonicalHash: staleBefore.CanonicalHash ^ 1UL);
        Expect(stale.Status == LiveGhostAiTickStatusV6.StaleExpectedCanonicalHash && !stale.Tick.Committed,
            "a stale v6 source guard must reject before a policy decision or canonical tick");
        ExpectSameSnapshot(staleBefore, session.CopySnapshot(),
            "a stale v6 source guard must leave production canonical authority unchanged");

        LiveGhostAiTickReceiptV6 recovered = session.SubmitLiveGhostAiFixedTick(staleBefore.Tick + 1);
        Expect(recovered.Tick.Committed && recovered.Tick.CommittedTick == staleBefore.Tick + 1,
            "a stale v6 preflight must preserve the original canonical target for its subsequent native retry");
    }

    private static void LegacySessionsKeepTheV4FixedTickRoute()
    {
        using var legacy = NativeArenaSession.CreateD4(Configuration(6105, 0x6105));
        Expect(!legacy.UsesLiveGhostAiFixedTicks,
            "legacy configuration-only sessions must not silently opt into production ghost policy");
        ExpectThrows<InvalidOperationException>(() => legacy.SubmitLiveGhostAiFixedTick(1),
            "legacy sessions must reject v6 live ghost-AI ticks instead of changing their v4 deterministic path");
        Expect(legacy.SubmitFixedTick(1).Committed,
            "legacy sessions retain the existing ABI-v4 Wait fixed-tick path after v6 production routing is added");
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

    private static void Expect(bool condition, string message)
    {
        if (!condition)
        {
            throw new InvalidOperationException(message);
        }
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
