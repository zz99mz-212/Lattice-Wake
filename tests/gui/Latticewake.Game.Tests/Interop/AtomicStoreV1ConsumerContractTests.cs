using Latticewake.Game.Interop;
using System.Runtime.Versioning;

namespace Latticewake.Game.Tests.Interop;

/// <summary>Focused native AtomicStore v1 consumer checks; root registers this shared-host test.</summary>
public static class AtomicStoreV1ConsumerContractTests
{
    public static void Run()
    {
        if (!OperatingSystem.IsLinux()) return;
        string directory = Directory.CreateTempSubdirectory("latticewake-atomic-store-").FullName;
        try
        {
            NativeCreationRejectsSymlinkPrelude(directory);
            PersistRecoverCopyAndRestoreOpaqueArtifacts(directory);
        }
        finally { Directory.Delete(directory, recursive: true); }
    }

    [SupportedOSPlatform("linux")]
    private static void NativeCreationRejectsSymlinkPrelude(string directory)
    {
        string created = Path.Combine(directory, "native-created-slot");
        using (NativeAtomicStoreSession opened = NativeAtomicStoreSession.Open(
                   created, createFinalDirectoryIfMissing: true))
        {
            Expect(Directory.Exists(created),
                "native dirfd traversal must create the private final slot directory");
        }

        string target = Path.Combine(directory, "unrelated-target");
        Directory.CreateDirectory(target);
        UnixFileMode before = File.GetUnixFileMode(target);
        string link = Path.Combine(directory, "hostile-slot");
        Directory.CreateSymbolicLink(link, target);
        try
        {
            _ = NativeAtomicStoreSession.Open(link, createFinalDirectoryIfMissing: true);
            throw new InvalidOperationException("symlinked AtomicStore slot unexpectedly opened");
        }
        catch (AtomicStoreNativeException error) when (error.Result == AtomicStoreResultV1.UnsafeEntry) { }
        Expect(File.GetUnixFileMode(target) == before,
            "native slot creation must reject a symlink without changing its target permissions");
    }

    private static void PersistRecoverCopyAndRestoreOpaqueArtifacts(string directory)
    {
        using var source = NativeArenaSession.CreateDefaultD4();
        Expect(source.SubmitFixedTick(1).Committed, "first live setup tick must commit");
        byte[] first = source.ExportResumableSave();
        using var store = NativeAtomicStoreSession.Open(directory);
        AtomicStoreRecoveryReceiptV1 recovery = store.Recover();
        Expect(recovery.WasEmpty, "empty private directory recovery must return its explicit native empty receipt");
        AtomicStoreCommitReceiptV1 committedFirst = store.Persist(first);
        AtomicStoreCurrentV1 copiedFirst = store.CopyCurrent();
        Expect(copiedFirst.OpaqueArtifact.SequenceEqual(first) && copiedFirst.Receipt.ArtifactIdentity != 0 &&
               copiedFirst.Receipt.ArtifactBytes == (ulong)first.Length,
            "native AtomicStore copy must return the exact persisted opaque LWRS bytes and native canonical identity");

        Expect(source.SubmitFixedTick(2).Committed, "second live setup tick must commit");
        byte[] second = source.ExportResumableSave();
        AtomicStoreCommitReceiptV1 committedSecond = store.Persist(second);
        Expect(committedSecond.PreviousDigest == committedFirst.NewDigest,
            "replacement receipt must retain the prior native artifact identity");
        AtomicStoreCurrentV1 copiedSecond = store.CopyCurrent();
        Expect(copiedSecond.OpaqueArtifact.SequenceEqual(second), "native current copy must replace only through opaque bytes");

        using var restored = NativeArenaSession.CreateDefaultD4();
        _ = restored.ReplaceFromResumableSave(copiedSecond.OpaqueArtifact);
        ExpectSame(source.CopySnapshot(), restored.CopySnapshot(), "native-replaced live session must equal the persisted native snapshot");
        byte[] beforeCancelled = copiedSecond.OpaqueArtifact.ToArray();
        ExpectCancelled(() => store.CopyCurrent(cancellationRequested: true));
        Expect(store.CopyCurrent().OpaqueArtifact.SequenceEqual(beforeCancelled), "cancelled current copy must not mutate durable native bytes");
        store.Dispose();
        ExpectThrows<ObjectDisposedException>(() => store.CopyCurrent(), "disposed AtomicStore handle must reject stale use");
    }

    private static void ExpectCancelled(Action action)
    {
        try { action(); throw new InvalidOperationException("cancelled AtomicStore operation unexpectedly succeeded"); }
        catch (AtomicStoreNativeException error) when (error.Result == AtomicStoreResultV1.Cancelled) { }
    }
    private static void ExpectSame(D4Snapshot expected, D4Snapshot actual, string message) { if (expected.Tick != actual.Tick || expected.CanonicalHash != actual.CanonicalHash) throw new InvalidOperationException(message); }
    private static void ExpectThrows<T>(Action action, string message) where T : Exception { try { action(); } catch (T) { return; } throw new InvalidOperationException(message); }
    private static void Expect(bool value, string message) { if (!value) throw new InvalidOperationException(message); }
}
