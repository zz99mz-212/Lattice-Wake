using System.Globalization;

namespace Latticewake.Game.App;

/// <summary>
/// Bounded diagnostic file transport for native-owned persistence artifacts.
/// It never interprets an artifact: native export and replacement remain the
/// only serialization and validation authorities.  This is deliberately not
/// a replacement for native persistence::atomic_store, whose verified
/// recovery protocol and directory synchronization are not exposed through
/// the BCL.
/// </summary>
internal static class NativeArtifactFileJourney
{
    internal const int MaximumArtifactBytes = (8 * 1024 * 1024) + 256;
    private const int IoBufferBytes = 64 * 1024;

    internal static ArtifactFileTarget CreateTarget(string directory, string fileName)
    {
        if (string.IsNullOrWhiteSpace(directory))
        {
            throw new ArgumentException("An explicit artifact directory is required; the diagnostic never chooses a save location.", nameof(directory));
        }

        if (string.IsNullOrWhiteSpace(fileName) || fileName.Length > 128 ||
            fileName is "." or ".." || Path.IsPathRooted(fileName) ||
            fileName.Contains('/') || fileName.Contains('\\') ||
            !string.Equals(Path.GetFileName(fileName), fileName, StringComparison.Ordinal))
        {
            throw new ArgumentException("Artifact names must be a single non-rooted file name of at most 128 characters.", nameof(fileName));
        }

        string fullDirectory = Path.GetFullPath(directory);
        var directoryInfo = new DirectoryInfo(fullDirectory);
        if (!directoryInfo.Exists)
        {
            throw new DirectoryNotFoundException("The explicit artifact directory does not exist.");
        }

        RejectReparsePoint(directoryInfo, "artifact directory");
        return new ArtifactFileTarget(fullDirectory, fileName, Path.Combine(fullDirectory, fileName));
    }

    internal static ArtifactFileReceipt Write(ArtifactFileTarget target, byte[] artifact, ArtifactFileKind kind)
    {
        ArgumentNullException.ThrowIfNull(target);
        ArgumentNullException.ThrowIfNull(artifact);
        if (artifact.Length is 0 or > MaximumArtifactBytes)
        {
            throw new ArgumentOutOfRangeException(nameof(artifact),
                $"Artifacts must contain 1 through {MaximumArtifactBytes.ToString(CultureInfo.InvariantCulture)} bytes.");
        }

        EnsureTargetDirectory(target);
        RejectUnsafeExistingEntry(target.FullPath, "artifact destination");

        string? previousPath = null;
        if (File.Exists(target.FullPath))
        {
            // Preserve the last byte-exact opaque artifact before publication.
            // This is a convenience copy, not native AtomicStore recovery.
            byte[] previous = Read(target);
            previousPath = target.FullPath + ".previous";
            RejectUnsafeExistingEntry(previousPath, "artifact previous destination");
            WriteSameDirectory(target.DirectoryPath, previousPath, previous);
        }

        WriteSameDirectory(target.DirectoryPath, target.FullPath, artifact);
        return new ArtifactFileReceipt(kind, target.FullPath, artifact.Length, previousPath,
            "Diagnostic file transport wrote a same-directory temporary file and requested Flush(true) before BCL replacement. " +
            "Atomic durability, directory synchronization, link-race resistance, artifact verification, and recovery equivalence are not proven; use native persistence::atomic_store for a durable save product.");
    }

    internal static byte[] Read(ArtifactFileTarget target)
    {
        ArgumentNullException.ThrowIfNull(target);
        EnsureTargetDirectory(target);
        RejectUnsafeExistingEntry(target.FullPath, "artifact source");
        if (!File.Exists(target.FullPath))
        {
            throw new FileNotFoundException("The requested artifact file does not exist.", target.FullPath);
        }

        var info = new FileInfo(target.FullPath);
        info.Refresh();
        if (info.Length is <= 0 or > MaximumArtifactBytes)
        {
            throw new InvalidDataException($"Artifact files must contain 1 through {MaximumArtifactBytes.ToString(CultureInfo.InvariantCulture)} bytes.");
        }

        int expectedBytes = checked((int)info.Length);
        byte[] artifact = GC.AllocateUninitializedArray<byte>(expectedBytes);
        using var stream = new FileStream(target.FullPath, FileMode.Open, FileAccess.Read, FileShare.Read,
            IoBufferBytes, FileOptions.SequentialScan);
        int offset = 0;
        while (offset < artifact.Length)
        {
            int copied = stream.Read(artifact, offset, artifact.Length - offset);
            if (copied == 0)
            {
                throw new EndOfStreamException("Artifact file ended before its checked length.");
            }

            offset += copied;
        }

        if (stream.ReadByte() != -1)
        {
            throw new InvalidDataException("Artifact file grew while it was being read.");
        }

        return artifact;
    }

    private static void WriteSameDirectory(string directory, string destination, byte[] artifact)
    {
        string temporary = Path.Combine(directory, $".{Path.GetFileName(destination)}.{Guid.NewGuid():N}.tmp");
        try
        {
            using (var stream = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None,
                IoBufferBytes, FileOptions.WriteThrough))
            {
                stream.Write(artifact, 0, artifact.Length);
                stream.Flush(flushToDisk: true);
            }

            // The temporary and destination are explicitly in one directory.
            // File.Move gives no BCL contract for the full native AtomicStore
            // durability/recovery envelope, so callers receive that limitation.
            File.Move(temporary, destination, overwrite: true);
        }
        finally
        {
            if (File.Exists(temporary))
            {
                File.Delete(temporary);
            }
        }
    }

    private static void EnsureTargetDirectory(ArtifactFileTarget target)
    {
        var directory = new DirectoryInfo(target.DirectoryPath);
        if (!directory.Exists)
        {
            throw new DirectoryNotFoundException("The explicit artifact directory no longer exists.");
        }

        RejectReparsePoint(directory, "artifact directory");
    }

    private static void RejectUnsafeExistingEntry(string path, string label)
    {
        var file = new FileInfo(path);
        if (file.LinkTarget is not null)
        {
            throw new IOException($"The {label} must not be a symbolic link or reparse point.");
        }

        var directory = new DirectoryInfo(path);
        if (directory.LinkTarget is not null)
        {
            throw new IOException($"The {label} must not be a symbolic link or reparse point.");
        }

        if (Directory.Exists(path))
        {
            throw new IOException($"The {label} must be a regular file, not a directory.");
        }

        if (File.Exists(path))
        {
            RejectReparsePoint(file, label);
        }
    }

    private static void RejectReparsePoint(FileSystemInfo entry, string label)
    {
        entry.Refresh();
        if ((entry.Attributes & FileAttributes.ReparsePoint) != 0 || entry.LinkTarget is not null)
        {
            throw new IOException($"The {label} must not be a symbolic link or reparse point.");
        }
    }
}

/// <summary>One explicitly rooted artifact path; nested paths are disallowed.</summary>
internal sealed record ArtifactFileTarget(string DirectoryPath, string FileName, string FullPath);

internal enum ArtifactFileKind
{
    ResumableSave,
    Replay,
}

/// <summary>Presentation receipt for diagnostic transport, not a native save receipt.</summary>
internal sealed record ArtifactFileReceipt(
    ArtifactFileKind Kind,
    string FullPath,
    int ArtifactBytes,
    string? PreviousArtifactPath,
    string GuaranteeBoundary);
