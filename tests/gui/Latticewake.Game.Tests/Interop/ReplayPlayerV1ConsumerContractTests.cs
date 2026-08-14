using Latticewake.Game.Interop;

namespace Latticewake.Game.Tests.Interop;

/// <summary>Native ReplayPlayerV1 consumer contract; root registers this after shared P/Invoke integration.</summary>
public static class ReplayPlayerV1ConsumerContractTests
{
    public static void Run()
    {
        CapabilitiesAreBounded();
        AReplayPlayerNeverMutatesItsLiveSource();
    }

    private static void CapabilitiesAreBounded()
    {
        ReplayPlayerCapabilitiesV1 capabilities = NativeReplayPlayerSession.GetCapabilities();
        Expect(capabilities.MaximumArtifactBytes is > 0 and <= (8 * 1024 * 1024) + 256 && capabilities.MaximumLiveSessions is > 0,
            "native ReplayPlayerV1 capabilities must retain their bounded caller-owned envelope");
    }

    private static void AReplayPlayerNeverMutatesItsLiveSource()
    {
        ReplayPlayerCapabilitiesV1 capabilities = NativeReplayPlayerSession.GetCapabilities();
        using var live = NativeArenaSession.CreateDefaultD4();
        Expect(live.SubmitFixedTick(1).Committed, "setup D4 replay tick must commit");
        byte[] replay = live.ExportReplay();
        D4Snapshot before = live.CopySnapshot();
        ExpectCancelledCreate(replay);
        using NativeReplayPlayerSession player = NativeReplayPlayerSession.Create(replay, out ReplayPlayerLoadReceiptV1 loaded);
        Expect(loaded.AcceptedInputBytes == (ulong)replay.Length && loaded.TerminalCanonicalHash != 0,
            "native replay load must disclose only its native receipt facts");
        ReplayPlayerSnapshotV1 initial = player.CopySnapshot();
        bool reachedTerminal = false;
        for (uint index = 0; index < capabilities.MaximumReplayOperations; index++)
        {
            ReplayPlayerStepReceiptV1 step = player.Advance();
            if (!step.Terminal) continue;
            reachedTerminal = true;
            break;
        }
        Expect(reachedTerminal, "native replay player must reach terminal within the negotiated maximum operation count");
        ReplayPlayerSnapshotV1 terminal = player.CopySnapshot();
        Expect(terminal.CanonicalHash == loaded.TerminalCanonicalHash,
            "terminal replay snapshot must match the native terminal receipt hash");
        _ = player.Restart();
        Expect(player.CopySnapshot().CanonicalHash == initial.CanonicalHash,
            "restart must restore the native replay's initial copied hash");
        ExpectSame(before, live.CopySnapshot(), "replay playback must not mutate the live source session");
    }

    private static void ExpectSame(D4Snapshot expected, D4Snapshot actual, string message)
    {
        if (expected.Tick != actual.Tick || expected.CanonicalHash != actual.CanonicalHash) throw new InvalidOperationException(message);
    }
    private static void ExpectCancelledCreate(byte[] replay)
    {
        try
        {
            _ = NativeReplayPlayerSession.Create(replay, out _, cancellationRequested: true);
            throw new InvalidOperationException("cancelled replay-player creation unexpectedly returned a handle");
        }
        catch (ReplayPlayerNativeException error) when (error.Result == ReplayPlayerResultV1.Cancelled) { }
    }
    private static void Expect(bool condition, string message) { if (!condition) throw new InvalidOperationException(message); }
}
