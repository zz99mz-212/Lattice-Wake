using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>Serialized caller-owned consumer of the native ReplayPlayerV1.</summary>
public sealed class NativeReplayPlayerSession : IDisposable
{
    private readonly object gate = new();
    private ulong handle;
    private bool disposed;

    private NativeReplayPlayerSession(ulong handle) => this.handle = handle;

    ~NativeReplayPlayerSession() => ReleaseHandle();

    public static ReplayPlayerCapabilitiesV1 GetCapabilities()
    {
        AbiReplayPlayerV1Layout.VerifyManagedLayout();
        NativeReplayPlayerCapabilitiesV1 native = default;
        uint required = 0;
        ThrowOnFailure(NativeMethods.arena_replay_player_get_capabilities_v1(ref native, AbiReplayPlayerV1Layout.CapabilitiesBytes, ref required), "query replay-player capabilities");
        if (required != AbiReplayPlayerV1Layout.CapabilitiesBytes || native.StructSize != required || native.AbiVersion != AbiReplayPlayerV1Layout.Version || native.ReservedMustBeZero != 0 || native.MaximumArtifactBytes == 0 || native.MaximumArtifactBytes > AbiReplayPlayerV1Layout.MaximumArtifactBytes || native.MaximumLiveSessions is 0 or > 16 || native.MaximumReplayOperations == 0 || (native.FeatureFlags & AbiReplayPlayerV1Layout.RequiredFeatures) != AbiReplayPlayerV1Layout.RequiredFeatures)
            throw new InvalidOperationException("Native replay-player capabilities did not satisfy the v1 copied contract.");
        return new(native.MaximumArtifactBytes, native.MaximumLiveSessions, native.MaximumReplayOperations, native.FeatureFlags);
    }

    public static NativeReplayPlayerSession Create(byte[] replayBytes, out ReplayPlayerLoadReceiptV1 receipt, bool cancellationRequested = false)
    {
        ArgumentNullException.ThrowIfNull(replayBytes);
        if (replayBytes.Length == 0 || replayBytes.Length > AbiReplayPlayerV1Layout.MaximumArtifactBytes)
            throw new ArgumentOutOfRangeException(nameof(replayBytes));
        _ = GetCapabilities();
        GCHandle pin = GCHandle.Alloc(replayBytes, GCHandleType.Pinned);
        try
        {
            var request = new NativeReplayPlayerCreateRequestV1 { StructSize = AbiReplayPlayerV1Layout.CreateRequestBytes, AbiVersion = AbiReplayPlayerV1Layout.Version, ReplayBytes = pin.AddrOfPinnedObject(), ReplayByteCount = checked((uint)replayBytes.Length), CancellationRequested = cancellationRequested ? 1U : 0U };
            NativeReplayPlayerLoadReceiptV1 nativeReceipt = default;
            uint required = 0;
            ReplayPlayerResultV1 result = NativeMethods.arena_replay_player_create_v1(ref request, out ulong handle, ref nativeReceipt, AbiReplayPlayerV1Layout.LoadReceiptBytes, ref required);
            ThrowOnFailure(result, "create replay player");
            if (handle == 0) throw new InvalidOperationException("Native replay player returned a zero opaque handle.");
            try
            {
                receipt = ToLoadReceipt(required, nativeReceipt);
                return new NativeReplayPlayerSession(handle);
            }
            catch
            {
                _ = NativeMethods.arena_replay_player_destroy_v1(handle);
                throw;
            }
        }
        finally { pin.Free(); }
    }

    public ReplayPlayerStepReceiptV1 Advance(bool cancellationRequested = false) => WithHandle(value =>
    {
        var request = OperationRequest(cancellationRequested); NativeReplayPlayerStepReceiptV1 native = default; uint required = 0;
        ThrowOnFailure(NativeMethods.arena_replay_player_advance_v1(value, ref request, ref native, AbiReplayPlayerV1Layout.StepReceiptBytes, ref required), "advance replay player");
        return ToStepReceipt(required, native);
    });

    public ReplayPlayerLoadReceiptV1 Restart(bool cancellationRequested = false) => WithHandle(value =>
    {
        var request = OperationRequest(cancellationRequested); NativeReplayPlayerLoadReceiptV1 native = default; uint required = 0;
        ThrowOnFailure(NativeMethods.arena_replay_player_restart_v1(value, ref request, ref native, AbiReplayPlayerV1Layout.LoadReceiptBytes, ref required), "restart replay player");
        return ToLoadReceipt(required, native);
    });

    public ReplayPlayerSnapshotV1 CopySnapshot() => WithHandle(value =>
    {
        var native = new NativeReplayPlayerSnapshotV1 { PlayerAxes = new long[4], GhostAxes = new long[4] }; uint required = 0;
        ThrowOnFailure(NativeMethods.arena_replay_player_copy_snapshot_v1(value, ref native, AbiReplayPlayerV1Layout.SnapshotBytes, ref required), "copy replay-player snapshot");
        if (required != AbiReplayPlayerV1Layout.SnapshotBytes || native.StructSize != required || native.AbiVersion != AbiReplayPlayerV1Layout.Version || native.Dimension is < 4 or > 5 || native.PlayerAxes.Length != 4 || native.GhostAxes.Length != 4) throw new InvalidOperationException("Native replay snapshot did not satisfy the v1 copied contract.");
        return new ReplayPlayerSnapshotV1(native.Tick, native.CanonicalHash, native.Dimension, native.PlayerPhase, native.PlayerAxes, native.GhostAxes, native.GhostVitalityMilliunits, native.GhostStatusCount, native.CombatEventCount, native.CausalEventCount, native.UniverseTicks, native.ProperSubticks, native.LastCausalObservationTick);
    });

    public ReplayPlayerD4ProjectionV1 CopyD4Projection() => WithHandle(value =>
    {
        var native = new NativeReplayPlayerD4ProjectionV1 { PlayerSpatialAxes = new long[3], GhostSpatialAxes = new long[3] }; uint required = 0;
        ReplayPlayerResultV1 result = NativeMethods.arena_replay_player_copy_d4_projection_v1(value, ref native, AbiReplayPlayerV1Layout.D4ProjectionBytes, ref required);
        if (result == ReplayPlayerResultV1.D4ProjectionUnavailable) throw new ReplayPlayerNativeException(result, "D4 projection is unavailable for the current replay operation.");
        ThrowOnFailure(result, "copy replay D4 projection");
        if (required != AbiReplayPlayerV1Layout.D4ProjectionBytes || native.StructSize != required || native.AbiVersion != AbiReplayPlayerV1Layout.Version || native.Dimension != 4 || native.PlayerSpatialAxes.Length != 3 || native.GhostSpatialAxes.Length != 3) throw new InvalidOperationException("Native replay D4 projection did not satisfy the v1 copied contract.");
        return new ReplayPlayerD4ProjectionV1(native.ObservationTick, native.CanonicalHash, native.Dimension, native.VisibleActorCount, native.PlayerSpatialAxes, native.GhostSpatialAxes, native.PlayerHiddenAxis, native.GhostHiddenAxis, native.DisclosureFlags);
    });

    public void Dispose()
    {
        ReleaseHandle();
        GC.SuppressFinalize(this);
    }

    private void ReleaseHandle()
    {
        lock (gate)
        {
            if (disposed) return;
            disposed = true; ulong value = handle; handle = 0;
            if (value != 0) _ = NativeMethods.arena_replay_player_destroy_v1(value);
        }
    }

    private T WithHandle<T>(Func<ulong, T> operation) { lock (gate) { if (disposed || handle == 0) throw new ObjectDisposedException(nameof(NativeReplayPlayerSession)); return operation(handle); } }
    private static NativeReplayPlayerOperationRequestV1 OperationRequest(bool cancelled) => new() { StructSize = AbiReplayPlayerV1Layout.OperationRequestBytes, AbiVersion = AbiReplayPlayerV1Layout.Version, CancellationRequested = cancelled ? 1U : 0U };
    private static ReplayPlayerLoadReceiptV1 ToLoadReceipt(uint required, NativeReplayPlayerLoadReceiptV1 value) { if (required != AbiReplayPlayerV1Layout.LoadReceiptBytes || value.StructSize != required || value.AbiVersion != AbiReplayPlayerV1Layout.Version || !Enum.IsDefined(value.Status) || value.ReservedMustBeZero != 0 || value.AcceptedInputBytes == 0 || value.MaximumRetainedReplayBytes < value.AcceptedInputBytes) throw new InvalidOperationException("Native replay load receipt did not satisfy the v1 copied contract."); return new(value.Status, value.D4TickCount, value.D5IntentCount, value.TerminalCanonicalHash, value.AcceptedInputBytes, value.MaximumRetainedReplayBytes); }
    private static ReplayPlayerStepReceiptV1 ToStepReceipt(uint required, NativeReplayPlayerStepReceiptV1 value) { if (required != AbiReplayPlayerV1Layout.StepReceiptBytes || value.StructSize != required || value.AbiVersion != AbiReplayPlayerV1Layout.Version || !Enum.IsDefined(value.Status) || !Enum.IsDefined(value.Operation) || value.Terminal > 1 || value.ReservedMustBeZero != 0) throw new InvalidOperationException("Native replay step receipt did not satisfy the v1 copied contract."); return new(value.Status, value.Operation, value.OperationIndex, value.CanonicalHash, value.Terminal != 0); }
    private static void ThrowOnFailure(ReplayPlayerResultV1 result, string operation) { if (result != ReplayPlayerResultV1.Ok) throw new ReplayPlayerNativeException(result, $"Native replay player failed to {operation}: {result}."); }
}

public sealed record ReplayPlayerCapabilitiesV1(uint MaximumArtifactBytes, uint MaximumLiveSessions, uint MaximumReplayOperations, ulong FeatureFlags);
public sealed record ReplayPlayerLoadReceiptV1(ReplayPlayerStatusV1 Status, ulong D4TickCount, ulong D5IntentCount, ulong TerminalCanonicalHash, ulong AcceptedInputBytes, ulong MaximumRetainedReplayBytes);
public sealed record ReplayPlayerStepReceiptV1(ReplayPlayerStatusV1 Status, ReplayPlayerOperationV1 Operation, ulong OperationIndex, ulong CanonicalHash, bool Terminal);
public sealed record ReplayPlayerSnapshotV1(ulong Tick, ulong CanonicalHash, uint Dimension, uint PlayerPhase, IReadOnlyList<long> PlayerAxes, IReadOnlyList<long> GhostAxes, int GhostVitalityMilliunits, uint GhostStatusCount, uint CombatEventCount, uint CausalEventCount, ulong UniverseTicks, ulong ProperSubticks, ulong LastCausalObservationTick);
public sealed record ReplayPlayerD4ProjectionV1(ulong ObservationTick, ulong CanonicalHash, uint Dimension, uint VisibleActorCount, IReadOnlyList<long> PlayerSpatialAxes, IReadOnlyList<long> GhostSpatialAxes, long PlayerHiddenAxis, long GhostHiddenAxis, ulong DisclosureFlags);
public sealed class ReplayPlayerNativeException(ReplayPlayerResultV1 result, string message) : InvalidOperationException(message) { public ReplayPlayerResultV1 Result { get; } = result; }
