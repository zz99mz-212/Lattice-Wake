namespace Latticewake.Game.Accessibility;

/// <summary>
/// Presentation-only choices. They never enter an ABI call or alter a native
/// command, so they cannot change canonical simulation state.
/// </summary>
internal readonly record struct PresentationSettings(
    bool HighContrast,
    bool ReducedMotion,
    bool ReducedFidelity,
    bool ReducedDeceptionIntensity,
    bool ExpandedCoordinates)
{
    internal static PresentationSettings Default => new(
        HighContrast: false,
        ReducedMotion: false,
        ReducedFidelity: false,
        ReducedDeceptionIntensity: false,
        ExpandedCoordinates: true);

    internal PresentationSettings ToggleHighContrast() => this with { HighContrast = !HighContrast };
    internal PresentationSettings ToggleReducedMotion() => this with { ReducedMotion = !ReducedMotion };
    internal PresentationSettings ToggleReducedFidelity() => this with { ReducedFidelity = !ReducedFidelity };
    internal PresentationSettings ToggleReducedDeceptionIntensity() =>
        this with { ReducedDeceptionIntensity = !ReducedDeceptionIntensity };
    internal PresentationSettings ToggleExpandedCoordinates() => this with { ExpandedCoordinates = !ExpandedCoordinates };
}
