using Latticewake.Game.Windowing;
using System.Reflection;

namespace Latticewake.Game.Tests.Capture;

/// <summary>
/// Focused boundary checks for the opt-in F12 diagnostic route. Root must add
/// <see cref="Run"/> to the shared serial harness when integrating this lane.
/// </summary>
public static class Scene3dScreenshotCaptureContractTests
{
    public static void Run()
    {
        F12MapsOnlyToTheDiagnosticAction();
        CaptureDirectoryRequiresAnExistingNonSymlinkDirectory();
    }

    private static void F12MapsOnlyToTheDiagnosticAction()
    {
        var bindings = new WindowInputBindings();
        Expect(bindings.TryMap(WindowKey.F12, out WindowPlayerAction action) && action == WindowPlayerAction.CaptureScreenshot,
            "F12 must retain its ordinary opt-in diagnostic capture meaning.");
        Expect(!bindings.TryMapSdlKeySymbol(12345, out _),
            "unknown SDL key symbols must remain inert rather than becoming a capture request.");
    }

    private static void CaptureDirectoryRequiresAnExistingNonSymlinkDirectory()
    {
        Type capture = typeof(WindowInputBindings).Assembly.GetType("Latticewake.Game.Capture.Scene3dScreenshotCapture", throwOnError: true)!;
        MethodInfo validate = capture.GetMethod("ValidateOutputDirectory", BindingFlags.Static | BindingFlags.NonPublic)!;
        ExpectThrows<TargetInvocationException>(() => validate.Invoke(null, new object[] { "" }),
            "capture must reject an omitted output directory rather than choosing a default path.");
        ExpectThrows<TargetInvocationException>(() => validate.Invoke(null, new object[] { Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N")) }),
            "capture must reject a nonexistent directory rather than creating one.");
    }

    private static void Expect(bool condition, string message)
    {
        if (!condition)
        {
            throw new InvalidOperationException(message);
        }
    }

    private static void ExpectThrows<T>(Action action, string message) where T : Exception
    {
        try
        {
            action();
        }
        catch (T)
        {
            return;
        }

        throw new InvalidOperationException(message);
    }
}
