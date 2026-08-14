namespace Latticewake.Game.Windowing;

/// <summary>Raw SDL key symbols supported by the managed player-facing surface.</summary>
public enum WindowKey
{
    C = 'c',
    V = 'v',
    Q = 'q',
    W = 'w',
    E = 'e',
    R = 'r',
    D = 'd',
    F = 'f',
    H = 'h',
    I = 'i',
    M = 'm',
    G = 'g',
    P = 'p',
    X = 'x',
    F4 = 1073741885,
    F5 = 1073741886,
    F9 = 1073741890,
    F12 = 1073741893,
    Enter = '\r',
    Escape = 27,
    LeftArrow = 1073741904,
    RightArrow = 1073741903,
    UpArrow = 1073741906,
    DownArrow = 1073741905,
}

/// <summary>
/// Presentation input meanings.  The surface reports these meanings but cannot
/// submit them to native simulation; the owning journey controller remains the
/// only consumer allowed to translate them through its versioned command path.
/// </summary>
public enum WindowPlayerAction
{
    MoveLeft,
    MoveRight,
    MoveUp,
    MoveDown,
    AbilityQ,
    AbilityW,
    AbilityE,
    AbilityR,
    ConsumableD,
    ConsumableF,
    AcquirePortalPreview,
    CommitPortalPreview,
    CancelPortalPreview,
    /// <summary>
    /// Requests the same-handle native D4-to-D5 boundary. This never aliases
    /// the D4 portal/seam commit action; native alone decides whether the D4
    /// completion attestation is sufficient and returns the cutover receipt.
    /// </summary>
    ActivateD5Campaign,
    ActivateD6Campaign,
    /// <summary>Explicit local pause gate for durable actions; never a canonical command.</summary>
    TogglePause,
    /// <summary>Explicit paused D6 native AtomicStore action; never a tick-batch command.</summary>
    SaveD6Durable,
    /// <summary>Explicit paused D6 native AtomicStore action; never a tick-batch command.</summary>
    LoadD6Durable,
    /// <summary>
    /// Copies the native v7 D5 campaign disclosure only. It is intentionally
    /// unbound by default so existing D4 controls retain their meanings;
    /// accessibility/remapping adapters may opt into this inspect action.
    /// </summary>
    InspectD5Campaign,
    /// <summary>Presentation-only accessibility setting; never a simulation intent.</summary>
    ToggleHighContrast,
    /// <summary>Presentation-only accessibility setting; never a simulation intent.</summary>
    ToggleReducedMotion,
    /// <summary>Presentation-only accessibility setting; never a simulation intent.</summary>
    ToggleReducedFidelity,
    /// <summary>Reduces depiction of deception/temptation while retaining canonical truth and consequences.</summary>
    ToggleReducedDeceptionIntensity,
    /// <summary>Opt-in private diagnostic capture; never a simulation intent.</summary>
    CaptureScreenshot,
    Quit,
}

public enum WindowGamepadButton
{
    South,
    East,
    West,
    North,
    LeftShoulder,
    RightShoulder,
    Start,
    Back,
}

public enum WindowTouchGesture
{
    SwipeLeft,
    SwipeRight,
    SwipeUp,
    SwipeDown,
    PrimaryTap,
    SecondaryTap,
}

/// <summary>
/// Bounded, remappable input lookup tables.  Rebinding changes only a local
/// presentation adapter; it cannot alter canonical controls or enqueue work.
/// </summary>
public sealed class WindowInputBindings
{
    private readonly Dictionary<WindowKey, WindowPlayerAction> keyboard = new()
    {
        [WindowKey.LeftArrow] = WindowPlayerAction.MoveLeft,
        [WindowKey.RightArrow] = WindowPlayerAction.MoveRight,
        [WindowKey.UpArrow] = WindowPlayerAction.MoveUp,
        [WindowKey.DownArrow] = WindowPlayerAction.MoveDown,
        [WindowKey.Q] = WindowPlayerAction.AbilityQ,
        [WindowKey.W] = WindowPlayerAction.AbilityW,
        [WindowKey.E] = WindowPlayerAction.AbilityE,
        [WindowKey.R] = WindowPlayerAction.AbilityR,
        [WindowKey.D] = WindowPlayerAction.ConsumableD,
        [WindowKey.F] = WindowPlayerAction.ConsumableF,
        [WindowKey.H] = WindowPlayerAction.ToggleHighContrast,
        [WindowKey.M] = WindowPlayerAction.ToggleReducedMotion,
        [WindowKey.G] = WindowPlayerAction.ToggleReducedFidelity,
        [WindowKey.I] = WindowPlayerAction.ToggleReducedDeceptionIntensity,
        [WindowKey.P] = WindowPlayerAction.AcquirePortalPreview,
        [WindowKey.Enter] = WindowPlayerAction.CommitPortalPreview,
        [WindowKey.Escape] = WindowPlayerAction.CancelPortalPreview,
        [WindowKey.C] = WindowPlayerAction.ActivateD5Campaign,
        [WindowKey.V] = WindowPlayerAction.ActivateD6Campaign,
        [WindowKey.F4] = WindowPlayerAction.TogglePause,
        [WindowKey.F5] = WindowPlayerAction.SaveD6Durable,
        [WindowKey.F9] = WindowPlayerAction.LoadD6Durable,
        [WindowKey.X] = WindowPlayerAction.Quit,
        [WindowKey.F12] = WindowPlayerAction.CaptureScreenshot,
    };

    private readonly Dictionary<WindowGamepadButton, WindowPlayerAction> gamepad = new()
    {
        [WindowGamepadButton.South] = WindowPlayerAction.AbilityQ,
        [WindowGamepadButton.East] = WindowPlayerAction.AbilityW,
        [WindowGamepadButton.West] = WindowPlayerAction.ConsumableD,
        [WindowGamepadButton.North] = WindowPlayerAction.CommitPortalPreview,
        [WindowGamepadButton.LeftShoulder] = WindowPlayerAction.MoveLeft,
        [WindowGamepadButton.RightShoulder] = WindowPlayerAction.MoveRight,
        [WindowGamepadButton.Start] = WindowPlayerAction.AcquirePortalPreview,
        [WindowGamepadButton.Back] = WindowPlayerAction.CancelPortalPreview,
    };

    public bool TryRebind(WindowKey key, WindowPlayerAction action)
    {
        if (!keyboard.ContainsKey(key) || (key == WindowKey.X && action != WindowPlayerAction.Quit))
        {
            return false;
        }

        keyboard[key] = action;
        return true;
    }

    public bool TryRebind(WindowGamepadButton button, WindowPlayerAction action)
    {
        if (!gamepad.ContainsKey(button))
        {
            return false;
        }

        gamepad[button] = action;
        return true;
    }

    public bool TryMap(WindowKey key, out WindowPlayerAction action) => keyboard.TryGetValue(key, out action);

    /// <summary>
    /// Translates only the explicit SDL2 key symbols represented by
    /// <see cref="WindowKey"/>. This keeps raw platform input at the window
    /// boundary and makes unsupported SDL symbols inert rather than allowing
    /// an arbitrary integer to become a player-facing semantic action.
    /// </summary>
    public bool TryMapSdlKeySymbol(int keySymbol, out WindowPlayerAction action)
    {
        switch ((WindowKey)keySymbol)
        {
            case WindowKey.C:
            case WindowKey.Q:
            case WindowKey.W:
            case WindowKey.E:
            case WindowKey.R:
            case WindowKey.D:
            case WindowKey.F:
            case WindowKey.H:
            case WindowKey.I:
            case WindowKey.M:
            case WindowKey.G:
            case WindowKey.P:
            case WindowKey.V:
            case WindowKey.X:
            case WindowKey.F4:
            case WindowKey.F5:
            case WindowKey.F9:
            case WindowKey.F12:
            case WindowKey.Enter:
            case WindowKey.Escape:
            case WindowKey.LeftArrow:
            case WindowKey.RightArrow:
            case WindowKey.UpArrow:
            case WindowKey.DownArrow:
                return keyboard.TryGetValue((WindowKey)keySymbol, out action);
            default:
                action = default;
                return false;
        }
    }

    public bool TryMap(WindowGamepadButton button, out WindowPlayerAction action) => gamepad.TryGetValue(button, out action);

    public static bool TryMap(WindowTouchGesture gesture, out WindowPlayerAction action)
    {
        action = gesture switch
        {
            WindowTouchGesture.SwipeLeft => WindowPlayerAction.MoveLeft,
            WindowTouchGesture.SwipeRight => WindowPlayerAction.MoveRight,
            WindowTouchGesture.SwipeUp => WindowPlayerAction.MoveUp,
            WindowTouchGesture.SwipeDown => WindowPlayerAction.MoveDown,
            WindowTouchGesture.PrimaryTap => WindowPlayerAction.AbilityQ,
            WindowTouchGesture.SecondaryTap => WindowPlayerAction.ConsumableD,
            _ => throw new ArgumentOutOfRangeException(nameof(gesture)),
        };
        return true;
    }
}
