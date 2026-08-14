using System.Runtime.InteropServices;
using Latticewake.Game.Presentation3D;
using Latticewake.Game.Rendering;
using Latticewake.Game.Scene3D;
using Latticewake.Game.Capture;
using Latticewake.Game.Accessibility;
using Latticewake.Game.Presentation.D5;
using Latticewake.Game.Presentation.D6;

namespace Latticewake.Game.Windowing;

/// <summary>Presentation choices applied after a Safe RGBA frame is copied.</summary>
public readonly record struct WindowPresentationOptions(bool HighContrast, bool ReducedMotion, bool ReducedFidelity)
{
    public static WindowPresentationOptions Default => new(HighContrast: false, ReducedMotion: false, ReducedFidelity: false);
}

/// <summary>Bounded surface configuration; the native simulation owns no part of it.</summary>
public sealed record SdlD4WindowConfiguration(string Title, int InitialWidth, int InitialHeight)
{
    public static SdlD4WindowConfiguration Default { get; } = new("Latticewake: Dimensional Survival Action-Strategy", 1280, 720);

    internal void Validate()
    {
        if (string.IsNullOrWhiteSpace(Title) || Title.Length > 128)
        {
            throw new ArgumentOutOfRangeException(nameof(Title), "The window title must be present and bounded.");
        }

        if (InitialWidth is < 64 or > 8192 || InitialHeight is < 64 or > 8192)
        {
            throw new ArgumentOutOfRangeException(nameof(InitialWidth), "Initial surface dimensions must be within [64, 8192].");
        }
    }
}

public enum SdlRendererKind
{
    Accelerated,
    SoftwareFallback,
}

public enum WindowPresentResult
{
    Presented,
    HeldForReducedMotion,
    SkippedBecauseClosed,
    DeviceUnavailable,
}

/// <summary>
/// SDL2-backed, resizable OS window for the native v3 Safe RGBA presentation
/// contract.  It has no interop/session reference: frame copies and input
/// callbacks are its complete boundary, ensuring it cannot mutate canonical
/// universe state or invent a second universe representation.
/// </summary>
public sealed class SdlD4WindowSurface : IDisposable
{
    private const int MaximumEventsPerPump = 64;
    private readonly D4SafeFrameUploadBuffer uploadBuffer = new();
    private readonly WindowInputBindings inputBindings = new();
    private readonly WindowTouchGestureRecognizer touchGestures = new();
    private readonly SdlD4WindowConfiguration configuration;
    private IntPtr window;
    private IntPtr renderer;
    private IntPtr texture;
    private readonly uint windowId;
    private readonly Dictionary<int, IntPtr> controllers = new();
    private readonly WindowSurfaceLifecycle lifecycle;
    private bool disposed;
    private bool videoLeaseHeld;
    private bool controllerLeaseHeld;
    private bool hasPresentedSource;
    private bool holdNextReducedMotionFrame;
    private ulong lastPresentedSourceGeneration;
    private ulong lastPresentedRgbaHash;
    private uint textureWidth = D4SafeRenderContract.Width;
    private uint textureHeight = D4SafeRenderContract.Height;
    private Scene3dPresentedFrame? lastPresentedScene3d;
    private ulong presentationSerial;

    private SdlD4WindowSurface(SdlD4WindowConfiguration configuration, IntPtr window, uint windowId, IntPtr renderer,
        IntPtr texture, SdlRendererKind rendererKind)
    {
        this.configuration = configuration;
        this.window = window;
        this.windowId = windowId;
        this.renderer = renderer;
        this.texture = texture;
        RendererKind = rendererKind;
        lifecycle = new WindowSurfaceLifecycle(configuration.InitialWidth, configuration.InitialHeight);
    }

    /// <summary>Reported semantic input. Subscribers must route through the real journey command boundary.</summary>
    public event Action<WindowPlayerAction>? ActionRequested;

    public SdlRendererKind RendererKind { get; private set; }

    public WindowInputBindings InputBindings => inputBindings;

    public WindowPresentationOptions PresentationOptions { get; private set; } = WindowPresentationOptions.Default;

    public D4ViewportLayout Viewport => lifecycle.Viewport;

    public bool IsClosed => lifecycle.IsClosed;

    public bool IsDeviceAvailable => renderer != IntPtr.Zero && texture != IntPtr.Zero;

    /// <summary>Last non-fatal native presentation failure; no managed rendering substitute is used.</summary>
    public string? LastPresentationError { get; private set; }

    public ulong LastPresentedRgbaHash => lastPresentedRgbaHash;

    /// <summary>
    /// Records the caller's request/settings only after SDL accepted the exact
    /// copied Scene3D pixels. A reduced-motion hold intentionally leaves this
    /// receipt unchanged, so diagnostic capture remains bound to what was shown.
    /// </summary>
    internal void RecordPresentedScene3dContext(Scene3dRenderRequest request, PresentationSettings settings)
    {
        ThrowIfDisposed();
        if (lastPresentedScene3d is null)
        {
            throw new InvalidOperationException("A Scene3D context requires a frame SDL actually presented.");
        }

        // Pixels/receipt/viewport were committed in PresentScene3d. The frame
        // is replaced as one owned object only after this context arrives.
        lastPresentedScene3d = new Scene3dPresentedFrame(lastPresentedScene3d.Receipt, request, settings,
            lastPresentedScene3d.Viewport, lastPresentedScene3d.PresentationSerial, lastPresentedScene3d.Rgba);
    }

    internal Scene3dPresentedFrame? CopyLastPresentedScene3d() => lastPresentedScene3d?.Copy();

    public static bool TryCreate(SdlD4WindowConfiguration configuration, out SdlD4WindowSurface? surface,
        out string? error)
    {
        ArgumentNullException.ThrowIfNull(configuration);
        configuration.Validate();
        surface = null;
        error = null;

        if (!SdlNative.TryAcquireVideo(out error))
        {
            return false;
        }

        if (!SdlNative.TryAcquireGameController(out error))
        {
            SdlNative.ReleaseVideo();
            return false;
        }

        IntPtr nativeWindow = IntPtr.Zero;
        IntPtr nativeRenderer = IntPtr.Zero;
        IntPtr nativeTexture = IntPtr.Zero;
        try
        {
            nativeWindow = SdlNative.CreateWindow(configuration.Title, SdlNative.WindowPositionCentered,
                SdlNative.WindowPositionCentered, configuration.InitialWidth, configuration.InitialHeight,
                SdlNative.WindowShown | SdlNative.WindowResizable | SdlNative.WindowAllowHighDpi);
            if (nativeWindow == IntPtr.Zero)
            {
                error = SdlNative.Error("SDL2 could not create a game window");
                return false;
            }

            uint nativeWindowId = SdlNative.GetWindowId(nativeWindow);
            if (nativeWindowId == 0)
            {
                error = SdlNative.Error("SDL2 could not identify the game window");
                return false;
            }

            if (!SdlNative.TryCreateRendererAndTexture(nativeWindow, D4SafeRenderContract.Width, D4SafeRenderContract.Height, out nativeRenderer, out nativeTexture,
                    out SdlRendererKind rendererKind, out error))
            {
                return false;
            }

            surface = new SdlD4WindowSurface(configuration, nativeWindow, nativeWindowId, nativeRenderer, nativeTexture, rendererKind)
            {
                videoLeaseHeld = true,
                controllerLeaseHeld = true,
            };
            surface.RefreshDrawableSize();
            surface.OpenAttachedControllers();
            nativeWindow = IntPtr.Zero;
            nativeRenderer = IntPtr.Zero;
            nativeTexture = IntPtr.Zero;
            return true;
        }
        catch (DllNotFoundException exception)
        {
            error = $"SDL2 runtime is unavailable: {exception.Message}";
            return false;
        }
        catch (EntryPointNotFoundException exception)
        {
            error = $"SDL2 runtime is incompatible: {exception.Message}";
            return false;
        }
        finally
        {
            if (nativeTexture != IntPtr.Zero)
            {
                SdlNative.DestroyTexture(nativeTexture);
            }

            if (nativeRenderer != IntPtr.Zero)
            {
                SdlNative.DestroyRenderer(nativeRenderer);
            }

            if (nativeWindow != IntPtr.Zero)
            {
                SdlNative.DestroyWindow(nativeWindow);
            }

            if (surface is null)
            {
                SdlNative.ReleaseGameController();
                SdlNative.ReleaseVideo();
            }
        }
    }

    /// <summary>
    /// Polls a bounded number of native events.  Close, resize, controller, and
    /// touch delivery are all presentation events; no event reaches native
    /// simulation from this type.
    /// </summary>
    public void PumpEvents()
    {
        ThrowIfDisposed();
        for (int count = 0; count < MaximumEventsPerPump && SdlNative.PollEvent(out SdlNative.Event nativeEvent) != 0; count++)
        {
            switch (nativeEvent.Type)
            {
                case SdlNative.QuitEvent:
                    RequestClose();
                    break;
                case SdlNative.WindowEvent when IsSdlWindowEventForSurface(windowId, nativeEvent.WindowId):
                    HandleSdlWindowEvent(nativeEvent);
                    break;
                case SdlNative.KeyDownEvent when nativeEvent.WindowId == windowId && nativeEvent.KeyRepeat == 0:
                    DispatchKeyboard(nativeEvent.KeySymbol);
                    break;
                case SdlNative.FingerDownEvent:
                case SdlNative.FingerMotionEvent:
                case SdlNative.FingerUpEvent:
                    HandleSdlFingerEvent(nativeEvent);
                    break;
                case SdlNative.ControllerDeviceAddedEvent:
                    if (TryTranslateSdlControllerDeviceEvent(nativeEvent.Type, nativeEvent.ControllerWhich, out bool addedDevice) && addedDevice)
                    {
                        OpenController(nativeEvent.ControllerWhich);
                    }
                    break;
                case SdlNative.ControllerDeviceRemovedEvent:
                    if (TryTranslateSdlControllerDeviceEvent(nativeEvent.Type, nativeEvent.ControllerWhich, out bool removedWasAdded) && !removedWasAdded)
                    {
                        CloseController(nativeEvent.ControllerWhich);
                    }
                    break;
                case SdlNative.ControllerButtonDownEvent:
                    if (controllers.ContainsKey(nativeEvent.ControllerWhich) &&
                        TryTranslateSdlControllerButtonEvent(true, nativeEvent.Type, nativeEvent.ControllerWhich,
                            nativeEvent.ControllerButton, nativeEvent.ControllerState, out WindowGamepadButton button))
                    {
                        DispatchGamepad(button);
                    }
                    break;
                case SdlNative.RenderDeviceResetEvent:
                case SdlNative.RenderTargetsResetEvent:
                    touchGestures.CancelAll();
                    TryRecreateRenderer();
                    break;
                case uint eventType when IsSdlApplicationBackgroundEvent(eventType):
                    touchGestures.CancelAll();
                    break;
            }
        }
    }

    /// <summary>Adapter entry point for a platform controller backend.</summary>
    public void DispatchGamepad(WindowGamepadButton button)
    {
        ThrowIfDisposed();
        if (inputBindings.TryMap(button, out WindowPlayerAction action))
        {
            ActionRequested?.Invoke(action);
        }
    }

    /// <summary>Adapter entry point for a platform touch backend.</summary>
    public void DispatchTouch(WindowTouchGesture gesture)
    {
        ThrowIfDisposed();
        if (WindowInputBindings.TryMap(gesture, out WindowPlayerAction action))
        {
            ActionRequested?.Invoke(action);
        }
    }

    public void UpdatePresentationOptions(WindowPresentationOptions options)
    {
        ThrowIfDisposed();
        if (PresentationOptions.ReducedMotion != options.ReducedMotion)
        {
            // Resetting at a settings edge avoids an arbitrary first-frame hold.
            holdNextReducedMotionFrame = false;
        }

        PresentationOptions = options;
    }

    /// <summary>Requests the same close path used by the operating-system close event.</summary>
    public void RequestClose()
    {
        ThrowIfDisposed();
        if (lifecycle.RequestClose())
        {
            touchGestures.CancelAll();
            ActionRequested?.Invoke(WindowPlayerAction.Quit);
        }
    }

    /// <summary>
    /// Copies and displays a negotiated Safe RGBA frame with aspect-preserving
    /// integer scaling wherever possible.  A renderer reset retries once using
    /// the SDL software fallback; it never fabricates pixels or simulation data.
    /// </summary>
    public WindowPresentResult Present(D4SafeRgbaFrame frame)
    {
        ArgumentNullException.ThrowIfNull(frame);
        ThrowIfDisposed();
        if (lifecycle.IsClosed)
        {
            return WindowPresentResult.SkippedBecauseClosed;
        }

        RefreshDrawableSize();
        if (PresentationOptions.ReducedMotion && hasPresentedSource &&
            frame.Receipt.SourceGeneration != lastPresentedSourceGeneration && holdNextReducedMotionFrame)
        {
            // This is intentionally a hold of the last real frame, never a
            // fabricated tween.  It reduces visual motion without changing the
            // simulation cadence or command stream.
            holdNextReducedMotionFrame = false;
            return WindowPresentResult.HeldForReducedMotion;
        }

        uploadBuffer.CopyFrom(frame, PresentationOptions.HighContrast);
        if (!IsDeviceAvailable && !TryRecreateRenderer())
        {
            return WindowPresentResult.DeviceUnavailable;
        }

        if (!TryEnsureTextureDimensions(D4SafeRenderContract.Width, D4SafeRenderContract.Height))
        {
            return WindowPresentResult.DeviceUnavailable;
        }

        if (!PresentUpload() && (!TryRecreateRenderer() || !PresentUpload()))
        {
            return WindowPresentResult.DeviceUnavailable;
        }

        hasPresentedSource = true;
        lastPresentedSourceGeneration = frame.Receipt.SourceGeneration;
        lastPresentedRgbaHash = uploadBuffer.PresentedRgbaHash;
        holdNextReducedMotionFrame = PresentationOptions.ReducedMotion;
        // The application framebuffer now contains the v3 fallback rather
        // than Scene3D pixels; never let F12 relabel an older Scene3D frame.
        lastPresentedScene3d = null;
        return WindowPresentResult.Presented;
    }

    /// <summary>
    /// Uploads one complete native v5 Scene3D copy.  The input is a managed
    /// copy previously published by <see cref="Scene3dFrameUploadBuffer"/>;
    /// this window validates the receipt's layout before touching SDL and
    /// never manufactures a frame from scene metadata.
    /// </summary>
    public WindowPresentResult PresentScene3d(Scene3dFrameUploadBuffer frame)
    {
        ArgumentNullException.ThrowIfNull(frame);
        ThrowIfDisposed();
        if (lifecycle.IsClosed)
        {
            return WindowPresentResult.SkippedBecauseClosed;
        }

        if (!TryGetCompleteScene3dFrame(frame, out Scene3dRenderReceipt receipt))
        {
            LastPresentationError = "The Scene3D upload copy did not match its complete native receipt.";
            return WindowPresentResult.DeviceUnavailable;
        }

        RefreshDrawableSize();
        if (PresentationOptions.ReducedMotion && hasPresentedSource &&
            receipt.SourceGeneration != lastPresentedSourceGeneration && holdNextReducedMotionFrame)
        {
            holdNextReducedMotionFrame = false;
            return WindowPresentResult.HeldForReducedMotion;
        }

        if ((!IsDeviceAvailable && !TryRecreateRenderer()) ||
            !TryEnsureTextureDimensions(receipt.Layout.Width, receipt.Layout.Height) ||
            !PresentPixels(frame.UploadPixels, checked((int)receipt.Layout.RowStrideBytes)))
        {
            return WindowPresentResult.DeviceUnavailable;
        }

        hasPresentedSource = true;
        lastPresentedSourceGeneration = receipt.SourceGeneration;
        lastPresentedRgbaHash = receipt.RgbaHash;
        holdNextReducedMotionFrame = PresentationOptions.ReducedMotion;
        lastPresentedScene3d = new Scene3dPresentedFrame(receipt,
            default, default, Viewport, checked(++presentationSerial), frame.Pixels.Span);
        return WindowPresentResult.Presented;
    }

    /// <summary>
    /// Presents one fixed-size D5 semantic raster made exclusively from the
    /// copied native D5 projection. This path neither invokes the D4 renderer
    /// nor accepts a campaign command or mutable native reference.
    /// </summary>
    public WindowPresentResult PresentD5SemanticFrame(D5SemanticRgbaFrame frame)
    {
        ArgumentNullException.ThrowIfNull(frame);
        ThrowIfDisposed();
        if (lifecycle.IsClosed)
        {
            return WindowPresentResult.SkippedBecauseClosed;
        }
        if (!frame.IsComplete || frame.Rgba.Length != D5SemanticRgbaFrame.RgbaBytes)
        {
            LastPresentationError = "The D5 semantic raster was incomplete or had an invalid fixed layout.";
            return WindowPresentResult.DeviceUnavailable;
        }

        RefreshDrawableSize();
        if (PresentationOptions.ReducedMotion && hasPresentedSource &&
            frame.SourceGeneration != lastPresentedSourceGeneration && holdNextReducedMotionFrame)
        {
            holdNextReducedMotionFrame = false;
            return WindowPresentResult.HeldForReducedMotion;
        }
        if ((!IsDeviceAvailable && !TryRecreateRenderer()) ||
            !TryEnsureTextureDimensions(D5SemanticRgbaFrame.Width, D5SemanticRgbaFrame.Height) ||
            !PresentPixels(frame.UploadPixels, D5SemanticRgbaFrame.RowStrideBytes))
        {
            return WindowPresentResult.DeviceUnavailable;
        }

        hasPresentedSource = true;
        lastPresentedSourceGeneration = frame.SourceGeneration;
        lastPresentedRgbaHash = frame.RgbaHash;
        holdNextReducedMotionFrame = PresentationOptions.ReducedMotion;
        lastPresentedScene3d = null;
        return WindowPresentResult.Presented;
    }

    public WindowPresentResult PresentD6SemanticFrame(D6SemanticRgbaFrame frame)
    {
        ArgumentNullException.ThrowIfNull(frame); ThrowIfDisposed();
        if (lifecycle.IsClosed) return WindowPresentResult.SkippedBecauseClosed;
        if (!frame.IsComplete || frame.Rgba.Length != D6SemanticRgbaFrame.RgbaBytes)
        { LastPresentationError = "The D6 semantic raster was incomplete or had an invalid fixed layout."; return WindowPresentResult.DeviceUnavailable; }
        RefreshDrawableSize();
        if (PresentationOptions.ReducedMotion && hasPresentedSource && frame.SourceGeneration != lastPresentedSourceGeneration && holdNextReducedMotionFrame)
        { holdNextReducedMotionFrame = false; return WindowPresentResult.HeldForReducedMotion; }
        if ((!IsDeviceAvailable && !TryRecreateRenderer()) || !TryEnsureTextureDimensions(D6SemanticRgbaFrame.Width, D6SemanticRgbaFrame.Height) ||
            !PresentPixels(frame.UploadPixels, D6SemanticRgbaFrame.RowStrideBytes)) return WindowPresentResult.DeviceUnavailable;
        hasPresentedSource = true; lastPresentedSourceGeneration = frame.SourceGeneration; lastPresentedRgbaHash = frame.RgbaHash;
        holdNextReducedMotionFrame = PresentationOptions.ReducedMotion; lastPresentedScene3d = null;
        return WindowPresentResult.Presented;
    }

    public void Dispose()
    {
        if (disposed)
        {
            return;
        }

        disposed = true;
        touchGestures.CancelAll();
        CloseAllControllers();
        if (texture != IntPtr.Zero)
        {
            SdlNative.DestroyTexture(texture);
            texture = IntPtr.Zero;
        }

        if (renderer != IntPtr.Zero)
        {
            SdlNative.DestroyRenderer(renderer);
            renderer = IntPtr.Zero;
        }

        if (window != IntPtr.Zero)
        {
            SdlNative.DestroyWindow(window);
            window = IntPtr.Zero;
        }

        if (controllerLeaseHeld)
        {
            controllerLeaseHeld = false;
            SdlNative.ReleaseGameController();
        }

        if (videoLeaseHeld)
        {
            videoLeaseHeld = false;
            SdlNative.ReleaseVideo();
        }
    }

    /// <summary>
    /// Pure SDL controller-button decoder for the fixed SDL2 event layout:
    /// type at byte 0, instance id at byte 8, button at byte 12, and state at
    /// byte 13. It deliberately recognizes only button-down events for a
    /// non-negative opened instance; unknown buttons remain inert.
    /// </summary>
    internal static bool TryTranslateSdlControllerButtonEvent(bool isOpen, uint eventType, int instanceId, byte button,
        byte state, out WindowGamepadButton mapped)
    {
        mapped = default;
        if (!isOpen || eventType != SdlNative.ControllerButtonDownEvent || instanceId < 0 || state != SdlNative.Pressed)
        {
            return false;
        }

        mapped = button switch
        {
            SdlNative.ControllerButtonA => WindowGamepadButton.South,
            SdlNative.ControllerButtonB => WindowGamepadButton.East,
            SdlNative.ControllerButtonX => WindowGamepadButton.West,
            SdlNative.ControllerButtonY => WindowGamepadButton.North,
            SdlNative.ControllerButtonBack => WindowGamepadButton.Back,
            SdlNative.ControllerButtonStart => WindowGamepadButton.Start,
            SdlNative.ControllerButtonLeftShoulder => WindowGamepadButton.LeftShoulder,
            SdlNative.ControllerButtonRightShoulder => WindowGamepadButton.RightShoulder,
            _ => default,
        };
        return button is SdlNative.ControllerButtonA or SdlNative.ControllerButtonB or
            SdlNative.ControllerButtonX or SdlNative.ControllerButtonY or SdlNative.ControllerButtonBack or
            SdlNative.ControllerButtonStart or SdlNative.ControllerButtonLeftShoulder or SdlNative.ControllerButtonRightShoulder;
    }

    /// <summary>
    /// Pure lifecycle decoder for SDL2 controller device events. The native
    /// event's <c>which</c> is a device index for add and an instance id for
    /// removal; callers must not dispatch an action from either lifecycle event.
    /// </summary>
    internal static bool TryTranslateSdlControllerDeviceEvent(uint eventType, int which, out bool added)
    {
        added = eventType == SdlNative.ControllerDeviceAddedEvent;
        return which >= 0 && (added || eventType == SdlNative.ControllerDeviceRemovedEvent);
    }

    /// <summary>Rejects SDL window/key events that belong to another OS window.</summary>
    internal static bool IsSdlWindowEventForSurface(uint expectedWindowId, uint eventWindowId) =>
        expectedWindowId != 0 && expectedWindowId == eventWindowId;

    /// <summary>
    /// A touch that loses visual/input continuity cannot complete later. These
    /// SDL lifecycle events therefore cancel only presentation-local tracks.
    /// </summary>
    internal static bool ShouldCancelTouchesForSdlWindowEvent(byte eventId) => eventId is
        SdlNative.WindowEventHidden or SdlNative.WindowEventResized or SdlNative.WindowEventSizeChanged or
        SdlNative.WindowEventMinimized or SdlNative.WindowEventFocusLost;

    /// <summary>SDL application background transitions have no window id and cancel all local fingers.</summary>
    internal static bool IsSdlApplicationBackgroundEvent(uint eventType) =>
        eventType is SdlNative.AppWillEnterBackgroundEvent or SdlNative.AppDidEnterBackgroundEvent;

    /// <summary>
    /// Validates the SDL2 <c>SDL_TouchFingerEvent</c> identity and normalized
    /// coordinate fields before they reach the bounded recognizer. Events from
    /// another SDL window, malformed coordinates, and unrelated event kinds
    /// remain inert. This decoder is presentation-only: it does not enqueue a
    /// native command or retain a simulation reference.
    /// </summary>
    internal static bool TryTranslateSdlFingerEvent(uint eventType, uint expectedWindowId, uint eventWindowId,
        long touchId, long fingerId, float x, float y, out WindowTouchSample sample)
    {
        sample = default;
        if (expectedWindowId == 0 || expectedWindowId != eventWindowId ||
            eventType is not (SdlNative.FingerDownEvent or SdlNative.FingerMotionEvent or SdlNative.FingerUpEvent) ||
            !float.IsFinite(x) || !float.IsFinite(y) || x < 0.0F || x > 1.0F || y < 0.0F || y > 1.0F)
        {
            return false;
        }

        sample = new WindowTouchSample(touchId, fingerId, x, y);
        return true;
    }

    private bool PresentUpload()
    {
        return PresentPixels(uploadBuffer.UploadPixels, D4SafeRenderContract.RowStrideBytes);
    }

    private bool PresentPixels(byte[] pixels, int rowStrideBytes)
    {
        D4ViewportRectangle destination = Viewport.Destination;
        if (destination.IsEmpty)
        {
            return true;
        }

        if (SdlNative.UpdateTexture(texture, pixels, rowStrideBytes) != 0 ||
            SdlNative.SetRenderDrawColor(renderer, 0, 0, 0, byte.MaxValue) != 0 ||
            SdlNative.RenderClear(renderer) != 0 ||
            SdlNative.RenderCopy(renderer, texture, destination) != 0)
        {
            LastPresentationError = SdlNative.Error("SDL2 frame presentation failed");
            return false;
        }

        SdlNative.RenderPresent(renderer);
        LastPresentationError = null;
        return true;
    }

    private static bool TryGetCompleteScene3dFrame(Scene3dFrameUploadBuffer frame, out Scene3dRenderReceipt receipt)
    {
        if (frame.SourceReceipt is not { } source)
        {
            receipt = default;
            return false;
        }

        try
        {
            source.Layout.Validate();
            int byteCount = checked((int)source.Layout.RequiredRgbaBytes);
            if (source.Layout.Width > int.MaxValue || source.Layout.Height > int.MaxValue ||
                source.Layout.RowStrideBytes > int.MaxValue || frame.Pixels.Length != byteCount ||
                frame.UploadPixels.Length < byteCount)
            {
                receipt = default;
                return false;
            }
        }
        catch (ArgumentOutOfRangeException)
        {
            receipt = default;
            return false;
        }
        catch (OverflowException)
        {
            receipt = default;
            return false;
        }

        receipt = source;
        return true;
    }

    private bool TryEnsureTextureDimensions(uint width, uint height)
    {
        if (width == textureWidth && height == textureHeight)
        {
            return true;
        }

        if (renderer == IntPtr.Zero || width > int.MaxValue || height > int.MaxValue)
        {
            LastPresentationError = "SDL2 could not recreate the Scene3D upload texture.";
            return false;
        }

        if (!SdlNative.TryCreateTexture(renderer, checked((int)width), checked((int)height), out IntPtr replacement, out string? error))
        {
            LastPresentationError = error ?? "SDL2 could not recreate the Scene3D upload texture.";
            return false;
        }

        IntPtr previous = texture;
        texture = replacement;
        textureWidth = width;
        textureHeight = height;
        if (previous != IntPtr.Zero)
        {
            SdlNative.DestroyTexture(previous);
        }

        return true;
    }

    private bool TryRecreateRenderer()
    {
        if (window == IntPtr.Zero)
        {
            LastPresentationError = "The SDL2 window is no longer available.";
            return false;
        }

        if (texture != IntPtr.Zero)
        {
            SdlNative.DestroyTexture(texture);
            texture = IntPtr.Zero;
        }

        if (renderer != IntPtr.Zero)
        {
            SdlNative.DestroyRenderer(renderer);
            renderer = IntPtr.Zero;
        }

        if (!SdlNative.TryCreateRendererAndTexture(window, textureWidth, textureHeight, out renderer, out texture, out SdlRendererKind rendererKind,
                out string? error))
        {
            renderer = IntPtr.Zero;
            texture = IntPtr.Zero;
            LastPresentationError = error;
            return false;
        }

        RendererKind = rendererKind;
        return true;
    }

    private void DispatchKeyboard(int keySymbol)
    {
        if (inputBindings.TryMapSdlKeySymbol(keySymbol, out WindowPlayerAction action))
        {
            ActionRequested?.Invoke(action);
        }
    }

    private void HandleSdlWindowEvent(SdlNative.Event nativeEvent)
    {
        if (ShouldCancelTouchesForSdlWindowEvent(nativeEvent.WindowEventId))
        {
            touchGestures.CancelAll();
        }

        switch (nativeEvent.WindowEventId)
        {
            case SdlNative.WindowEventResized:
            case SdlNative.WindowEventSizeChanged:
                UpdateDrawableSize(nativeEvent.Data1, nativeEvent.Data2);
                break;
            case SdlNative.WindowEventClose:
                RequestClose();
                break;
        }
    }

    private void HandleSdlFingerEvent(SdlNative.Event nativeEvent)
    {
        if (lifecycle.IsClosed || !TryTranslateSdlFingerEvent(nativeEvent.Type, windowId, nativeEvent.TouchWindowId,
                nativeEvent.TouchId, nativeEvent.FingerId, nativeEvent.TouchX, nativeEvent.TouchY,
                out WindowTouchSample sample))
        {
            // An existing finger with malformed/out-of-range motion or an up
            // cannot remain resident: otherwise an id later reused by SDL
            // could complete a stale gesture. New malformed down events stay
            // inert and do not consume any bounded slot.
            if (!lifecycle.IsClosed && nativeEvent.TouchWindowId == windowId &&
                nativeEvent.Type is SdlNative.FingerMotionEvent or SdlNative.FingerUpEvent)
            {
                touchGestures.Cancel(nativeEvent.TouchId, nativeEvent.FingerId);
            }
            return;
        }

        switch (nativeEvent.Type)
        {
            case SdlNative.FingerDownEvent:
                touchGestures.TryBegin(sample, Viewport);
                break;
            case SdlNative.FingerMotionEvent:
                touchGestures.TryUpdate(sample, Viewport);
                break;
            case SdlNative.FingerUpEvent:
                if (touchGestures.TryComplete(sample, Viewport, out WindowTouchGesture gesture))
                {
                    DispatchTouch(gesture);
                }
                break;
        }
    }

    private void OpenAttachedControllers()
    {
        int count = SdlNative.NumJoysticks();
        for (int deviceIndex = 0; deviceIndex < count; deviceIndex++)
        {
            OpenController(deviceIndex);
        }
    }

    private void OpenController(int deviceIndex)
    {
        if (deviceIndex < 0 || !SdlNative.IsGameController(deviceIndex))
        {
            return;
        }

        IntPtr controller = SdlNative.OpenGameController(deviceIndex);
        if (controller == IntPtr.Zero)
        {
            return;
        }

        IntPtr joystick = SdlNative.GetGameControllerJoystick(controller);
        int instanceId = joystick == IntPtr.Zero ? -1 : SdlNative.GetJoystickInstanceId(joystick);
        if (instanceId < 0 || controllers.ContainsKey(instanceId))
        {
            SdlNative.CloseGameController(controller);
            return;
        }

        controllers.Add(instanceId, controller);
    }

    private void CloseController(int instanceId)
    {
        if (instanceId < 0 || !controllers.Remove(instanceId, out IntPtr controller))
        {
            return;
        }

        SdlNative.CloseGameController(controller);
    }

    private void CloseAllControllers()
    {
        foreach (IntPtr controller in controllers.Values)
        {
            SdlNative.CloseGameController(controller);
        }
        controllers.Clear();
    }

    private void UpdateDrawableSize(int width, int height)
    {
        if (width > 0 && height > 0)
        {
            lifecycle.Resize(width, height);
        }
    }

    private void RefreshDrawableSize()
    {
        if (renderer != IntPtr.Zero && SdlNative.GetRendererOutputSize(renderer, out int width, out int height) == 0)
        {
            lifecycle.Resize(width, height);
        }
    }

    private void ThrowIfDisposed()
    {
        ObjectDisposedException.ThrowIf(disposed, this);
    }

    private static class SdlNative
    {
        // Ubuntu's SDL2 development symlink is intentionally absent on many
        // player machines; bind to the versioned runtime SONAME that ldconfig
        // resolves instead of requiring a NuGet package or development kit.
        internal const string LibraryName = "libSDL2-2.0.so.0";
        internal const uint WindowShown = 0x00000004;
        internal const uint WindowResizable = 0x00000020;
        internal const uint WindowAllowHighDpi = 0x00002000;
        internal const int WindowPositionCentered = 0x2FFF0000;
        internal const uint QuitEvent = 0x100;
        internal const uint AppWillEnterBackgroundEvent = 0x103;
        internal const uint AppDidEnterBackgroundEvent = 0x104;
        internal const uint WindowEvent = 0x200;
        internal const uint KeyDownEvent = 0x300;
        internal const uint FingerDownEvent = 0x700;
        internal const uint FingerUpEvent = 0x701;
        internal const uint FingerMotionEvent = 0x702;
        internal const uint ControllerButtonDownEvent = 0x651;
        internal const uint ControllerDeviceAddedEvent = 0x653;
        internal const uint ControllerDeviceRemovedEvent = 0x654;
        internal const uint RenderTargetsResetEvent = 0x2000;
        internal const uint RenderDeviceResetEvent = 0x2001;
        internal const byte WindowEventResized = 5;
        internal const byte WindowEventSizeChanged = 6;
        internal const byte WindowEventHidden = 2;
        internal const byte WindowEventMinimized = 7;
        internal const byte WindowEventFocusLost = 13;
        internal const byte WindowEventClose = 14;
        private const uint InitVideo = 0x00000020;
        private const uint InitGameController = 0x00002000;
        internal const byte Pressed = 1;
        internal const byte ControllerButtonA = 0;
        internal const byte ControllerButtonB = 1;
        internal const byte ControllerButtonX = 2;
        internal const byte ControllerButtonY = 3;
        internal const byte ControllerButtonBack = 4;
        internal const byte ControllerButtonStart = 6;
        internal const byte ControllerButtonLeftShoulder = 9;
        internal const byte ControllerButtonRightShoulder = 10;
        private const uint RendererSoftware = 0x00000001;
        private const uint RendererAccelerated = 0x00000002;
        private const uint RendererPresentVsync = 0x00000004;
        private const int TextureAccessStreaming = 1;
        private static readonly uint Rgba32PixelFormat = BitConverter.IsLittleEndian ? 376840196U : 373694468U;
        private static readonly object VideoGate = new();
        private static int videoLeaseCount;
        private static int gameControllerLeaseCount;

        [StructLayout(LayoutKind.Explicit, Size = 56)]
        internal struct Event
        {
            [FieldOffset(0)]
            internal uint Type;
            [FieldOffset(8)]
            internal uint WindowId;
            // SDL_WindowEvent is type/timestamp/windowID/event/padding/data1/data2.
            // The subtype is at byte 12 and its integers begin at 16/20.
            [FieldOffset(8)]
            internal int ControllerWhich;
            [FieldOffset(12)]
            internal byte WindowEventId;
            [FieldOffset(16)]
            internal int Data1;
            [FieldOffset(20)]
            internal int Data2;
            [FieldOffset(13)]
            internal byte KeyRepeat;
            [FieldOffset(20)]
            internal int KeySymbol;
            [FieldOffset(12)]
            internal byte ControllerButton;
            [FieldOffset(13)]
            internal byte ControllerState;
            // SDL_TouchFingerEvent (SDL2): touch/finger identifiers at byte
            // 8/16, normalized coordinates at byte 24/28, and window id at
            // byte 44. Keep the union at SDL_Event's 56-byte ABI size.
            [FieldOffset(8)]
            internal long TouchId;
            [FieldOffset(16)]
            internal long FingerId;
            [FieldOffset(24)]
            internal float TouchX;
            [FieldOffset(28)]
            internal float TouchY;
            [FieldOffset(44)]
            internal uint TouchWindowId;
        }

        internal static bool TryAcquireVideo(out string? error)
        {
            error = null;
            if (!OperatingSystem.IsLinux())
            {
                error = "This dependency-free SDL2 surface currently has a verified Linux backend only.";
                return false;
            }

            lock (VideoGate)
            {
                try
                {
                    if (videoLeaseCount == 0 && SDL_Init(InitVideo) != 0)
                    {
                        error = Error("SDL2 video initialization failed");
                        return false;
                    }

                    videoLeaseCount++;
                    return true;
                }
                catch (DllNotFoundException exception)
                {
                    error = $"SDL2 runtime is unavailable: {exception.Message}";
                    return false;
                }
            }
        }

        internal static void ReleaseVideo()
        {
            lock (VideoGate)
            {
                if (videoLeaseCount == 0)
                {
                    return;
                }

                videoLeaseCount--;
                if (videoLeaseCount == 0)
                {
                    SDL_QuitSubSystem(InitVideo);
                }
            }
        }

        internal static bool TryAcquireGameController(out string? error)
        {
            error = null;
            lock (VideoGate)
            {
                try
                {
                    if (gameControllerLeaseCount == 0 && SDL_InitSubSystem(InitGameController) != 0)
                    {
                        error = Error("SDL2 game-controller initialization failed");
                        return false;
                    }

                    gameControllerLeaseCount++;
                    return true;
                }
                catch (EntryPointNotFoundException exception)
                {
                    error = $"SDL2 game-controller support is unavailable: {exception.Message}";
                    return false;
                }
            }
        }

        internal static void ReleaseGameController()
        {
            lock (VideoGate)
            {
                if (gameControllerLeaseCount == 0)
                {
                    return;
                }

                gameControllerLeaseCount--;
                if (gameControllerLeaseCount == 0)
                {
                    SDL_QuitSubSystem(InitGameController);
                }
            }
        }

        internal static bool TryCreateRendererAndTexture(IntPtr nativeWindow, uint textureWidth, uint textureHeight, out IntPtr nativeRenderer, out IntPtr nativeTexture,
            out SdlRendererKind rendererKind, out string? error)
        {
            nativeRenderer = SDL_CreateRenderer(nativeWindow, -1, RendererAccelerated | RendererPresentVsync);
            rendererKind = SdlRendererKind.Accelerated;
            if (nativeRenderer == IntPtr.Zero)
            {
                nativeRenderer = SDL_CreateRenderer(nativeWindow, -1, RendererSoftware);
                rendererKind = SdlRendererKind.SoftwareFallback;
            }

            nativeTexture = IntPtr.Zero;
            if (nativeRenderer == IntPtr.Zero)
            {
                error = Error("SDL2 could not create an accelerated or software renderer");
                return false;
            }

            if (!TryCreateTexture(nativeRenderer, checked((int)textureWidth), checked((int)textureHeight), out nativeTexture, out error))
            {
                DestroyRenderer(nativeRenderer);
                nativeRenderer = IntPtr.Zero;
                return false;
            }

            error = null;
            return true;
        }

        internal static bool TryCreateTexture(IntPtr nativeRenderer, int width, int height, out IntPtr nativeTexture, out string? error)
        {
            nativeTexture = SDL_CreateTexture(nativeRenderer, Rgba32PixelFormat, TextureAccessStreaming, width, height);
            if (nativeTexture == IntPtr.Zero)
            {
                error = Error("SDL2 could not create the RGBA upload texture");
                return false;
            }

            error = null;
            return true;
        }

        internal static string Error(string prefix)
        {
            IntPtr message = SDL_GetError();
            string? detail = message == IntPtr.Zero ? null : Marshal.PtrToStringUTF8(message);
            return string.IsNullOrWhiteSpace(detail) ? prefix : $"{prefix}: {detail}";
        }

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_Init")]
        private static extern int SDL_Init(uint flags);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_InitSubSystem")]
        private static extern int SDL_InitSubSystem(uint flags);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_QuitSubSystem")]
        private static extern void SDL_QuitSubSystem(uint flags);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_CreateWindow", CharSet = CharSet.Ansi)]
        internal static extern IntPtr CreateWindow([MarshalAs(UnmanagedType.LPUTF8Str)] string title,
            int x, int y, int width, int height, uint flags);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_DestroyWindow")]
        internal static extern void DestroyWindow(IntPtr nativeWindow);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_GetWindowID")]
        internal static extern uint GetWindowId(IntPtr nativeWindow);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_CreateRenderer")]
        internal static extern IntPtr SDL_CreateRenderer(IntPtr nativeWindow, int index, uint flags);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_DestroyRenderer")]
        internal static extern void DestroyRenderer(IntPtr nativeRenderer);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_CreateTexture")]
        internal static extern IntPtr SDL_CreateTexture(IntPtr nativeRenderer, uint format, int access, int width, int height);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_DestroyTexture")]
        internal static extern void DestroyTexture(IntPtr nativeTexture);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_UpdateTexture")]
        internal static extern int UpdateTexture(IntPtr nativeTexture, IntPtr rectangle, byte[] pixels, int pitch);

        internal static int UpdateTexture(IntPtr nativeTexture, byte[] pixels, int pitch) => UpdateTexture(nativeTexture, IntPtr.Zero, pixels, pitch);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_SetRenderDrawColor")]
        internal static extern int SetRenderDrawColor(IntPtr nativeRenderer, byte red, byte green, byte blue, byte alpha);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_RenderClear")]
        internal static extern int RenderClear(IntPtr nativeRenderer);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_RenderCopy")]
        private static extern int SDL_RenderCopy(IntPtr nativeRenderer, IntPtr nativeTexture, IntPtr sourceRectangle, ref Rectangle destinationRectangle);

        internal static int RenderCopy(IntPtr nativeRenderer, IntPtr nativeTexture, D4ViewportRectangle destination)
        {
            var nativeDestination = new Rectangle(destination.X, destination.Y, destination.Width, destination.Height);
            return SDL_RenderCopy(nativeRenderer, nativeTexture, IntPtr.Zero, ref nativeDestination);
        }

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_RenderPresent")]
        internal static extern void RenderPresent(IntPtr nativeRenderer);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_GetRendererOutputSize")]
        internal static extern int GetRendererOutputSize(IntPtr nativeRenderer, out int width, out int height);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_PollEvent")]
        internal static extern int PollEvent(out Event nativeEvent);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_NumJoysticks")]
        internal static extern int NumJoysticks();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_IsGameController")]
        [return: MarshalAs(UnmanagedType.I1)]
        internal static extern bool IsGameController(int deviceIndex);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_GameControllerOpen")]
        internal static extern IntPtr OpenGameController(int deviceIndex);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_GameControllerClose")]
        internal static extern void CloseGameController(IntPtr controller);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_GameControllerGetJoystick")]
        internal static extern IntPtr GetGameControllerJoystick(IntPtr controller);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_JoystickInstanceID")]
        internal static extern int GetJoystickInstanceId(IntPtr joystick);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, EntryPoint = "SDL_GetError")]
        private static extern IntPtr SDL_GetError();

        [StructLayout(LayoutKind.Sequential)]
        private struct Rectangle
        {
            internal Rectangle(int x, int y, int width, int height)
            {
                X = x;
                Y = y;
                Width = width;
                Height = height;
            }

            internal int X;
            internal int Y;
            internal int Width;
            internal int Height;
        }
    }
}
