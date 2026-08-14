using Latticewake.Game.Interop;
using Latticewake.Game.Presentation3D;
using Latticewake.Game.Rendering;
using Latticewake.Game.Windowing;
using System.Reflection;
using System.Runtime.InteropServices;

namespace Latticewake.Game.Tests.Windowing;

/// <summary>
/// Narrow contract tests for the managed window surface.  Root integration may
/// call <see cref="Run"/> from the existing BCL test host after its native ABI
/// fixture is available.  No synthetic simulation is introduced here.
/// </summary>
public static class WindowingSurfaceContractTests
{
    public static void Run()
    {
        DefaultWindowIdentityUsesOnlyLatticewakeTerminology();
        ResizeCancelAndCloseAreDeterministic();
        InputPreservesAbilityAndConsumableBindings();
        D5InspectionRemainsOptInAndRemappable();
        GamepadCanCompleteTheReturnVowControls();
        SdlControllerEventsUseBoundedPhysicalButtonMappings();
        SdlWindowEventUnionUsesExactSdl2LayoutAndLifecyclePolicy();
        SdlFingerEventsUseViewportNormalizedBoundedGestures();
        AccessibilityBindingsRemainPresentationOnly();
        SafeFrameUploadPreservesPresentationAndCanonicalIsolation();
    }

    private static void DefaultWindowIdentityUsesOnlyLatticewakeTerminology()
    {
        string title = SdlD4WindowConfiguration.Default.Title;
        Expect(title == "Latticewake: Dimensional Survival Action-Strategy",
            "the player-visible default SDL title must use the sole Latticewake product identity");
    }

    private static void ResizeCancelAndCloseAreDeterministic()
    {
        var lifecycle = new WindowSurfaceLifecycle(1000, 600);
        Expect(lifecycle.Viewport.Destination == new D4ViewportRectangle(20, 30, 960, 540),
            "1000x600 must letterbox the fixed Safe frame at integer scale three");
        lifecycle.Resize(640, 360);
        Expect(lifecycle.Viewport.Destination == new D4ViewportRectangle(0, 0, 640, 360),
            "640x360 must present at integer scale two without cropping");
        Expect(lifecycle.RequestClose(), "the first close request must be accepted");
        Expect(!lifecycle.RequestClose(), "a second close request must be idempotently rejected");
        lifecycle.Resize(1280, 720);
        Expect(lifecycle.Viewport.Destination == new D4ViewportRectangle(0, 0, 640, 360),
            "a closed surface must not resurrect or resize itself");

        var bindings = new WindowInputBindings();
        Expect(bindings.TryMap(WindowKey.Escape, out WindowPlayerAction cancellation) &&
               cancellation == WindowPlayerAction.CancelPortalPreview,
            "Escape must remain a non-committing portal-preview cancellation control");
    }

    private static void InputPreservesAbilityAndConsumableBindings()
    {
        var bindings = new WindowInputBindings();
        Expect(bindings.TryMap(WindowKey.Q, out WindowPlayerAction q) && q == WindowPlayerAction.AbilityQ,
            "Q must remain the first ability binding");
        Expect(bindings.TryMap(WindowKey.W, out WindowPlayerAction w) && w == WindowPlayerAction.AbilityW,
            "W must remain the second ability binding");
        Expect(bindings.TryMap(WindowKey.E, out WindowPlayerAction e) && e == WindowPlayerAction.AbilityE,
            "E must remain the third ability binding");
        Expect(bindings.TryMap(WindowKey.R, out WindowPlayerAction r) && r == WindowPlayerAction.AbilityR,
            "R must remain the fourth ability binding");
        Expect(bindings.TryMap(WindowKey.D, out WindowPlayerAction d) && d == WindowPlayerAction.ConsumableD,
            "D must remain the first consumable binding");
        Expect(bindings.TryMap(WindowKey.F, out WindowPlayerAction f) && f == WindowPlayerAction.ConsumableF,
            "F must remain the second consumable binding");
        Expect(!bindings.TryRebind(WindowKey.X, WindowPlayerAction.AbilityQ),
            "the guaranteed quit control cannot be rebound to gameplay");
    }

    private static void D5InspectionRemainsOptInAndRemappable()
    {
        var bindings = new WindowInputBindings();
        Expect(bindings.TryMap(WindowKey.UpArrow, out WindowPlayerAction defaultUp) &&
               defaultUp == WindowPlayerAction.MoveUp,
            "the D4 default Up-arrow behavior must not be silently repurposed for D5");
        Expect(bindings.TryRebind(WindowKey.UpArrow, WindowPlayerAction.InspectD5Campaign) &&
               bindings.TryMap(WindowKey.UpArrow, out WindowPlayerAction inspection) &&
               inspection == WindowPlayerAction.InspectD5Campaign,
            "D5 campaign disclosure must be available as an opt-in remappable action, not an arbitrary x5 movement command");
    }

    private static void AccessibilityBindingsRemainPresentationOnly()
    {
        var bindings = new WindowInputBindings();
        Expect(bindings.TryMap(WindowKey.H, out WindowPlayerAction highContrast) &&
               highContrast == WindowPlayerAction.ToggleHighContrast,
            "H must default to the high-contrast presentation toggle");
        Expect(bindings.TryMap(WindowKey.M, out WindowPlayerAction reducedMotion) &&
               reducedMotion == WindowPlayerAction.ToggleReducedMotion,
            "M must default to the reduced-motion presentation toggle");
        Expect(bindings.TryMap(WindowKey.G, out WindowPlayerAction reducedFidelity) &&
               reducedFidelity == WindowPlayerAction.ToggleReducedFidelity,
            "G must default to the reduced-fidelity presentation toggle");
        Expect(bindings.TryMap(WindowKey.I, out WindowPlayerAction reducedDeception) &&
               reducedDeception == WindowPlayerAction.ToggleReducedDeceptionIntensity,
            "I must default to the reduced-deception presentation toggle");

        Expect(bindings.TryMapSdlKeySymbol('h', out WindowPlayerAction sdlHighContrast) &&
               sdlHighContrast == WindowPlayerAction.ToggleHighContrast,
            "the SDL H key symbol must translate at the window boundary");
        Expect(bindings.TryMapSdlKeySymbol('m', out WindowPlayerAction sdlReducedMotion) &&
               sdlReducedMotion == WindowPlayerAction.ToggleReducedMotion,
            "the SDL M key symbol must translate at the window boundary");
        Expect(bindings.TryMapSdlKeySymbol('g', out WindowPlayerAction sdlReducedFidelity) &&
               sdlReducedFidelity == WindowPlayerAction.ToggleReducedFidelity,
            "the SDL G key symbol must translate at the window boundary");
        Expect(bindings.TryMapSdlKeySymbol('i', out WindowPlayerAction sdlReducedDeception) &&
            sdlReducedDeception == WindowPlayerAction.ToggleReducedDeceptionIntensity,
            "the SDL I key symbol must translate at the window boundary");
        Expect(bindings.TryMapSdlKeySymbol('v', out WindowPlayerAction sdlActivateD6) &&
            sdlActivateD6 == WindowPlayerAction.ActivateD6Campaign,
            "the SDL V key symbol must translate to the explicit D6 activation action");
        Expect(bindings.TryMapSdlKeySymbol((int)WindowKey.F4, out WindowPlayerAction sdlPause) &&
               sdlPause == WindowPlayerAction.TogglePause,
            "the SDL F4 key symbol must expose the explicit paused-operation gate");
        Expect(bindings.TryMapSdlKeySymbol((int)WindowKey.F5, out WindowPlayerAction sdlSave) &&
               sdlSave == WindowPlayerAction.SaveD6Durable,
            "the SDL F5 key symbol must expose the explicit native D6 durable-save action");
        Expect(bindings.TryMapSdlKeySymbol((int)WindowKey.F9, out WindowPlayerAction sdlLoad) &&
               sdlLoad == WindowPlayerAction.LoadD6Durable,
            "the SDL F9 key symbol must expose the explicit native D6 durable-load action");
        Expect(!bindings.TryMapSdlKeySymbol(int.MaxValue, out _),
            "an unknown SDL key symbol must remain inert");

        // WindowInputBindings has no native-session reference and only returns
        // the semantic presentation action. This contract deliberately keeps
        // accessibility controls out of the canonical command path.
        Expect(!bindings.TryMap(WindowKey.H, out WindowPlayerAction mappedGameplay) ||
               mappedGameplay is WindowPlayerAction.ToggleHighContrast or WindowPlayerAction.ToggleReducedMotion or WindowPlayerAction.ToggleReducedFidelity or WindowPlayerAction.ToggleReducedDeceptionIntensity,
            "accessibility keys must not alias a gameplay command");
    }

    private static void GamepadCanCompleteTheReturnVowControls()
    {
        var bindings = new WindowInputBindings();
        Expect(bindings.TryMap(WindowGamepadButton.LeftShoulder, out WindowPlayerAction left) &&
               left == WindowPlayerAction.MoveLeft,
            "the default gamepad must expose the negative-axis Return Vow movement");
        Expect(bindings.TryMap(WindowGamepadButton.RightShoulder, out WindowPlayerAction right) &&
               right == WindowPlayerAction.MoveRight,
            "the default gamepad must expose positive-axis movement");
        Expect(bindings.TryMap(WindowGamepadButton.Start, out WindowPlayerAction preview) &&
               preview == WindowPlayerAction.AcquirePortalPreview,
            "the default gamepad must acquire a portal preview");
        Expect(bindings.TryMap(WindowGamepadButton.North, out WindowPlayerAction commit) &&
               commit == WindowPlayerAction.CommitPortalPreview,
            "the default gamepad must commit the acquired portal preview");
    }

    /// <summary>
    /// Exercises the pure SDL event boundary only. These synthetic records are
    /// E1 layout/mapping evidence, not a claim that a physical device reached
    /// the player journey; device validation requires a connected controller.
    /// </summary>
    private static void SdlControllerEventsUseBoundedPhysicalButtonMappings()
    {
        MethodInfo button = RequireMember(typeof(SdlD4WindowSurface).GetMethod("TryTranslateSdlControllerButtonEvent",
            BindingFlags.Static | BindingFlags.NonPublic), "SdlD4WindowSurface.TryTranslateSdlControllerButtonEvent");
        MethodInfo lifecycle = RequireMember(typeof(SdlD4WindowSurface).GetMethod("TryTranslateSdlControllerDeviceEvent",
            BindingFlags.Static | BindingFlags.NonPublic), "SdlD4WindowSurface.TryTranslateSdlControllerDeviceEvent");

        AssertControllerButton(button, rawButton: 0, WindowGamepadButton.South, "SDL controller A");
        AssertControllerButton(button, rawButton: 1, WindowGamepadButton.East, "SDL controller B");
        AssertControllerButton(button, rawButton: 2, WindowGamepadButton.West, "SDL controller X");
        AssertControllerButton(button, rawButton: 3, WindowGamepadButton.North, "SDL controller Y");
        AssertControllerButton(button, rawButton: 4, WindowGamepadButton.Back, "SDL controller Back");
        AssertControllerButton(button, rawButton: 6, WindowGamepadButton.Start, "SDL controller Start");
        AssertControllerButton(button, rawButton: 9, WindowGamepadButton.LeftShoulder, "SDL controller left shoulder");
        AssertControllerButton(button, rawButton: 10, WindowGamepadButton.RightShoulder, "SDL controller right shoulder");

        object?[] released = { true, 0x652U, 12, (byte)0, (byte)0, null };
        Expect(!(bool)button.Invoke(null, released)!,
            "SDL controller button-up events must remain inert at the semantic action boundary");
        object?[] unknown = { true, 0x651U, 12, byte.MaxValue, (byte)1, null };
        Expect(!(bool)button.Invoke(null, unknown)!,
            "unknown SDL controller buttons must remain inert rather than selecting a substitute action");
        object?[] unopened = { true, 0x651U, -1, (byte)0, (byte)1, null };
        Expect(!(bool)button.Invoke(null, unopened)!,
            "invalid SDL controller instance ids must reject before semantic translation");
        object?[] removedHandle = { false, 0x651U, 12, (byte)0, (byte)1, null };
        Expect(!(bool)button.Invoke(null, removedHandle)!,
            "a controller button event after its handle is removed must remain inert");

        object?[] added = { 0x653U, 4, null };
        Expect((bool)lifecycle.Invoke(null, added)! && added[2] is true,
            "SDL controller-added events must be recognized only as an open-handle lifecycle request");
        object?[] removed = { 0x654U, 12, null };
        Expect((bool)lifecycle.Invoke(null, removed)! && removed[2] is false,
            "SDL controller-removed events must be recognized only as a close-handle lifecycle request");
        object?[] malformedRemoval = { 0x654U, -1, null };
        Expect(!(bool)lifecycle.Invoke(null, malformedRemoval)!,
            "an invalid controller-removal id must fail closed without a close or player action");
    }

    private static void AssertControllerButton(MethodInfo button, byte rawButton, WindowGamepadButton expected, string name)
    {
        object?[] arguments = { true, 0x651U, 12, rawButton, (byte)1, null };
        Expect((bool)button.Invoke(null, arguments)!, $"{name} must use the real SDL controller-button-down layout");
        Expect(arguments[5] is WindowGamepadButton actual && actual == expected,
            $"{name} must preserve its bounded semantic gamepad action");
    }

    /// <summary>
    /// Exercises the SDL_Event union shape used by the managed window pump.
    /// This is ABI/source-local evidence only: it does not substitute for a
    /// Linux touchscreen, a non-Linux backend, or device journey evidence.
    /// </summary>
    private static void SdlWindowEventUnionUsesExactSdl2LayoutAndLifecyclePolicy()
    {
        Type sdlNative = RequireMember(typeof(SdlD4WindowSurface).GetNestedType("SdlNative",
            BindingFlags.NonPublic), "SdlD4WindowSurface.SdlNative");
        Type sdlEvent = RequireMember(sdlNative.GetNestedType("Event", BindingFlags.NonPublic),
            "SdlD4WindowSurface.SdlNative.Event");
        Expect(Marshal.SizeOf(sdlEvent) == 56,
            "the managed SDL_Event union must retain SDL2's 56-byte ABI size");
        AssertFieldOffset(sdlEvent, "Type", 0);
        AssertFieldOffset(sdlEvent, "WindowId", 8);
        AssertFieldOffset(sdlEvent, "WindowEventId", 12);
        AssertFieldOffset(sdlEvent, "Data1", 16);
        AssertFieldOffset(sdlEvent, "Data2", 20);
        AssertFieldOffset(sdlEvent, "TouchId", 8);
        AssertFieldOffset(sdlEvent, "FingerId", 16);
        AssertFieldOffset(sdlEvent, "TouchX", 24);
        AssertFieldOffset(sdlEvent, "TouchY", 28);
        AssertFieldOffset(sdlEvent, "TouchWindowId", 44);

        object nativeResize = Activator.CreateInstance(sdlEvent)!;
        SetEventField(sdlEvent, nativeResize, "Type", 0x200U);
        SetEventField(sdlEvent, nativeResize, "WindowId", 41U);
        SetEventField(sdlEvent, nativeResize, "WindowEventId", (byte)5);
        SetEventField(sdlEvent, nativeResize, "Data1", 1600);
        SetEventField(sdlEvent, nativeResize, "Data2", 900);
        Expect((uint)GetEventField(sdlEvent, nativeResize, "Type")! == 0x200U &&
               (uint)GetEventField(sdlEvent, nativeResize, "WindowId")! == 41U &&
               (byte)GetEventField(sdlEvent, nativeResize, "WindowEventId")! == 5 &&
               (int)GetEventField(sdlEvent, nativeResize, "Data1")! == 1600 &&
               (int)GetEventField(sdlEvent, nativeResize, "Data2")! == 900,
            "a shaped SDL window-resize union must preserve window id, subtype, and both dimensions at their SDL2 offsets");

        MethodInfo ownsWindow = RequireMember(typeof(SdlD4WindowSurface).GetMethod("IsSdlWindowEventForSurface",
            BindingFlags.Static | BindingFlags.NonPublic), "SdlD4WindowSurface.IsSdlWindowEventForSurface");
        Expect((bool)ownsWindow.Invoke(null, new object?[] { 41U, 41U })! &&
               !(bool)ownsWindow.Invoke(null, new object?[] { 41U, 42U })! &&
               !(bool)ownsWindow.Invoke(null, new object?[] { 0U, 0U })!,
            "window and keyboard paths must accept only the exact owning SDL window id");

        MethodInfo lifecycle = RequireMember(typeof(SdlD4WindowSurface).GetMethod("ShouldCancelTouchesForSdlWindowEvent",
            BindingFlags.Static | BindingFlags.NonPublic), "SdlD4WindowSurface.ShouldCancelTouchesForSdlWindowEvent");
        foreach (byte eventId in new byte[] { 2, 5, 6, 7, 13 })
        {
            Expect((bool)lifecycle.Invoke(null, new object?[] { eventId })!,
                "hidden, resized, size-changed, minimized, and focus-lost events must cancel pending touch tracks");
        }
        Expect(!(bool)lifecycle.Invoke(null, new object?[] { (byte)12 })!,
            "focus-gained must not discard a touch track by itself");
        MethodInfo background = RequireMember(typeof(SdlD4WindowSurface).GetMethod("IsSdlApplicationBackgroundEvent",
            BindingFlags.Static | BindingFlags.NonPublic), "SdlD4WindowSurface.IsSdlApplicationBackgroundEvent");
        Expect((bool)background.Invoke(null, new object?[] { 0x103U })! &&
               (bool)background.Invoke(null, new object?[] { 0x104U })! &&
               !(bool)background.Invoke(null, new object?[] { 0x105U })!,
            "SDL app-background lifecycle events must cancel local fingers while foreground transitions remain inert");
    }

    /// <summary>
    /// This is source-local SDL ABI and gesture-recognition evidence. It feeds
    /// exactly-shaped SDL2 touch fields through the same decoder used by the
    /// window pump, then the bounded presentation recognizer. It is not a
    /// physical touchscreen/device journey claim.
    /// </summary>
    private static void SdlFingerEventsUseViewportNormalizedBoundedGestures()
    {
        MethodInfo decoder = RequireMember(typeof(SdlD4WindowSurface).GetMethod("TryTranslateSdlFingerEvent",
            BindingFlags.Static | BindingFlags.NonPublic), "SdlD4WindowSurface.TryTranslateSdlFingerEvent");
        object?[] validDown = { 0x700U, 41U, 41U, 12L, 88L, 0.70F, 0.50F, null };
        Expect((bool)decoder.Invoke(null, validDown)!,
            "SDL finger-down events must accept only the owning SDL window and finite normalized coordinates");
        Expect(validDown[7] is WindowTouchSample down && down.TouchId == 12 && down.FingerId == 88,
            "SDL touch and finger identities must survive the platform boundary unchanged");
        object?[] foreignWindow = { 0x700U, 41U, 42U, 12L, 88L, 0.70F, 0.50F, null };
        Expect(!(bool)decoder.Invoke(null, foreignWindow)!,
            "a finger event from another SDL window must remain inert");
        object?[] malformedCoordinate = { 0x702U, 41U, 41U, 12L, 88L, float.NaN, 0.50F, null };
        Expect(!(bool)decoder.Invoke(null, malformedCoordinate)!,
            "non-finite SDL finger coordinates must fail before gesture state can change");
        object?[] unrelatedEvent = { 0x300U, 41U, 41U, 12L, 88L, 0.70F, 0.50F, null };
        Expect(!(bool)decoder.Invoke(null, unrelatedEvent)!,
            "a non-finger SDL event must never be reinterpreted as touch input");

        D4ViewportLayout viewport = D4ViewportLayout.Calculate(1000, 600);
        Expect(viewport.Destination == new D4ViewportRectangle(20, 30, 960, 540),
            "the touch test viewport must exercise letterbox normalization");
        var recognizer = new WindowTouchGestureRecognizer();
        Expect(recognizer.TryBegin(new WindowTouchSample(12, 88, 0.70F, 0.50F), viewport),
            "a first physical finger inside the active viewport must start one bounded track");
        Expect(recognizer.TryUpdate(new WindowTouchSample(12, 88, 0.52F, 0.50F), viewport),
            "motion from the same stable touch/finger identity must update only that track");
        Expect(recognizer.TryComplete(new WindowTouchSample(12, 88, 0.40F, 0.50F), viewport,
                out WindowTouchGesture left) && left == WindowTouchGesture.SwipeLeft,
            "a viewport-normalized horizontal finger displacement must preserve the left movement gesture");
        Expect(recognizer.ActiveTouchCount == 0,
            "a completed finger must release its bounded recognizer slot exactly once");

        Expect(!recognizer.TryBegin(new WindowTouchSample(1, 1, 0.01F, 0.50F), viewport),
            "letterbox space outside the active content viewport must not begin a touch action");
        Expect(recognizer.TryBegin(new WindowTouchSample(2, 2, 0.25F, 0.50F), viewport),
            "a left content-region tap must begin normally");
        Expect(recognizer.TryComplete(new WindowTouchSample(2, 2, 0.25F, 0.50F), viewport,
                out WindowTouchGesture primary) && primary == WindowTouchGesture.PrimaryTap,
            "a stable left content tap must map to the explicit primary tap action");
        Expect(recognizer.TryBegin(new WindowTouchSample(3, 3, 0.75F, 0.50F), viewport),
            "a right content-region tap must begin normally");
        Expect(recognizer.TryComplete(new WindowTouchSample(3, 3, 0.75F, 0.50F), viewport,
                out WindowTouchGesture secondary) && secondary == WindowTouchGesture.SecondaryTap,
            "a stable right content tap must map to the explicit secondary tap action");
        Expect(recognizer.TryBegin(new WindowTouchSample(4, 4, 0.50F, 0.50F), viewport),
            "a valid physical finger must be trackable before its lifecycle negative control");
        Expect(!recognizer.TryUpdate(new WindowTouchSample(4, 4, 1.01F, 0.50F), viewport) &&
               recognizer.ActiveTouchCount == 0,
            "an existing finger with invalid/out-of-range motion must cancel rather than stick in a bounded slot");
        Expect(!recognizer.TryBegin(new WindowTouchSample(5, 5, float.NaN, 0.50F), viewport) &&
               recognizer.ActiveTouchCount == 0,
            "a malformed new finger-down must fail closed without consuming a touch slot");

        for (int index = 0; index < 8; index++)
        {
            Expect(recognizer.TryBegin(new WindowTouchSample(100 + index, 200 + index, 0.50F, 0.50F), viewport),
                "the bounded recognizer must admit each slot below its fixed capacity");
        }
        Expect(!recognizer.TryBegin(new WindowTouchSample(999, 999, 0.50F, 0.50F), viewport) &&
               recognizer.ActiveTouchCount == 8,
            "a ninth physical finger must fail closed without displacing active touches");
        recognizer.CancelAll();
        Expect(recognizer.ActiveTouchCount == 0,
            "window lifecycle cancellation must discard all pending fingers without emitting actions");
    }

    private static T RequireMember<T>(T? member, string name) where T : class => member
        ?? throw new InvalidOperationException($"Missing required member: {name}.");

    private static void AssertFieldOffset(Type type, string fieldName, int expectedOffset)
    {
        Expect(Marshal.OffsetOf(type, fieldName).ToInt64() == expectedOffset,
            $"{type.FullName}.{fieldName} must remain at SDL2 ABI byte {expectedOffset}");
    }

    private static void SetEventField(Type type, object target, string fieldName, object value)
    {
        RequireMember(type.GetField(fieldName, BindingFlags.Instance | BindingFlags.NonPublic), fieldName).SetValue(target, value);
    }

    private static object? GetEventField(Type type, object target, string fieldName) =>
        RequireMember(type.GetField(fieldName, BindingFlags.Instance | BindingFlags.NonPublic), fieldName).GetValue(target);

    private static void SafeFrameUploadPreservesPresentationAndCanonicalIsolation()
    {
        using var session = NativeArenaSession.CreateDefaultD4();
        D4Snapshot before = session.CopySnapshot();
        D4SafeRgbaFrame frame = session.RenderD4SafeFrame(D4CameraFrame.Default);
        byte[] sourcePixels = frame.Rgba.ToArray();
        var upload = new D4SafeFrameUploadBuffer();
        upload.CopyFrom(frame, highContrast: false);
        Expect(upload.PresentedRgbaHash == frame.Receipt.RgbaHash,
            "the upload consumer must retain the native presentation hash");
        Expect(upload.Pixels.Span.SequenceEqual(sourcePixels),
            "normal display upload must preserve the exact Safe RGBA bytes");

        // Warm the JIT before measuring the fixed upload path.  CopyFrom must
        // reuse its negotiated 230,400-byte allocation across presentation frames.
        upload.CopyFrom(frame, highContrast: true);
        long allocationBefore = GC.GetAllocatedBytesForCurrentThread();
        for (int index = 0; index < 32; index++)
        {
            upload.CopyFrom(frame, highContrast: (index & 1) == 0);
        }

        Expect(GC.GetAllocatedBytesForCurrentThread() == allocationBefore,
            "steady-state Safe frame copies must not retain or allocate unbounded frame memory");
        D4Snapshot after = session.CopySnapshot();
        Expect(before.Tick == after.Tick && before.CanonicalHash == after.CanonicalHash,
            "frame upload and accessibility transforms must not mutate canonical simulation state");
    }

    private static void Expect(bool condition, string message)
    {
        if (!condition)
        {
            throw new InvalidOperationException(message);
        }
    }
}
