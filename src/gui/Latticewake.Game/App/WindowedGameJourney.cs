using System.Diagnostics;
using Latticewake.Game.Accessibility;
using Latticewake.Game.Input;
using Latticewake.Game.Rendering;
using Latticewake.Game.Scene3D;
using Latticewake.Game.Windowing;
using Latticewake.Game.Capture;
using Latticewake.Game.Interop;
using Latticewake.Game.Presentation.D5;
using Latticewake.Game.Presentation.D6;

namespace Latticewake.Game.App;

/// <summary>
/// App-owned orchestration for the SDL presentation surface.  It has no
/// simulation state: physical input becomes a bounded <see cref="PlayerIntent"/>
/// and each frame is a copied native v5 Scene3D observation when available,
/// otherwise the deterministic v3 Safe RGBA fallback.
/// </summary>
internal static class WindowedGameJourney
{
    private const int NormalCadenceMilliseconds = 16;
    private const int ReducedFidelityCadenceMilliseconds = 100;

    internal static int Run(
        GameJourneyController controller,
        SdlD4WindowSurface surface,
        TimeSpan? autoCloseAfter,
        Action<string> writeLine,
        string? screenshotDirectory = null,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(controller);
        ArgumentNullException.ThrowIfNull(surface);
        ArgumentNullException.ThrowIfNull(writeLine);

        var fixedClock = new FixedSimulationClock(
            StopwatchMonotonicClock.Instance,
            controller.CopyObservedSimulationTick());
        writeLine(controller.UsesLiveEchoAiFixedTicks
            ? "Fixed 60 Hz production scheduling uses the native ABI v6 resident-Echo fixed tick for every due target. Window input is bounded and joins only its assigned canonical-tick batch; the Echo policy remains native-owned."
            : "Fixed 60 Hz scheduling uses the native ABI v4 Wait command for every due target tick. Window input is bounded and joins only its assigned canonical-tick command batch.");
        using var screenshotCapture = screenshotDirectory is null ? null : new Scene3dScreenshotCapture(screenshotDirectory);
        Action<WindowPlayerAction> actionHandler = action =>
        {
            if (action == WindowPlayerAction.CaptureScreenshot)
            {
                if (controller.IsD5PresentationActive || controller.IsD6PresentationActive)
                {
                    writeLine("Scene3D diagnostic capture is unavailable in semantic D5/D6 presentation mode; no capture was queued.");
                    return;
                }
                if (screenshotCapture is null)
                {
                    writeLine("Screenshot capture is disabled. Start the windowed journey with --screenshot-directory DIRECTORY to opt in.");
                }
                else if (!screenshotCapture.Request())
                {
                    writeLine("Screenshot capture already has one pending diagnostic request.");
                }
                else
                {
                    writeLine("Screenshot capture requested; it will bind the exact Scene3D frame SDL next actually presents.");
                }

                return;
            }

            EnqueueWindowAction(controller, fixedClock.NextTargetTick, action, writeLine);
        };
        surface.ActionRequested += actionHandler;
        var elapsed = Stopwatch.StartNew();
        bool presentedAtLeastOneFrame = false;
        var scene3dUpload = new Scene3dFrameUploadBuffer();
        var d5SemanticPresentation = new D5SemanticPresentationAdapter();
        var d5SemanticRasterizer = new D5SemanticFrameRasterizer();
        var d6SemanticPresentation = new D6SemanticPresentationAdapter();
        var d6SemanticRasterizer = new D6SemanticFrameRasterizer();
        ulong observedPresentationEpoch = controller.PresentationEpoch;
        bool scene3dUnavailableReported = false;
        bool scene3dPresentedReported = false;
        bool d5PresentationModeReported = false;

        try
        {
            while (!surface.IsClosed && !controller.QuitRequested)
            {
                if (cancellationToken.IsCancellationRequested)
                {
                    writeLine("Windowed journey cancelled before another frame was requested.");
                    break;
                }

                surface.PumpEvents();
                screenshotCapture?.ObserveCompletion(writeLine);
                if (controller.PresentationEpoch != observedPresentationEpoch)
                {
                    // A verified cold import may restore an earlier source
                    // generation. Recreate only consumer staging so its stale
                    // guard cannot treat a newly authoritative packet as old.
                    observedPresentationEpoch = controller.PresentationEpoch;
                    d6SemanticPresentation = new D6SemanticPresentationAdapter();
                    d6SemanticRasterizer = new D6SemanticFrameRasterizer();
                    d5SemanticPresentation = new D5SemanticPresentationAdapter();
                    d5SemanticRasterizer = new D5SemanticFrameRasterizer();
                    writeLine("Verified durable load reset presentation staging before the next copied native frame.");
                }
                if (controller.IsD6PresentationActive)
                {
                    surface.UpdatePresentationOptions(new(controller.Settings.HighContrast, controller.Settings.ReducedMotion, controller.Settings.ReducedFidelity));
                    try
                    {
                        D6SemanticPresentationStatus status = d6SemanticPresentation.Update(controller.CopyD6SemanticPresentation(),
                            new(controller.Settings.HighContrast, controller.Settings.ReducedMotion, controller.Settings.ReducedFidelity));
                        if (status == D6SemanticPresentationStatus.Stale) writeLine("D6 presentation retained its last complete native semantic copy.");
                        if (d6SemanticPresentation.Frame.IsActive)
                        {
                            WindowPresentResult d6Result = surface.PresentD6SemanticFrame(d6SemanticRasterizer.Rasterize(d6SemanticPresentation.Frame));
                            presentedAtLeastOneFrame |= d6Result == WindowPresentResult.Presented;
                            if (d6Result == WindowPresentResult.DeviceUnavailable) { writeLine($"D6 semantic presentation device unavailable: {surface.LastPresentationError}."); surface.RequestClose(); }
                        }
                    }
                    catch (ArenaNativeException error) when (error.Result == ArenaResult.D6NotActive)
                    { _ = d6SemanticPresentation.Update(null, D6SemanticPresentationOptions.Default); writeLine("Native D6 became inactive; no frame was invented."); surface.RequestClose(); }
                    if (autoCloseAfter is { } d6Limit && elapsed.Elapsed >= d6Limit) surface.RequestClose();
                    if (cancellationToken.WaitHandle.WaitOne(controller.Settings.ReducedFidelity ? ReducedFidelityCadenceMilliseconds : NormalCadenceMilliseconds)) break;
                    continue;
                }
                if (!IsD4D5FrameLoopActive(controller.IsD5PresentationActive, controller.IsD6PresentationActive))
                {
                    if (!d5PresentationModeReported)
                    {
                        d5PresentationModeReported = true;
                        writeLine("D5 presentation mode is active: D4 fixed-tick scheduling and D4 Scene3D/Safe-frame requests are disabled. The window now renders the copied native five-axis semantic frame; input remains available for native D5 route previews and intents.");
                    }

                    surface.UpdatePresentationOptions(new WindowPresentationOptions(
                        controller.Settings.HighContrast,
                        controller.Settings.ReducedMotion,
                        controller.Settings.ReducedFidelity));
                    try
                    {
                        D5SemanticPresentationStatus semanticStatus = d5SemanticPresentation.Update(
                            controller.CopyD5SemanticPresentation(),
                            new D5SemanticPresentationOptions(controller.Settings.HighContrast,
                                controller.Settings.ReducedMotion, controller.Settings.ReducedFidelity));
                        if (semanticStatus == D5SemanticPresentationStatus.Stale)
                        {
                            writeLine("D5 presentation retained its last complete native semantic copy; a stale copy was not shown.");
                        }
                        if (d5SemanticPresentation.Frame.IsActive)
                        {
                            D5SemanticRgbaFrame rgba = d5SemanticRasterizer.Rasterize(d5SemanticPresentation.Frame);
                            WindowPresentResult d5Result = surface.PresentD5SemanticFrame(rgba);
                            presentedAtLeastOneFrame |= d5Result == WindowPresentResult.Presented;
                            if (d5Result == WindowPresentResult.DeviceUnavailable)
                            {
                                writeLine($"D5 semantic presentation device unavailable: {surface.LastPresentationError ?? "SDL2 could not present the copied D5 semantic frame"}.");
                                surface.RequestClose();
                            }
                        }
                    }
                    catch (ArenaNativeException error) when (error.Result == ArenaResult.D5NotActive)
                    {
                        _ = d5SemanticPresentation.Update(null, D5SemanticPresentationOptions.Default);
                        writeLine("Native D5 presentation became inactive; no semantic frame was invented.");
                        surface.RequestClose();
                    }
                    if (autoCloseAfter is { } d5Limit && elapsed.Elapsed >= d5Limit)
                    {
                        writeLine($"Windowed journey auto-close reached after {d5Limit.TotalMilliseconds:0} ms.");
                        surface.RequestClose();
                    }

                    if (cancellationToken.WaitHandle.WaitOne(controller.Settings.ReducedFidelity
                            ? ReducedFidelityCadenceMilliseconds : NormalCadenceMilliseconds))
                    {
                        writeLine("Windowed D5 presentation mode cancelled while waiting for input.");
                        break;
                    }
                    continue;
                }

                fixedClock.SetPaused(controller.IsPaused);
                FixedTickSchedule schedule = fixedClock.CollectDueTicks();
                SubmitFixedTicks(controller, fixedClock, schedule, writeLine);
                if (surface.IsClosed || controller.QuitRequested)
                {
                    break;
                }

                // These settings are copied into the SDL presentation layer
                // only. They never become ABI input or simulation commands.
                surface.UpdatePresentationOptions(new WindowPresentationOptions(
                    controller.Settings.HighContrast,
                    controller.Settings.ReducedMotion,
                    controller.Settings.ReducedFidelity));

                WindowPresentResult result;
                try
                {
                    result = PresentNativeFrame(controller, surface, scene3dUpload, cancellationToken,
                        ref scene3dUnavailableReported, ref scene3dPresentedReported, writeLine);
                }
                catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
                {
                    writeLine("Windowed journey cancelled before a native presentation frame was published.");
                    break;
                }

                if (result == WindowPresentResult.DeviceUnavailable)
                {
                    writeLine($"Presentation device unavailable: {surface.LastPresentationError ?? "SDL2 could not present the native Safe frame"}. Closing without a visual fallback.");
                    surface.RequestClose();
                    SubmitFixedTicks(controller, fixedClock, FixedTickSchedule.None(fixedClock.NextTargetTick), writeLine);
                    continue;
                }

                presentedAtLeastOneFrame |= result == WindowPresentResult.Presented;
                screenshotCapture?.TryBeginFrom(surface.CopyLastPresentedScene3d(), writeLine);
                if (presentedAtLeastOneFrame && autoCloseAfter is { } limit && elapsed.Elapsed >= limit)
                {
                    writeLine($"Windowed journey auto-close reached after {limit.TotalMilliseconds:0} ms.");
                    surface.RequestClose();
                    SubmitFixedTicks(controller, fixedClock, FixedTickSchedule.None(fixedClock.NextTargetTick), writeLine);
                    continue;
                }

                int cadence = controller.Settings.ReducedFidelity
                    ? ReducedFidelityCadenceMilliseconds
                    : NormalCadenceMilliseconds;
                if (cancellationToken.WaitHandle.WaitOne(cadence))
                {
                    writeLine("Windowed journey cancelled while waiting for the next presentation cadence.");
                    break;
                }
            }
        }
        finally
        {
            surface.ActionRequested -= actionHandler;
        }

        return 0;
    }

    /// <summary>Pure loop gate used to guarantee that D5 mode cannot request D4 ticks or D4 render copies.</summary>
    internal static bool IsD4FrameLoopActive(bool d5PresentationActive) => !d5PresentationActive;
    internal static bool IsD4D5FrameLoopActive(bool d5PresentationActive, bool d6PresentationActive) => !d5PresentationActive && !d6PresentationActive;

    private static WindowPresentResult PresentNativeFrame(
        GameJourneyController controller,
        SdlD4WindowSurface surface,
        Scene3dFrameUploadBuffer scene3dUpload,
        CancellationToken cancellationToken,
        ref bool scene3dUnavailableReported,
        ref bool scene3dPresentedReported,
        Action<string> writeLine)
    {
        try
        {
            Scene3dRenderRequest request = CreateScene3dRequest(controller.Settings);
            if (controller.TryRenderScene3d(request, scene3dUpload,
                    cancellationToken, out Scene3dRenderReceipt receipt))
            {
                WindowPresentResult sceneResult = surface.PresentScene3d(scene3dUpload);
                if (sceneResult != WindowPresentResult.DeviceUnavailable)
                {
                    if (sceneResult == WindowPresentResult.Presented)
                    {
                        surface.RecordPresentedScene3dContext(request, controller.Settings);
                    }
                    if (!scene3dPresentedReported)
                    {
                        scene3dPresentedReported = true;
                        writeLine($"Presenting copied native Scene3D v5 frame at {receipt.Layout.Width}x{receipt.Layout.Height}; CPU fallback: {receipt.IsCpuFallback}.");
                    }

                    return sceneResult;
                }

                writeLine($"Scene3D SDL upload was unavailable: {surface.LastPresentationError ?? "SDL2 could not present the native Scene3D copy"}. Retaining the native v3 Safe-frame fallback.");
            }
            else if (!scene3dUnavailableReported)
            {
                scene3dUnavailableReported = true;
                writeLine("Native Scene3D v5 is unavailable; retaining the deterministic native v3 Safe-frame fallback.");
            }
        }
        catch (NotSupportedException)
        {
            if (!scene3dUnavailableReported)
            {
                scene3dUnavailableReported = true;
                writeLine("Native Scene3D v5 is unavailable; retaining the deterministic native v3 Safe-frame fallback.");
            }
        }

        return surface.Present(controller.RenderSafeFrame(D4CameraFrame.Default, cancellationToken));
    }

    /// <summary>Maps copied presentation preferences to the negotiated v5 request only.</summary>
    internal static Scene3dRenderRequest CreateScene3dRequest(PresentationSettings settings) => new(
        RequestedWidth: 1280,
        RequestedHeight: 720,
        DetailPreference: settings.ReducedFidelity ? Scene3dDetailPreference.Performance : Scene3dDetailPreference.Balanced,
        AccessibilityFlags: settings.HighContrast ? 0x0000_0001U : 0U,
        Camera: Scene3dCameraState.ComfortDefault,
        CancellationRequested: false);

    private static void SubmitFixedTicks(
        GameJourneyController controller,
        FixedSimulationClock fixedClock,
        FixedTickSchedule schedule,
        Action<string> writeLine)
    {
        for (ulong offset = 0; offset < schedule.ScheduledTickCount; offset++)
        {
            ulong targetTick = checked(schedule.FirstTargetTick + offset);
            FixedTickSubmission submission = controller.SubmitFixedTick(targetTick);
            foreach (string line in submission.Messages)
            {
                writeLine(line);
            }

            if (controller.QuitRequested)
            {
                return;
            }

            if (submission.Committed)
            {
                fixedClock.AcknowledgeCommittedTick(submission.ObservedTick);
                continue;
            }

            if (submission.ObservedTick != targetTick - 1)
            {
                fixedClock.ResynchronizeToObservedTick(submission.ObservedTick);
                writeLine($"Native fixed-clock observation changed from target {targetTick} to committed tick {submission.ObservedTick}; presentation timing debt was discarded and the next target was resynchronized from native.");
            }

            // A whole batch is atomic.  Do not submit later scheduled targets
            // after its noncommit: native still expects this target, and the
            // next presentation cycle will retry only its mandatory Wait.
            return;
        }

        if (schedule.DeferredTickCount > 0)
        {
            writeLine($"Fixed-clock catch-up is capped at {FixedSimulationClock.DefaultMaximumCatchUpTicks} native ticks per presentation cycle; {schedule.DeferredTickCount} contiguous ticks remain pending.");
        }
    }

    private static void EnqueueWindowAction(GameJourneyController controller, ulong targetTick, WindowPlayerAction action, Action<string> writeLine)
    {
        if (TryTranslatePresentationAction(action, out PlayerIntent presentationIntent))
        {
            foreach (string line in controller.Execute(presentationIntent))
            {
                writeLine(line);
            }
            return;
        }

        if (TryTranslateImmediateNativeAction(action, out PlayerIntent immediateIntent))
        {
            // Durable save/load is deliberately an explicit paused controller
            // action, never a D4 batch or a D6 traversal intent.  Route it
            // before choosing the active topology adapter so F9 can also
            // recover a selected D6 slot from a fresh predecessor session.
            foreach (string line in controller.Execute(immediateIntent))
            {
                writeLine(line);
            }
            return;
        }

        if (controller.IsD6PresentationActive)
        {
            if (TryTranslateD6Action(action, out PlayerIntent d6Intent, out string? d6Rejection))
                foreach (string line in controller.Execute(d6Intent)) writeLine(line);
            else if (action == WindowPlayerAction.Quit)
                foreach (string line in controller.Execute(PlayerIntent.Quit)) writeLine(line);
            else
                writeLine(d6Rejection ?? $"{Describe(action)} is unsupported in D6 topology presentation.");
            return;
        }

        if (controller.IsD5PresentationActive)
        {
            if (!TryTranslateD5Action(action, out PlayerIntent d5Intent, out string? d5Rejection))
            {
                writeLine(d5Rejection!);
                return;
            }
            foreach (string line in controller.Execute(d5Intent))
            {
                writeLine(line);
            }
            return;
        }

        if (!TryTranslate(action, out PlayerIntent intent, out string? rejection))
        {
            writeLine(rejection!);
            return;
        }

        if (!controller.TryEnqueueAtTargetTick(intent, targetTick, out string? error))
        {
            writeLine(error ?? "Input queue rejected the action.");
        }
    }

    /// <summary>
    /// Presentation-only actions are applied immediately and never join a
    /// canonical tick batch. Keeping this route separate makes it impossible
    /// for an accessibility toggle to advance or otherwise mutate simulation.
    /// </summary>
    internal static bool TryTranslatePresentationAction(WindowPlayerAction action, out PlayerIntent intent)
    {
        switch (action)
        {
            case WindowPlayerAction.ToggleHighContrast:
                intent = PlayerIntent.ToggleHighContrast;
                return true;
            case WindowPlayerAction.ToggleReducedMotion:
                intent = PlayerIntent.ToggleReducedMotion;
                return true;
            case WindowPlayerAction.ToggleReducedFidelity:
                intent = PlayerIntent.ToggleReducedFidelity;
                return true;
            case WindowPlayerAction.ToggleReducedDeceptionIntensity:
                intent = PlayerIntent.ToggleReducedDeceptionIntensity;
                return true;
            case WindowPlayerAction.TogglePause:
                intent = PlayerIntent.TogglePause;
                return true;
            default:
                intent = default;
                return false;
        }
    }

    /// <summary>
    /// Native boundary actions have no D4 fixed-tick semantic equivalent.
    /// They are immediate controller requests that still gate themselves on
    /// current native-owned observations before an ABI request is issued.
    /// </summary>
    internal static bool TryTranslateImmediateNativeAction(WindowPlayerAction action, out PlayerIntent intent)
    {
        switch (action)
        {
            case WindowPlayerAction.ActivateD5Campaign:
                intent = PlayerIntent.ActivateD5Campaign;
                return true;
            case WindowPlayerAction.ActivateD6Campaign:
                intent = PlayerIntent.ActivateD6Campaign;
                return true;
            case WindowPlayerAction.SaveD6Durable:
                intent = PlayerIntent.SaveD6Durable;
                return true;
            case WindowPlayerAction.LoadD6Durable:
                intent = PlayerIntent.LoadD6Durable;
                return true;
            default:
                intent = default;
                return false;
        }
    }

    /// <summary>
    /// D5 reuses familiar ordinary controls only after native activation: Left
    /// and Right select disclosed routes, Q traverses the exact next ordinary
    /// edge, P/Enter/Escape operate a copied seam preview, and W settles using
    /// the preview's native-issued arrival tick. No D4 semantic is substituted.
    /// </summary>
    internal static bool TryTranslateD5Action(WindowPlayerAction action, out PlayerIntent intent, out string? rejection)
    {
        rejection = null;
        switch (action)
        {
            case WindowPlayerAction.MoveLeft: intent = PlayerIntent.SelectFirstD5Route; return true;
            case WindowPlayerAction.MoveRight: intent = PlayerIntent.SelectSecondD5Route; return true;
            case WindowPlayerAction.AbilityQ: intent = PlayerIntent.TraverseD5RouteStep; return true;
            case WindowPlayerAction.AcquirePortalPreview: intent = PlayerIntent.AcquireD5SeamPreview; return true;
            case WindowPlayerAction.CommitPortalPreview: intent = PlayerIntent.CommitD5SeamPreview; return true;
            case WindowPlayerAction.CancelPortalPreview: intent = PlayerIntent.CancelD5SeamPreview; return true;
            case WindowPlayerAction.AbilityW: intent = PlayerIntent.SettleD5Transit; return true;
            case WindowPlayerAction.InspectD5Campaign: intent = PlayerIntent.InspectD5Campaign; return true;
            case WindowPlayerAction.ActivateD5Campaign: intent = PlayerIntent.ActivateD5Campaign; return true;
            case WindowPlayerAction.ActivateD6Campaign: intent = PlayerIntent.ActivateD6Campaign; return true;
            case WindowPlayerAction.Quit: intent = PlayerIntent.Quit; return true;
            default:
                intent = default;
                rejection = $"{Describe(action)} is unsupported in D5 presentation mode. No simulation command was sent.";
                return false;
        }
    }

    internal static bool TryTranslateD6Action(WindowPlayerAction action, out PlayerIntent intent, out string? rejection)
    {
        rejection = null;
        switch (action)
        {
            case WindowPlayerAction.MoveLeft: intent = PlayerIntent.SelectFirstD6Route; return true;
            case WindowPlayerAction.MoveRight: intent = PlayerIntent.SelectSecondD6Route; return true;
            case WindowPlayerAction.CommitPortalPreview: intent = PlayerIntent.CommitD6Transition; return true;
            case WindowPlayerAction.AbilityW: intent = PlayerIntent.SettleD6Transition; return true;
            default: intent = default; rejection = $"{Describe(action)} has no versioned D6 topology intent; no command was sent."; return false;
        }
    }

    /// <summary>
    /// Only controls with an executable, versioned v4 semantic action map to
    /// a player intent. Unsupported slots visibly reject without substitution.
    /// </summary>
    internal static bool TryTranslate(WindowPlayerAction action, out PlayerIntent intent, out string? rejection)
    {
        rejection = null;
        switch (action)
        {
            case WindowPlayerAction.MoveLeft:
                intent = PlayerIntent.MoveNegativeAxis0;
                return true;
            case WindowPlayerAction.MoveRight:
                intent = PlayerIntent.MovePositiveAxis0;
                return true;
            case WindowPlayerAction.AbilityQ:
                intent = PlayerIntent.UseSpectralStrike;
                return true;
            case WindowPlayerAction.AbilityW:
                intent = PlayerIntent.UseRoutePulse;
                return true;
            case WindowPlayerAction.ConsumableD:
                intent = PlayerIntent.UseCausalBandage;
                return true;
            case WindowPlayerAction.AcquirePortalPreview:
                intent = PlayerIntent.AcquireTransitionPreview;
                return true;
            case WindowPlayerAction.CommitPortalPreview:
                intent = PlayerIntent.CommitTransitionPreview;
                return true;
            case WindowPlayerAction.CancelPortalPreview:
                intent = PlayerIntent.CancelTransitionPreview;
                return true;
            case WindowPlayerAction.InspectD5Campaign:
                intent = PlayerIntent.InspectD5Campaign;
                return true;
            case WindowPlayerAction.Quit:
                intent = PlayerIntent.Quit;
                return true;
            case WindowPlayerAction.AbilityE:
            case WindowPlayerAction.AbilityR:
            case WindowPlayerAction.ConsumableF:
                intent = default;
                rejection = $"{Describe(action)} is unavailable: its versioned native executor/public ABI has not landed. The action was rejected locally; no simulation command was sent.";
                return false;
            case WindowPlayerAction.MoveUp:
            case WindowPlayerAction.MoveDown:
                intent = default;
                rejection = $"{Describe(action)} is unavailable in the current D4 semantic command contract. The action was rejected locally; no simulation command was sent.";
                return false;
            default:
                throw new ArgumentOutOfRangeException(nameof(action));
        }
    }

    private static string Describe(WindowPlayerAction action) => action switch
    {
        WindowPlayerAction.AbilityW => "Ability W",
        WindowPlayerAction.AbilityE => "Ability E",
        WindowPlayerAction.AbilityR => "Ability R",
        WindowPlayerAction.ConsumableD => "Consumable D",
        WindowPlayerAction.ConsumableF => "Consumable F",
        WindowPlayerAction.MoveUp => "Arrow Up movement",
        WindowPlayerAction.MoveDown => "Arrow Down movement",
        WindowPlayerAction.InspectD5Campaign => "D5 campaign inspection",
        _ => action.ToString(),
    };
}
