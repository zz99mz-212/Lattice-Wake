using Latticewake.Game.Interop;

namespace Latticewake.Game.App;

/// <summary>
/// Linux product save-slot composition. The managed layer creates one explicit
/// slot directory and transports opaque LWRS bytes; native AtomicStore owns
/// fixed leaf names, verification, replacement, recovery, and prior retention.
/// </summary>
internal static class NativeDurableSaveJourney
{
    internal static string StoreDirectory(ArtifactFileTarget target) => target.FullPath + ".store";

    internal static DurableSaveCommit Persist(ArtifactFileTarget target, byte[] artifact)
    {
        ArgumentNullException.ThrowIfNull(target);
        ArgumentNullException.ThrowIfNull(artifact);
        string directory = StoreDirectory(target);
        using NativeAtomicStoreSession store = NativeAtomicStoreSession.Open(
            directory, createFinalDirectoryIfMissing: true);
        AtomicStoreRecoveryReceiptV1 recovery = store.Recover();
        AtomicStoreCommitReceiptV1 committed = store.Persist(artifact);
        return new DurableSaveCommit(directory, committed, recovery);
    }

    internal static DurableSaveLoad Load(ArtifactFileTarget target)
    {
        ArgumentNullException.ThrowIfNull(target);
        string directory = StoreDirectory(target);
        if (!Directory.Exists(directory))
        {
            throw new FileNotFoundException("The requested native durable save slot does not exist.", directory);
        }

        using NativeAtomicStoreSession store = NativeAtomicStoreSession.Open(directory);
        AtomicStoreRecoveryReceiptV1 recovery = store.Recover();
        AtomicStoreCurrentV1 current = store.CopyCurrent();
        return new DurableSaveLoad(directory, current.OpaqueArtifact, current.Receipt, recovery);
    }
}

internal sealed record DurableSaveCommit(
    string StoreDirectory,
    AtomicStoreCommitReceiptV1 Commit,
    AtomicStoreRecoveryReceiptV1 Recovery);

internal sealed record DurableSaveLoad(
    string StoreDirectory,
    byte[] Artifact,
    AtomicStoreLoadReceiptV1 Load,
    AtomicStoreRecoveryReceiptV1 Recovery);
