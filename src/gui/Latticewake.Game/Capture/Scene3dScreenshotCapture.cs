using System.Globalization;
using System.Text;

namespace Latticewake.Game.Capture;

/// <summary>
/// One-request diagnostic screenshot worker. Files are created only below an
/// explicit user-selected directory and a complete PNG/JSON pair is promoted
/// together from a same-directory staging folder. This never enters a native
/// simulation call or lock.
/// </summary>
internal sealed class Scene3dScreenshotCapture : IDisposable
{
    internal const int MaximumBundleBytes = 16 * 1024 * 1024;
    private readonly string outputDirectory;
    private readonly CancellationTokenSource stopping = new();
    private Task? pending;
    private bool awaitingPresentedFrame;
    private bool disposed;

    internal Scene3dScreenshotCapture(string outputDirectory)
    {
        this.outputDirectory = ValidateOutputDirectory(outputDirectory);
    }

    internal bool Request()
    {
        ThrowIfDisposed();
        if (awaitingPresentedFrame || pending is { IsCompleted: false })
        {
            return false;
        }

        awaitingPresentedFrame = true;
        return true;
    }

    internal bool TryBeginFrom(Scene3dPresentedFrame? frame, Action<string> writeLine)
    {
        ArgumentNullException.ThrowIfNull(writeLine);
        ThrowIfDisposed();
        if (!awaitingPresentedFrame)
        {
            return false;
        }

        awaitingPresentedFrame = false;

        if (frame is null)
        {
            writeLine("Screenshot capture requires a copied Scene3D frame that SDL actually presented; no diagnostic artifact was written.");
            return true;
        }

        // The surface supplied a detached immutable capture copy. Do not make
        // a second raw-frame clone here: raw residency remains capped at 4 MiB
        // for this diagnostic request.
        pending = Task.Run(() => WriteBundle(frame, stopping.Token), CancellationToken.None);
        ObserveCompletion(writeLine);
        return true;
    }

    internal void ObserveCompletion(Action<string> writeLine)
    {
        ArgumentNullException.ThrowIfNull(writeLine);
        if (pending is not { IsCompleted: true } completed)
        {
            return;
        }

        pending = null;
        try
        {
            completed.GetAwaiter().GetResult();
            writeLine("Private diagnostic Scene3D screenshot bundle captured; it is not player-equivalent or marketing eligible.");
        }
        catch (OperationCanceledException)
        {
            writeLine("Screenshot capture was cancelled; no diagnostic bundle was published.");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException or ArgumentException)
        {
            writeLine($"Screenshot capture failed without publishing a bundle: {error.Message}");
        }
    }

    public void Dispose()
    {
        if (disposed)
        {
            return;
        }

        disposed = true;
        stopping.Cancel();
        try
        {
            pending?.GetAwaiter().GetResult();
        }
        catch (OperationCanceledException)
        {
            // Cancellation is intentionally unpublished.
        }
        finally
        {
            stopping.Dispose();
        }
    }

    private void WriteBundle(Scene3dPresentedFrame frame, CancellationToken cancellationToken)
    {
        cancellationToken.ThrowIfCancellationRequested();
        EnsureDirectorySafe(outputDirectory);
        string name = $"scene3d-diagnostic-{frame.PresentationSerial.ToString(CultureInfo.InvariantCulture)}";
        string finalDirectory = Path.Combine(outputDirectory, name);
        string stagingDirectory = Path.Combine(outputDirectory, $".{name}.{Guid.NewGuid():N}.staging");
        EnsureAbsentRegularPath(finalDirectory, "diagnostic bundle destination");
        try
        {
            Directory.CreateDirectory(stagingDirectory);
            EnsureDirectorySafe(stagingDirectory);
            byte[] png = DeterministicRgbaPngEncoder.Encode(frame, cancellationToken);
            byte[] metadata = Encoding.UTF8.GetBytes(CreateMetadata(frame));
            if (checked(png.Length + metadata.Length) > MaximumBundleBytes)
            {
                throw new InvalidOperationException("The diagnostic PNG and metadata would exceed the 16 MiB bundle budget.");
            }

            cancellationToken.ThrowIfCancellationRequested();
            WriteNewFile(Path.Combine(stagingDirectory, "frame.png"), png, cancellationToken);
            WriteNewFile(Path.Combine(stagingDirectory, "metadata.json"), metadata, cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();
            EnsureAbsentRegularPath(finalDirectory, "diagnostic bundle destination");
            Directory.Move(stagingDirectory, finalDirectory);
        }
        finally
        {
            if (Directory.Exists(stagingDirectory))
            {
                Directory.Delete(stagingDirectory, recursive: true);
            }
        }
    }

    private static string CreateMetadata(Scene3dPresentedFrame frame) => $"{{\n" +
        "  \"schema\": \"latticewake.scene3d-diagnostic-capture.v1\",\n" +
        "  \"disposition\": \"administrative-diagnostic-private-not-marketing-eligible\",\n" +
        "  \"captureSurface\": \"native-scene3d-source-rgba-accepted-by-sdl-not-application-framebuffer-or-desktop\",\n" +
        $"  \"presentationSerial\": {frame.PresentationSerial},\n" +
        $"  \"sourceGeneration\": {frame.Receipt.SourceGeneration},\n" +
        $"  \"simulationTick\": {frame.Receipt.SimulationTick},\n" +
        $"  \"canonicalHash\": \"{frame.Receipt.CanonicalHash:x16}\",\n" +
        $"  \"projectionHash\": \"{frame.Receipt.ProjectionHash:x16}\",\n" +
        $"  \"rgbaHash\": \"{frame.Receipt.RgbaHash:x16}\",\n" +
        $"  \"width\": {frame.Receipt.Layout.Width},\n" +
        $"  \"height\": {frame.Receipt.Layout.Height},\n" +
        $"  \"rowStrideBytes\": {frame.Receipt.Layout.RowStrideBytes},\n" +
        $"  \"rgbaBytes\": {frame.Receipt.Layout.RequiredRgbaBytes},\n" +
        $"  \"request\": {{ \"width\": {frame.Request.RequestedWidth}, \"height\": {frame.Request.RequestedHeight}, \"detail\": \"{frame.Request.DetailPreference}\", \"accessibilityFlags\": {frame.Request.AccessibilityFlags}, \"presentationRevision\": {frame.Request.PresentationRevision} }},\n" +
        $"  \"settings\": {{ \"highContrast\": {frame.Settings.HighContrast.ToString().ToLowerInvariant()}, \"reducedMotion\": {frame.Settings.ReducedMotion.ToString().ToLowerInvariant()}, \"reducedFidelity\": {frame.Settings.ReducedFidelity.ToString().ToLowerInvariant()}, \"reducedDeceptionIntensity\": {frame.Settings.ReducedDeceptionIntensity.ToString().ToLowerInvariant()} }},\n" +
        $"  \"viewport\": {{ \"drawableWidth\": {frame.Viewport.DrawableWidth}, \"drawableHeight\": {frame.Viewport.DrawableHeight}, \"x\": {frame.Viewport.Destination.X}, \"y\": {frame.Viewport.Destination.Y}, \"width\": {frame.Viewport.Destination.Width}, \"height\": {frame.Viewport.Destination.Height} }}\n" +
        "}";

    private static void WriteNewFile(string path, byte[] content, CancellationToken cancellationToken)
    {
        using var stream = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None, 64 * 1024,
            FileOptions.WriteThrough);
        cancellationToken.ThrowIfCancellationRequested();
        stream.Write(content);
        cancellationToken.ThrowIfCancellationRequested();
        stream.Flush(flushToDisk: true);
    }

    internal static string ValidateOutputDirectory(string directory)
    {
        if (string.IsNullOrWhiteSpace(directory))
        {
            throw new ArgumentException("Screenshot capture requires an explicit output directory.", nameof(directory));
        }

        string fullPath = Path.GetFullPath(directory);
        EnsureDirectorySafe(fullPath);
        return fullPath;
    }

    private static void EnsureDirectorySafe(string directory)
    {
        var info = new DirectoryInfo(directory);
        if (!info.Exists)
        {
            throw new DirectoryNotFoundException("The explicit screenshot capture directory does not exist.");
        }

        info.Refresh();
        if ((info.Attributes & FileAttributes.ReparsePoint) != 0 || info.LinkTarget is not null)
        {
            throw new IOException("The screenshot capture directory must not be a symbolic link or reparse point.");
        }
    }

    private static void EnsureAbsentRegularPath(string path, string label)
    {
        var info = new FileInfo(path);
        if (info.LinkTarget is not null || (info.Exists && (info.Attributes & FileAttributes.ReparsePoint) != 0))
        {
            throw new IOException($"The {label} must not be a symbolic link or reparse point.");
        }

        if (File.Exists(path) || Directory.Exists(path))
        {
            throw new IOException($"The {label} already exists; capture will not replace an earlier artifact.");
        }
    }

    private void ThrowIfDisposed() => ObjectDisposedException.ThrowIf(disposed, this);
}
