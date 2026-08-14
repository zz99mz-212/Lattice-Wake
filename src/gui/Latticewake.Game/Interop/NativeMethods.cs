using System.Reflection;
using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// P/Invoke declarations for the frozen native C ABI.  It returns only POD
/// copies and accepts only caller-owned POD input; it has no callbacks.
/// </summary>
internal static class NativeMethods
{
    private const string LibraryName = "arena_simulation";

    static NativeMethods()
    {
        NativeLibrary.SetDllImportResolver(typeof(NativeMethods).Assembly, ResolveLibrary);
    }

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern uint arena_simulation_abi_version();

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_capabilities_v2(
        ref NativeCapabilitiesV2 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_capabilities_v3(
        ref NativeCapabilitiesV3 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_capabilities_v4(
        ref NativeCapabilitiesV4 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_create(
        ref NativeSimulationConfig config, out ulong handle);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_destroy(ulong handle);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_submit_commands_v2(
        ulong handle, ref NativeCommandV2 commands, uint commandCount);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_acquire_d4_transition_preview_v2(
        ulong handle, ref NativeTransitionPreviewV2 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_submit_d4_transition_v2(
        ulong handle, ref NativeCommandV2 command, ref NativeTransitionPreviewV2 preview);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_advance_one_tick_v2(
        ulong handle, ref NativeTickReceiptV2 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_snapshot_v2(
        ulong handle, ref NativeSnapshotV2 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d4_projection_v2(
        ulong handle, ref NativeProjectionV2 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d5_projection_v1(
        ulong handle, ref NativeD5ProjectionV1 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_mixed_seven_semantic_v1(
        ulong handle, ref MixedSeven.NativeMixedSevenSemanticV1 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d5_consequence_v1(
        ulong handle, ref NativeD5ConsequenceV1 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_choose_d5_aftermath_v1(
        ulong handle, ref NativeD5AftermathRequestV1 request,
        ref NativeD5AftermathReceiptV1 receipt, uint receiptBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d5_deception_v1(
        ulong handle, ref NativeD5DeceptionV1 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d5_deception_v2(
        ulong handle, ref NativeD5DeceptionV2 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_confront_d5_deception_v1(
        ulong handle, ref NativeD5ConfrontationRequestV1 request,
        ref NativeD5ConfrontationReceiptV1 receipt, uint receiptBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d6_semantic_v1(
        ulong handle, ref NativeD6SemanticV1 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_d6_capabilities_v1(
        ref NativeD6CapabilitiesV1 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_cut_over_to_d6_v1(
        ulong handle, ref NativeD6CutoverRequestV1 request, ref NativeD6AdmissionReceiptV1 receipt,
        uint receiptBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_export_d6_wire_v1(
        ulong handle, [Out] byte[]? bytes, uint byteBufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_import_d6_wire_v1(
        ulong handle, [In] byte[] bytes, uint byteCount, ref NativeD6ImportRequestV1 request,
        ref NativeD6AdmissionReceiptV1 receipt, uint receiptBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_submit_d6_intent_v1(
        ulong handle, ref NativeD6IntentV1 intent, ref NativeD6IntentReceiptV1 receipt,
        uint receiptBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_render_d4_slice_v3(
        ulong handle,
        ref NativeD4RenderRequestV3 request,
        [Out] byte[] rgbaBuffer,
        uint rgbaBufferBytes,
        ref NativeD4RenderReceiptV3 receiptBuffer,
        uint receiptBufferBytes,
        ref uint outRequiredRgbaBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_acquire_semantic_action_preview_v4(
        ulong handle, uint actionKind, ref NativeSemanticActionPreviewV4 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_submit_semantic_action_v4(
        ulong handle, ref NativeSemanticCommandV4 command, IntPtr previewOrNull);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_submit_semantic_action_v4(
        ulong handle, ref NativeSemanticCommandV4 command, ref NativeSemanticActionPreviewV4 preview);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_cancel_semantic_seam_preview_v4(
        ulong handle, ref NativeSemanticActionPreviewV4 preview);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_capabilities_v5(
        ref NativeCapabilitiesV5 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_export_resumable_v5(
        ulong handle, [Out] byte[] byteBuffer, uint byteBufferBytes, ref uint outRequiredBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_replace_from_resumable_v5(
        ulong handle, [In] byte[] bytes, uint byteCount,
        ref NativeSimulationRestoreReceiptV5 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_export_replay_v5(
        ulong handle, [Out] byte[] byteBuffer, uint byteBufferBytes, ref uint outRequiredBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_scene3d_capabilities_v5(
        ref NativeScene3dCapabilitiesV5 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_render_scene3d_v5(
        ulong handle, ref NativeScene3dRenderRequestV5 request,
        [Out] byte[] rgbaBuffer, uint rgbaBufferBytes,
        ref NativeScene3dRenderReceiptV5 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredRgbaBytes, ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_capabilities_v6(
        ref NativeCapabilitiesV6 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_advance_live_ghost_ai_tick_v6(
        ulong handle, ref NativeLiveGhostAiTickRequestV6 request,
        ref NativeLiveGhostAiTickReceiptV6 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_get_capabilities_v7(
        ref NativeCapabilitiesV7 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_cut_over_to_d5_v7(
        ulong handle, ref NativeD5CutoverRequestV7 request,
        ref NativeD5CutoverReceiptV7 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d5_campaign_snapshot_v7(
        ulong handle, ref NativeD5CampaignSnapshotV7 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_copy_d5_route_previews_v7(
        ulong handle, ref NativeD5RoutePreviewsV7 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_acquire_d5_route_step_preview_v7(
        ulong handle, ulong routeId, uint stepIndex, ref NativeD5RouteStepPreviewV7 buffer,
        uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_acquire_d5_seam_preview_v7(
        ulong handle, ulong routeId, ref NativeD5SeamPreviewV7 buffer, uint bufferBytes, ref uint outRequired);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_submit_d5_intent_v7(
        ulong handle, ref NativeD5IntentV7 intent, IntPtr previewOrNull,
        ref NativeD5IntentReceiptV7 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ArenaResult arena_simulation_submit_d5_intent_v7(
        ulong handle, ref NativeD5IntentV7 intent, ref NativeD5SeamPreviewV7 preview,
        ref NativeD5IntentReceiptV7 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ReplayPlayerResultV1 arena_replay_player_get_capabilities_v1(
        ref NativeReplayPlayerCapabilitiesV1 buffer, uint bufferBytes, ref uint outRequiredBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ReplayPlayerResultV1 arena_replay_player_create_v1(
        ref NativeReplayPlayerCreateRequestV1 request, out ulong handle,
        ref NativeReplayPlayerLoadReceiptV1 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ReplayPlayerResultV1 arena_replay_player_destroy_v1(ulong handle);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ReplayPlayerResultV1 arena_replay_player_advance_v1(
        ulong handle, ref NativeReplayPlayerOperationRequestV1 request,
        ref NativeReplayPlayerStepReceiptV1 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ReplayPlayerResultV1 arena_replay_player_restart_v1(
        ulong handle, ref NativeReplayPlayerOperationRequestV1 request,
        ref NativeReplayPlayerLoadReceiptV1 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ReplayPlayerResultV1 arena_replay_player_copy_snapshot_v1(
        ulong handle, ref NativeReplayPlayerSnapshotV1 buffer, uint bufferBytes,
        ref uint outRequiredBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ReplayPlayerResultV1 arena_replay_player_copy_d4_projection_v1(
        ulong handle, ref NativeReplayPlayerD4ProjectionV1 buffer, uint bufferBytes,
        ref uint outRequiredBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern AtomicStoreResultV1 arena_atomic_store_get_capabilities_v1(
        ref NativeAtomicStoreCapabilitiesV1 buffer, uint bufferBytes, ref uint outRequiredBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern AtomicStoreResultV1 arena_atomic_store_open_v1(
        ref NativeAtomicStoreOpenRequestV1 request, out ulong handle);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern AtomicStoreResultV1 arena_atomic_store_destroy_v1(ulong handle);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern AtomicStoreResultV1 arena_atomic_store_persist_v1(
        ulong handle, ref NativeAtomicStorePersistRequestV1 request,
        ref NativeAtomicStoreCommitReceiptV1 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern AtomicStoreResultV1 arena_atomic_store_recover_v1(
        ulong handle, ref NativeAtomicStoreOperationRequestV1 request,
        ref NativeAtomicStoreRecoveryReceiptV1 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredReceiptBytes);

    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern AtomicStoreResultV1 arena_atomic_store_copy_current_v1(
        ulong handle, ref NativeAtomicStoreOperationRequestV1 request,
        [Out] byte[] artifactBuffer, uint artifactBufferBytes,
        ref NativeAtomicStoreLoadReceiptV1 receiptBuffer, uint receiptBufferBytes,
        ref uint outRequiredArtifactBytes, ref uint outRequiredReceiptBytes);

    // The v6 bootstrap is an additive, pointer-free factory. It has its own
    // status domain because it can reject an installed content/climate head
    // before a simulation handle exists; do not coerce that fact into an
    // ArenaResult.
    [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern D4BootstrapStatusV6 arena_simulation_create_d4_bootstrap_v6(
        [In] ref NativeD4BootstrapRequestV6 request, uint requestBytes,
        out ulong handle, out NativeD4BootstrapHandoffV6 handoff, uint handoffBytes);

    private static IntPtr ResolveLibrary(string libraryName, Assembly assembly, DllImportSearchPath? searchPath)
    {
        if (!string.Equals(libraryName, LibraryName, StringComparison.Ordinal))
        {
            return IntPtr.Zero;
        }

        string? configuredPath = Environment.GetEnvironmentVariable("ARENA_NATIVE_LIBRARY");
        return string.IsNullOrWhiteSpace(configuredPath) ? IntPtr.Zero : NativeLibrary.Load(configuredPath);
    }
}
