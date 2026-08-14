using Latticewake.Game.App;
using Latticewake.Game.Input;

namespace Latticewake.Game.Diagnostics;

/// <summary>
/// Repeatable, renderer-free D4 journey.  It exercises the same controller and
/// semantic mappings as keyboard input; it is not a mock simulation.
/// </summary>
internal static class D4SmokeJourney
{
    internal static IEnumerable<string> Run(GameJourneyController controller)
    {
        foreach (var line in controller.DescribeCurrentView())
        {
            yield return line;
        }

        // The preview/cancel pair must leave the copied canonical stamp intact.
        foreach (var line in Execute(controller, PlayerIntent.MovePositiveAxis0)) yield return line;
        var afterMove = controller.LastView ?? throw new InvalidOperationException("Native view was unavailable after movement.");
        foreach (var line in Execute(controller, PlayerIntent.AcquireTransitionPreview)) yield return line;
        foreach (var line in Execute(controller, PlayerIntent.CancelTransitionPreview)) yield return line;
        foreach (var line in controller.DescribeCurrentView()) yield return line;
        var afterCancel = controller.LastView ?? throw new InvalidOperationException("Native view was unavailable after cancellation.");
        if (afterCancel.Tick != afterMove.Tick || afterCancel.CanonicalHash != afterMove.CanonicalHash)
        {
            throw new InvalidOperationException("Cancel path did not preserve the post-move canonical observation.");
        }

        yield return "Negative control passed: preview cancellation issued no native command and did not advance the post-move state.";
        foreach (var line in Execute(controller, PlayerIntent.AcquireTransitionPreview)) yield return line;
        foreach (var line in Execute(controller, PlayerIntent.CommitTransitionPreview)) yield return line;
        foreach (var line in Execute(controller, PlayerIntent.AdvanceOneTick)) yield return line;
        foreach (var line in Execute(controller, PlayerIntent.UseSpectralStrike)) yield return line;
        yield return "D4 smoke journey complete: +x1, preview/cancel, preview/commit, arrival tick, and Q used the native ABI.";
    }

    private static IEnumerable<string> Execute(GameJourneyController controller, PlayerIntent intent)
    {
        if (!controller.TryEnqueue(intent, out var error))
        {
            throw new InvalidOperationException(error);
        }

        return controller.DrainOne();
    }
}
