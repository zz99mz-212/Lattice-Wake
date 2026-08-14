using System.Collections.ObjectModel;

namespace Latticewake.Game.Input;

/// <summary>
/// Small, remappable keyboard surface for the diagnostic journey.  Controller
/// and touch adapters can produce the same <see cref="PlayerIntent"/> values.
/// </summary>
internal sealed class ControlBindings
{
    private readonly Dictionary<ConsoleKey, PlayerIntent> bindings;

    private ControlBindings(Dictionary<ConsoleKey, PlayerIntent> bindings)
    {
        this.bindings = bindings;
    }

    internal static ControlBindings CreateDefault() => new(new Dictionary<ConsoleKey, PlayerIntent>
    {
        [ConsoleKey.RightArrow] = PlayerIntent.MovePositiveAxis0,
        [ConsoleKey.LeftArrow] = PlayerIntent.MoveNegativeAxis0,
        [ConsoleKey.A] = PlayerIntent.MoveNegativeAxis0,
        [ConsoleKey.Q] = PlayerIntent.UseSpectralStrike,
        [ConsoleKey.W] = PlayerIntent.UseRoutePulse,
        [ConsoleKey.E] = PlayerIntent.UnavailableAbilityE,
        [ConsoleKey.R] = PlayerIntent.UnavailableAbilityR,
        [ConsoleKey.D] = PlayerIntent.UseCausalBandage,
        [ConsoleKey.F] = PlayerIntent.UnavailableConsumableF,
        [ConsoleKey.P] = PlayerIntent.AcquireTransitionPreview,
        [ConsoleKey.Enter] = PlayerIntent.CommitTransitionPreview,
        [ConsoleKey.Escape] = PlayerIntent.CancelTransitionPreview,
        // C is deliberately distinct from Enter, which remains the D4 seam
        // commit. Native evaluates D4 completion when this boundary is called.
        [ConsoleKey.C] = PlayerIntent.ActivateD5Campaign,
        [ConsoleKey.V] = PlayerIntent.ActivateD6Campaign,
        [ConsoleKey.OemPeriod] = PlayerIntent.AdvanceOneTick,
        [ConsoleKey.Spacebar] = PlayerIntent.TogglePause,
        [ConsoleKey.H] = PlayerIntent.ToggleHighContrast,
        [ConsoleKey.M] = PlayerIntent.ToggleReducedMotion,
        [ConsoleKey.G] = PlayerIntent.ToggleReducedFidelity,
        [ConsoleKey.I] = PlayerIntent.ToggleReducedDeceptionIntensity,
        [ConsoleKey.Tab] = PlayerIntent.ToggleExpandedCoordinates,
        [ConsoleKey.X] = PlayerIntent.Quit,
    });

    internal ReadOnlyDictionary<ConsoleKey, PlayerIntent> Bindings => new(bindings);

    internal bool TryMap(ConsoleKeyInfo key, out PlayerIntent intent) =>
        bindings.TryGetValue(key.Key, out intent);

    /// <summary>
    /// Applies <c>Key=Intent</c> overrides without accepting a partially valid
    /// mapping.  This keeps inaccessible or accidental options fail-closed.
    /// </summary>
    internal bool TryApplyOverride(string specification, out string error)
    {
        error = string.Empty;
        var separator = specification.IndexOf('=');
        if (separator <= 0 || separator == specification.Length - 1 ||
            specification.IndexOf('=', separator + 1) >= 0)
        {
            error = "Expected --bind Key=Intent.";
            return false;
        }

        if (!Enum.TryParse(specification[..separator], ignoreCase: true, out ConsoleKey key) ||
            !Enum.TryParse(specification[(separator + 1)..], ignoreCase: true, out PlayerIntent intent) ||
            !Enum.IsDefined(key) || !Enum.IsDefined(intent))
        {
            error = "Binding names must be a ConsoleKey and PlayerIntent.";
            return false;
        }

        if (key == ConsoleKey.X && intent != PlayerIntent.Quit)
        {
            error = "X is the guaranteed quit control and cannot be remapped.";
            return false;
        }

        bindings[key] = intent;
        return true;
    }
}
