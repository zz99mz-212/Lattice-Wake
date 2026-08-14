using Latticewake.Game.Interop;

namespace Latticewake.Game.App;

/// <summary>
/// Linux LWD6 slot transport. This type never imports canonical state; the
/// controller must cold-admit the returned bytes into a fresh compatible
/// NativeArenaSession and publish that candidate only after complete success.
/// </summary>
internal static class D6DurableSaveJourneyV1
{
    internal static string StoreDirectory(ArtifactFileTarget target) =>
        target.FullPath + ".d6-v1.store";

    internal static D6DurableSaveCommitV1 Persist(ArtifactFileTarget target, byte[] lwd6)
    {
        ArgumentNullException.ThrowIfNull(target);
        ArgumentNullException.ThrowIfNull(lwd6);
        string directory = StoreDirectory(target);
        using NativeD6AtomicStoreSession store = NativeD6AtomicStoreSession.Open(
            directory, createFinalDirectoryIfMissing: true);
        D6AtomicStoreRecoveryReceiptV1 recovery = store.Recover();
        D6AtomicStoreCommitReceiptV1 commit = store.Persist(lwd6);
        return new(directory, commit, recovery);
    }

    internal static D6DurableSaveLoadV1 Load(ArtifactFileTarget target)
    {
        ArgumentNullException.ThrowIfNull(target);
        string directory = StoreDirectory(target);
        if (!Directory.Exists(directory))
            throw new FileNotFoundException("The requested D6 durable save slot does not exist.", directory);
        using NativeD6AtomicStoreSession store = NativeD6AtomicStoreSession.Open(directory);
        D6AtomicStoreRecoveryReceiptV1 recovery = store.Recover();
        D6AtomicStoreCurrentV1 current = store.CopyCurrent();
        return new(directory, current.OpaqueArtifact, current.Receipt, recovery);
    }
}

internal sealed record D6DurableSaveCommitV1(
    string StoreDirectory,
    D6AtomicStoreCommitReceiptV1 Commit,
    D6AtomicStoreRecoveryReceiptV1 Recovery);

internal sealed record D6DurableSaveLoadV1(
    string StoreDirectory,
    byte[] Artifact,
    D6AtomicStoreLoadReceiptV1 Load,
    D6AtomicStoreRecoveryReceiptV1 Recovery);
