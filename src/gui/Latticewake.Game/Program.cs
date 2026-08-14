using Latticewake.Game.App;
using Latticewake.Game.Input;
using Latticewake.Game.Interop;
using Latticewake.Game.Presentation;
using Latticewake.Game.Diagnostics;
using Latticewake.Game.Windowing;
using Latticewake.Game.Capture;
using Latticewake.Game.Interop.MixedSeven;

namespace Latticewake.Game;

internal static class Program
{
    private const string HeadlessSmokeArgument = "d4-smoke";
    private const string ContentRootVariable = "LATTICEWAKE_CONTENT_ROOT";
    private const string MixedSevenContentRootVariable = "LATTICEWAKE_MIXED_SEVEN_CONTENT_ROOT";

    private static int Main(string[] args)
    {
        var bindings = ControlBindings.CreateDefault();
        if (!TryParseArguments(args, bindings, out var headlessSmoke, out var windowed, out var autoCloseAfter,
                out string? artifactDirectory, out List<ArtifactOperation> artifactOperations,
                out string? d6SaveSlotFile, out string? screenshotDirectory, out var message))
        {
            Console.Error.WriteLine(message);
            return 2;
        }

        if (message is not null)
        {
            Console.WriteLine(message);
            return 0;
        }

        // Validate explicit diagnostic targets before opening a native session.
        // This is read-only and makes an invalid path fail without a default
        // artifact write or an unnecessary simulation startup.
        ArtifactFileTarget? d6DurableSlot = null;
        if (artifactOperations.Count > 0 || d6SaveSlotFile is not null)
        {
            try
            {
                foreach (ArtifactOperation operation in artifactOperations)
                {
                    _ = NativeArtifactFileJourney.CreateTarget(artifactDirectory!, operation.FileName);
                }
                if (d6SaveSlotFile is not null)
                {
                    d6DurableSlot = NativeArtifactFileJourney.CreateTarget(artifactDirectory!, d6SaveSlotFile);
                }
            }
            catch (Exception exception) when (exception is ArgumentException or IOException or DirectoryNotFoundException)
            {
                Console.Error.WriteLine($"Artifact diagnostic arguments rejected: {exception.Message}");
                return 2;
            }
        }

        if (screenshotDirectory is not null)
        {
            try
            {
                _ = Scene3dScreenshotCapture.ValidateOutputDirectory(screenshotDirectory);
            }
            catch (Exception exception) when (exception is ArgumentException or IOException or DirectoryNotFoundException)
            {
                Console.Error.WriteLine($"Screenshot diagnostic arguments rejected: {exception.Message}");
                return 2;
            }
        }

        try
        {
            Func<NativeArenaSession> compatibleSessionFactory = CreateNativeSession;
            using var controller = new GameJourneyController(compatibleSessionFactory(), compatibleSessionFactory, d6DurableSlot);
            if (artifactOperations.Count > 0)
            {
                RunArtifactOperations(controller, artifactDirectory!, artifactOperations);
                return 0;
            }

            var presenter = new AccessibleTextPresenter();
            if (headlessSmoke)
            {
                WriteLines(D4SmokeJourney.Run(controller));
                return 0;
            }

            if (windowed)
            {
                return RunWindowedOrConsoleFallback(controller, bindings, presenter, autoCloseAfter, screenshotDirectory);
            }

            WriteLines(presenter.DescribeControls(controller.Settings));
            WriteLines(controller.DescribeCurrentView());
            return RunInteractive(controller, bindings, presenter);
        }
        catch (DllNotFoundException exception)
        {
            Console.Error.WriteLine($"Native simulation library unavailable: {exception.Message}");
            return 3;
        }
        catch (BadImageFormatException exception)
        {
            Console.Error.WriteLine($"Native simulation ABI could not be loaded: {exception.Message}");
            return 3;
        }
        catch (Exception exception)
        {
            // Do not substitute a local universe state after an ABI failure.
            Console.Error.WriteLine($"Diagnostic journey stopped without native fallback: {exception.Message}");
            return 4;
        }
    }

    private static NativeArenaSession CreateNativeSession()
    {
        string? contentRoot = Environment.GetEnvironmentVariable(ContentRootVariable);
        string? mixedSevenContentRoot = Environment.GetEnvironmentVariable(MixedSevenContentRootVariable);
        string? conflict = ValidateContentRootSelection(contentRoot, mixedSevenContentRoot);
        if (conflict is not null)
        {
            throw new InvalidOperationException(conflict);
        }

        if (!string.IsNullOrWhiteSpace(mixedSevenContentRoot))
        {
            D4SessionConfiguration defaults = D4SessionConfiguration.Default;
            return MixedSevenProductionBootstrap.StartArenaSession(
                new MixedSevenProductionBootstrapConfiguration(
                    mixedSevenContentRoot, defaults.SessionId, defaults.MasterSeed));
        }

        if (string.IsNullOrWhiteSpace(contentRoot))
        {
            // Preserve the legacy compatibility baseline unless an installed
            // package explicitly supplies its verified cooked-content root.
            return NativeArenaSession.CreateDefaultD4();
        }

        return NativeArenaSession.CreateProductionD4(
            new D4ProductionBootstrapConfiguration(contentRoot, D4SessionConfiguration.Default));
    }

    /// <summary>
    /// Pure startup-selection guard used before any native handle is created.
    /// The two installed-content roots are mutually exclusive so a launch
    /// cannot silently choose a profile or mix generation-1 and generation-2
    /// receipts.
    /// </summary>
    private static string? ValidateContentRootSelection(string? legacyRoot, string? mixedSevenRoot)
    {
        if (!string.IsNullOrWhiteSpace(legacyRoot) && !string.IsNullOrWhiteSpace(mixedSevenRoot))
        {
            return $"{ContentRootVariable} and {MixedSevenContentRootVariable} cannot both be set; choose exactly one native content profile.";
        }

        return null;
    }

    private static int RunWindowedOrConsoleFallback(
        GameJourneyController controller,
        ControlBindings bindings,
        AccessibleTextPresenter presenter,
        TimeSpan? autoCloseAfter,
        string? screenshotDirectory)
    {
        if (SdlD4WindowSurface.TryCreate(SdlD4WindowConfiguration.Default, out SdlD4WindowSurface? surface,
                out string? error) && surface is not null)
        {
            using (surface)
            {
                WriteLines(presenter.DescribeControls(controller.Settings));
                return WindowedGameJourney.Run(controller, surface, autoCloseAfter, Console.WriteLine, screenshotDirectory);
            }
        }

        // SDL is an optional presentation consumer.  Its absence does not
        // authorize a substitute simulation, so retain the existing console
        // journey using the same native-backed controller.
        Console.Error.WriteLine($"Windowed surface unavailable: {error ?? "unknown SDL2 error"}. Falling back to the console journey.");
        WriteLines(presenter.DescribeControls(controller.Settings));
        WriteLines(controller.DescribeCurrentView());
        if (autoCloseAfter is not null)
        {
            WriteLines(controller.Execute(PlayerIntent.Quit));
            return 0;
        }

        return RunInteractive(controller, bindings, presenter);
    }

    private static int RunInteractive(
        GameJourneyController controller,
        ControlBindings bindings,
        AccessibleTextPresenter presenter)
    {
        if (Console.IsInputRedirected)
        {
            Console.Error.WriteLine("Interactive mode requires a keyboard terminal; use --headless d4-smoke for a scripted journey.");
            return 2;
        }

        while (!controller.QuitRequested)
        {
            var key = Console.ReadKey(intercept: true);
            if (!bindings.TryMap(key, out var intent))
            {
                Console.WriteLine(presenter.DescribeError($"Unbound key {key.Key}. X remains the default quit control."));
                continue;
            }

            if (!controller.TryEnqueue(intent, out var error))
            {
                Console.WriteLine(presenter.DescribeError(error ?? "Input queue rejected the action."));
                continue;
            }

            WriteLines(controller.DrainOne());
        }

        return 0;
    }

    private static void WriteLines(IEnumerable<string> lines)
    {
        foreach (var line in lines)
        {
            Console.WriteLine(line);
        }
    }

    private static void RunArtifactOperations(
        GameJourneyController controller,
        string artifactDirectory,
        IEnumerable<ArtifactOperation> operations)
    {
        foreach (ArtifactOperation operation in operations)
        {
            ArtifactFileTarget target = NativeArtifactFileJourney.CreateTarget(artifactDirectory, operation.FileName);
            switch (operation.Kind)
            {
                case ArtifactOperationKind.ExportResumable:
                    WriteLines(controller.ExportResumableArtifact(target));
                    break;
                case ArtifactOperationKind.LoadResumable:
                    WriteLines(controller.LoadResumableArtifact(target));
                    break;
                case ArtifactOperationKind.ExportReplay:
                    WriteLines(controller.ExportReplayArtifact(target));
                    break;
                default:
                    throw new ArgumentOutOfRangeException(nameof(operation));
            }
        }
    }

    private static bool TryParseArguments(
        IReadOnlyList<string> args,
        ControlBindings bindings,
        out bool headlessSmoke,
        out bool windowed,
        out TimeSpan? autoCloseAfter,
        out string? artifactDirectory,
        out List<ArtifactOperation> artifactOperations,
        out string? d6SaveSlotFile,
        out string? screenshotDirectory,
        out string? message)
    {
        headlessSmoke = false;
        windowed = false;
        autoCloseAfter = null;
        artifactDirectory = null;
        artifactOperations = new List<ArtifactOperation>();
        d6SaveSlotFile = null;
        screenshotDirectory = null;
        message = null;
        for (var index = 0; index < args.Count; index++)
        {
            var argument = args[index];
            if (argument is "--help" or "-h")
            {
                message = "Usage: Latticewake.Game [--headless d4-smoke] [--windowed [--auto-close milliseconds] [--screenshot-directory DIRECTORY] [--artifact-directory DIRECTORY --d6-save-slot FILE]] [--bind ConsoleKey=PlayerIntent] [--artifact-directory DIRECTORY (--export-resumable FILE | --load-resumable FILE | --export-replay FILE)...]. In a D6 window, F4 pauses, F5 saves, and F9 loads the explicit native durable slot. F12 capture is private diagnostic-only and writes no default files.";
                return true;
            }

            if (argument == "--headless")
            {
                if (index + 1 >= args.Count || args[++index] != HeadlessSmokeArgument)
                {
                    message = "Only --headless d4-smoke is supported.";
                    return false;
                }

                headlessSmoke = true;
                continue;
            }

            if (argument == "--windowed")
            {
                windowed = true;
                continue;
            }

            if (argument == "--auto-close")
            {
                if (index + 1 >= args.Count ||
                    !int.TryParse(args[++index], out int milliseconds) || milliseconds is < 1 or > 30_000)
                {
                    message = "--auto-close requires a bounded millisecond value in [1, 30000].";
                    return false;
                }

                autoCloseAfter = TimeSpan.FromMilliseconds(milliseconds);
                continue;
            }

            if (argument == "--screenshot-directory")
            {
                if (screenshotDirectory is not null || index + 1 >= args.Count || string.IsNullOrWhiteSpace(args[++index]))
                {
                    message = "--screenshot-directory requires one explicit existing directory and may be specified once.";
                    return false;
                }

                screenshotDirectory = args[index];
                continue;
            }

            if (argument == "--bind")
            {
                if (index + 1 >= args.Count)
                {
                    message = "--bind requires Key=PlayerIntent.";
                    return false;
                }

                index++;
                if (!bindings.TryApplyOverride(args[index], out var bindingError))
                {
                    message = bindingError;
                    return false;
                }

                continue;
            }

            if (argument == "--artifact-directory")
            {
                if (artifactDirectory is not null || index + 1 >= args.Count || string.IsNullOrWhiteSpace(args[++index]))
                {
                    message = "--artifact-directory requires one explicit directory and may be specified once.";
                    return false;
                }

                artifactDirectory = args[index];
                continue;
            }

            if (argument is "--export-resumable" or "--load-resumable" or "--export-replay")
            {
                if (index + 1 >= args.Count || string.IsNullOrWhiteSpace(args[++index]))
                {
                    message = $"{argument} requires one artifact file name beneath --artifact-directory.";
                    return false;
                }

                ArtifactOperationKind kind = argument switch
                {
                    "--export-resumable" => ArtifactOperationKind.ExportResumable,
                    "--load-resumable" => ArtifactOperationKind.LoadResumable,
                    "--export-replay" => ArtifactOperationKind.ExportReplay,
                    _ => throw new InvalidOperationException("Unreachable artifact operation."),
                };
                artifactOperations.Add(new ArtifactOperation(kind, args[index]));
                continue;
            }

            if (argument == "--d6-save-slot")
            {
                if (d6SaveSlotFile is not null || index + 1 >= args.Count || string.IsNullOrWhiteSpace(args[++index]))
                {
                    message = "--d6-save-slot requires one file name beneath --artifact-directory and may be specified once.";
                    return false;
                }

                d6SaveSlotFile = args[index];
                continue;
            }

            message = $"Unknown argument: {argument}";
            return false;
        }

        if (headlessSmoke && windowed)
        {
            message = "--headless d4-smoke and --windowed cannot be combined.";
            return false;
        }

        if (autoCloseAfter is not null && !windowed)
        {
            message = "--auto-close requires --windowed.";
            return false;
        }

        if (screenshotDirectory is not null && !windowed)
        {
            message = "--screenshot-directory requires --windowed.";
            return false;
        }

        if (artifactOperations.Count > 0 && artifactDirectory is null)
        {
            message = "Artifact export/load requires --artifact-directory; this diagnostic has no default save location.";
            return false;
        }

        if (d6SaveSlotFile is not null && artifactDirectory is null)
        {
            message = "--d6-save-slot requires --artifact-directory; the game never chooses a default durable location.";
            return false;
        }

        if (d6SaveSlotFile is not null && !windowed)
        {
            message = "--d6-save-slot is consumed only by the ordinary window journey's F4/F5/F9 paused controls.";
            return false;
        }

        if (artifactOperations.Count > 0 && (headlessSmoke || windowed))
        {
            message = "Artifact operations are an explicit standalone diagnostic journey and cannot be combined with --headless d4-smoke or --windowed.";
            return false;
        }

        return true;
    }

    private enum ArtifactOperationKind
    {
        ExportResumable,
        LoadResumable,
        ExportReplay,
    }

    private sealed record ArtifactOperation(ArtifactOperationKind Kind, string FileName);
}
