using System.Reflection;
using Latticewake.Game.Interop;
using Latticewake.Game.Interop.MixedSeven;

namespace Latticewake.Game.Tests.Interop;

/// <summary>BCL-only layout and authority-input controls for MixedSeven v1.</summary>
public static class MixedSevenBootstrapConsumerContractTests
{
    public static void Run()
    {
        LayoutIsPinnedAndRequestContainsNoCatalogOrLawSelector();
        ManagedBoundaryRejectsNonAbsoluteRoot();
        ExerciseConfiguredPublicationIfPresent();
    }

    private static void LayoutIsPinnedAndRequestContainsNoCatalogOrLawSelector()
    {
        MixedSevenProductionBootstrap.VerifyAbiLayout();
        Expect(typeof(MixedSevenProductionSession).GetProperty("Handle",
            BindingFlags.Instance | BindingFlags.Public) is null,
            "the new MixedSeven path must not expose a public raw SafeHandle");
        MixedSevenProductionBootstrapConfiguration configuration = new("/opt/latticewake/content", 7, 11);
        Expect(configuration.AbsoluteContentRoot == "/opt/latticewake/content" &&
            configuration.SessionId == 7UL && configuration.MasterSeed == 11UL,
            "public managed startup surface supplies only root and session identity");
    }

    private static void ManagedBoundaryRejectsNonAbsoluteRoot()
    {
        ExpectThrows(() => MixedSevenProductionBootstrap.Start(new("relative/content", 7, 11)),
            "relative root rejects at the managed boundary");
        ExpectThrows(() => MixedSevenProductionBootstrap.Start(new("", 7, 11)),
            "empty root rejects at the managed boundary");
    }

    private static void ExerciseConfiguredPublicationIfPresent()
    {
        string? root = Environment.GetEnvironmentVariable("LATTICEWAKE_MIXED_SEVEN_CONTENT_ROOT");
        if (string.IsNullOrWhiteSpace(root)) return;

        using MixedSevenProductionSession session = MixedSevenProductionBootstrap.Start(
            new(root, SessionId: 0x7001UL, MasterSeed: 0x7002UL));
        MixedSevenProductionBootstrapReceipt receipt = session.Receipt;
        Expect(receipt.ContentGeneration == 2U && receipt.SessionId == 0x7001UL &&
            receipt.MasterSeed == 0x7002UL && receipt.UniverseId != 0U &&
            receipt.WorldId != 0U && receipt.AxisSchemaDigest != 0U && receipt.D4LawHead != 0U &&
            receipt.BootstrapProposalDigest != 0U && receipt.BootstrapReceiptDigest != 0U &&
            receipt.CanonicalHash != 0U && receipt.Msv2TransportSha256 is { Length: 32 },
            "configured MixedSeven publication must return a native-resolved v9 startup receipt");

        using NativeArenaSession player = MixedSevenProductionBootstrap.StartArenaSession(
            new(root, SessionId: 0x7003UL, MasterSeed: 0x7004UL));
        Expect(player.Profile == NativeArenaSessionProfile.MixedSevenD4 && player.UsesMixedSevenProfile,
            "MixedSeven adoption must publish a distinct managed profile");
        Expect(!player.UsesLiveGhostAiFixedTicks,
            "MixedSeven player startup must use ordinary fixed ticks, never live ghost-AI ticks");
        MixedSevenProductionBootstrapReceipt adoptedReceipt = player.MixedSevenBootstrapReceipt
            ?? throw new InvalidOperationException("MixedSeven adoption lost its copied startup receipt");
        D4Snapshot startup = player.CopySnapshot();
        Expect(startup.Tick == 0 && startup.Dimension == 4 && startup.CanonicalHash == adoptedReceipt.CanonicalHash,
            "adopted MixedSeven session must verify its generation-2 startup snapshot hash");
        MixedSevenSemanticSnapshotV1 roster = player.CopyMixedSevenSemanticSnapshot();
        Expect(roster.Tick == 0 && roster.SourceGeneration == 1 &&
            roster.CanonicalHash == startup.CanonicalHash && roster.Lanes.Count == 7 &&
            roster.BootstrapProposalDigest == adoptedReceipt.BootstrapProposalDigest &&
            roster.BootstrapReceiptDigest == adoptedReceipt.BootstrapReceiptDigest,
            "managed MixedSeven player receives the exact canonical seven-resident semantic copy");
        MixedSevenRoleV1[] roles = [MixedSevenRoleV1.Wayfarer, MixedSevenRoleV1.AlliedChampion,
            MixedSevenRoleV1.OrdinaryHostile, MixedSevenRoleV1.EnemyChampion, MixedSevenRoleV1.Echo,
            MixedSevenRoleV1.BossComponentA, MixedSevenRoleV1.BossComponentB];
        for (int lane = 0; lane < roles.Length; lane++)
            Expect(roster.Lanes[lane].Lane == lane && roster.Lanes[lane].Role == roles[lane] &&
                roster.Lanes[lane].StableIdentity != 0 && roster.Lanes[lane].FactionBindingIdentity != 0 &&
                roster.Lanes[lane].CurrentHealth != 0,
                "managed semantic roster preserves each authority-owned role, faction and health");
        Expect(roster.Lanes[5].Team == MixedSevenTeamV1.Boss && roster.Lanes[6].Team == MixedSevenTeamV1.Boss &&
            roster.Lanes[5].BossParentIdentity == roster.Lanes[6].BossParentIdentity &&
            roster.Lanes[5].BossParentIdentity != 0,
            "managed semantic roster exposes the lawful two-component boss relationship");
        Expect(roster.Lanes[0].Content == MixedSevenContentSemanticV1.Pathfinder &&
            roster.Lanes[1].Content == MixedSevenContentSemanticV1.Ora &&
            roster.Lanes[2].Content == MixedSevenContentSemanticV1.GardenRaider &&
            roster.Lanes[3].Content == MixedSevenContentSemanticV1.PrismHerald &&
            roster.Lanes[4].Content == MixedSevenContentSemanticV1.Counterfold &&
            roster.Lanes[5].Content == MixedSevenContentSemanticV1.CounterfoldJudgeForecastDais &&
            roster.Lanes[6].Content == MixedSevenContentSemanticV1.CounterfoldJudgeReturnWard &&
            roster.Lanes[3].Faction == MixedSevenFactionSemanticV1.PrismCourt &&
            roster.Lanes[3].PrimaryAction == MixedSevenActionSemanticV1.PrismShear &&
            roster.Lanes[3].PrimaryTell == MixedSevenTellSemanticV1.PrismShear &&
            roster.Lanes[3].Counterplay == MixedSevenCounterplaySemanticV1.VerifyForecast &&
            roster.Lanes[3].MoralTension == MixedSevenMoralTensionSemanticV1.WithheldForecast,
            "managed copy preserves the exact admitted named-content and moral-counterplay taxonomy");
        long allocationBefore = GC.GetAllocatedBytesForCurrentThread();
        for (int frame = 0; frame < 16; frame++)
            Expect(ReferenceEquals(roster, player.CopyMixedSevenSemanticSnapshot()),
                "warm MixedSeven semantic copies reuse the session-owned observation");
        long allocated = GC.GetAllocatedBytesForCurrentThread() - allocationBefore;
        Expect(allocated == 0,
            $"warm MixedSeven semantic copies must allocate zero managed bytes; observed {allocated}");
        uint ordinaryHostileHealthBefore = roster.Lanes[2].CurrentHealth;
        Assembly game = typeof(NativeArenaSession).Assembly;
        Type controllerType = game.GetType("Latticewake.Game.App.GameJourneyController", throwOnError: true)!;
        Type intentType = game.GetType("Latticewake.Game.Input.PlayerIntent", throwOnError: true)!;
        object controller = controllerType.GetConstructor(BindingFlags.Instance | BindingFlags.NonPublic,
            binder: null, [typeof(NativeArenaSession)], modifiers: null)!.Invoke([player]);
        object strike = Enum.Parse(intentType, "UseSpectralStrike");
        var execute = controllerType.GetMethod("Execute", BindingFlags.Instance | BindingFlags.NonPublic)!;
        string[] strikeOutput = ((IEnumerable<string>)execute.Invoke(controller, [strike])!).ToArray();
        Expect(strikeOutput.Any(line => line.Contains("committed", StringComparison.OrdinalIgnoreCase)),
            "the ordinary player Q mapping must commit through the MixedSeven fixed-tick boundary");
        Expect(strikeOutput.Any(line => line.Contains("Prism Herald", StringComparison.Ordinal) &&
            line.Contains("Prism Court", StringComparison.Ordinal)) &&
            strikeOutput.Any(line => line.Contains("contrary records are withheld", StringComparison.Ordinal) &&
            line.Contains("not an ethical verdict", StringComparison.Ordinal)),
            "accessible presentation names the admitted champion and moral conflict without essentializing its faction");
        MixedSevenSemanticSnapshotV1 advancedRoster = player.CopyMixedSevenSemanticSnapshot();
        Expect(ReferenceEquals(roster, advancedRoster) && advancedRoster.Tick == 1 &&
            advancedRoster.SourceGeneration == 2 && advancedRoster.CanonicalHash != startup.CanonicalHash &&
            advancedRoster.Lanes.All(lane => lane.IssuerSequence == 1) &&
            advancedRoster.Lanes[2].CurrentHealth + 12U == ordinaryHostileHealthBefore &&
            advancedRoster.Lanes[3].CurrentHealth == 100U,
            "the reusable managed roster exposes the committed contact-targeted Q damage and all seven legal-intent lanes");
        byte[] strikeSave = player.ExportResumableSave();
        ulong strikeHash = advancedRoster.CanonicalHash;
        Expect(player.AdvanceOneTick().Committed && player.CopyMixedSevenSemanticSnapshot().Tick == 2,
            "a later canonical tick creates a distinct state before strike-save restoration");
        PersistenceRestoreReceipt restored = player.ReplaceFromResumableSave(strikeSave);
        MixedSevenSemanticSnapshotV1 restoredRoster = player.CopyMixedSevenSemanticSnapshot();
        Expect(restored.Tick == 1 && restored.CanonicalHash == strikeHash &&
            restoredRoster.Tick == 1 && restoredRoster.CanonicalHash == strikeHash &&
            restoredRoster.Lanes[2].CurrentHealth + 12U == ordinaryHostileHealthBefore &&
            restoredRoster.Lanes[5].BossRetired == false && restoredRoster.Lanes[6].BossRetired == false,
            "resumable cold replacement preserves the exact Q consequence and pre-commit boss phase");
        ((IDisposable)controller).Dispose();
        ExpectThrows<ObjectDisposedException>(() => player.CopySnapshot(),
            "disposing the adopted player session must release its sole native handle owner");
    }

    private static void ExpectThrows(Action action, string message)
    {
        try { action(); }
        catch (ArgumentException) { return; }
        throw new InvalidOperationException(message);
    }

    private static void ExpectThrows<TException>(Action action, string message)
        where TException : Exception
    {
        try { action(); }
        catch (TException) { return; }
        throw new InvalidOperationException(message);
    }

    private static void Expect(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
