namespace Latticewake.Game.Input;

/// <summary>
/// Player-facing intentions.  These are not native commands: only the journey
/// controller may translate a supported intent into the versioned ABI.
/// </summary>
internal enum PlayerIntent
{
    MovePositiveAxis0,
    MoveNegativeAxis0,
    UseSpectralStrike,
    UseRoutePulse,
    UseCausalBandage,
    UnavailableAbilityE,
    UnavailableAbilityR,
    UnavailableConsumableF,
    AcquireTransitionPreview,
    CommitTransitionPreview,
    CancelTransitionPreview,
    ActivateD5Campaign,
    InspectD5Campaign,
    SelectFirstD5Route,
    SelectSecondD5Route,
    TraverseD5RouteStep,
    AcquireD5SeamPreview,
    CommitD5SeamPreview,
    CancelD5SeamPreview,
    SettleD5Transit,
    ActivateD6Campaign,
    SelectFirstD6Route,
    SelectSecondD6Route,
    CommitD6Transition,
    SettleD6Transition,
    SaveD6Durable,
    LoadD6Durable,
    AdvanceOneTick,
    TogglePause,
    ToggleHighContrast,
    ToggleReducedMotion,
    ToggleReducedFidelity,
    ToggleReducedDeceptionIntensity,
    ToggleExpandedCoordinates,
    Quit,
}
