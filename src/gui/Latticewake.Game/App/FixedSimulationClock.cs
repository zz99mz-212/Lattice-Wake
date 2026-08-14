using System.Diagnostics;

namespace Latticewake.Game.App;

/// <summary>
/// Monotonic-time scheduler for the managed presentation loop.  Its counters
/// are scheduling metadata only: a native receipt is the sole authority for a
/// committed simulation tick and canonical hash.
/// </summary>
internal sealed class FixedSimulationClock
{
    internal const uint TickRateHz = 60;
    internal const uint DefaultMaximumCatchUpTicks = 4;

    private readonly IMonotonicClock clock;
    private readonly uint maximumCatchUpTicks;
    private long lastTimestamp;
    private ulong accumulatedTickNumerator;
    private ulong pendingTicks;
    private ulong lastAcknowledgedTargetTick;
    private bool paused;

    internal FixedSimulationClock(IMonotonicClock clock, ulong lastObservedSimulationTick,
        uint maximumCatchUpTicks = DefaultMaximumCatchUpTicks)
    {
        this.clock = clock ?? throw new ArgumentNullException(nameof(clock));
        if (clock.TimestampFrequency <= 0)
        {
            throw new ArgumentOutOfRangeException(nameof(clock), "A monotonic clock needs a positive frequency.");
        }

        if (maximumCatchUpTicks == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(maximumCatchUpTicks));
        }

        this.maximumCatchUpTicks = maximumCatchUpTicks;
        lastAcknowledgedTargetTick = lastObservedSimulationTick;
        lastTimestamp = clock.GetTimestamp();
    }

    /// <summary>Next native target tick to assign to presentation input.</summary>
    internal ulong NextTargetTick => checked(lastAcknowledgedTargetTick + 1);

    /// <summary>
    /// Collects due presentation-scheduled ticks.  The caller must submit an
    /// explicitly versioned native command for every returned tick.  Merely
    /// collecting a schedule does not consume it: a matching committed native
    /// receipt must acknowledge each target before the following target can
    /// be exposed.  This keeps a rejected whole batch retryable.
    /// </summary>
    internal FixedTickSchedule CollectDueTicks()
    {
        long now = clock.GetTimestamp();
        long elapsed = now >= lastTimestamp ? now - lastTimestamp : 0;
        lastTimestamp = now;
        if (paused)
        {
            return FixedTickSchedule.None(NextTargetTick);
        }

        if (elapsed != 0)
        {
            ulong scaledElapsed = checked((ulong)elapsed * TickRateHz);
            accumulatedTickNumerator = checked(accumulatedTickNumerator + scaledElapsed);
            pendingTicks = checked(pendingTicks + accumulatedTickNumerator / (ulong)clock.TimestampFrequency);
            accumulatedTickNumerator %= (ulong)clock.TimestampFrequency;
        }

        ulong firstTargetTick = NextTargetTick;
        ulong scheduledTicks = Math.Min(pendingTicks, maximumCatchUpTicks);
        // Native target ticks are contiguous. Excess work remains pending
        // instead of being dropped, because skipping a due target would make
        // all later targeted commands invalid.  Scheduled work also remains
        // pending until its native receipt commits.
        return new FixedTickSchedule(firstTargetTick, scheduledTicks, checked(pendingTicks - scheduledTicks));
    }

    /// <summary>
    /// Acknowledges exactly the next due native receipt.  Native receipts are
    /// the authority: this scheduler never infers a committed tick from a
    /// submitted command or wall-clock time.
    /// </summary>
    internal void AcknowledgeCommittedTick(ulong committedTick)
    {
        if (pendingTicks == 0 || committedTick != NextTargetTick)
        {
            throw new InvalidOperationException("A fixed-clock receipt did not commit the next scheduled native tick.");
        }

        pendingTicks--;
        lastAcknowledgedTargetTick = committedTick;
    }

    /// <summary>
    /// Drops presentation timing debt after an external/native discontinuity.
    /// This is deliberately distinct from a rejected receipt: a rejection at
    /// the expected prior tick keeps its target pending for one later-frame
    /// Wait retry.  A different copied native tick means timing assumptions
    /// are no longer trustworthy, so the next target is derived from native.
    /// </summary>
    internal void ResynchronizeToObservedTick(ulong observedSimulationTick)
    {
        lastAcknowledgedTargetTick = observedSimulationTick;
        accumulatedTickNumerator = 0;
        pendingTicks = 0;
        lastTimestamp = clock.GetTimestamp();
    }

    /// <summary>
    /// Discards pre-pause wall-clock time.  Resuming begins a fresh cadence so
    /// paused time cannot create a catch-up spiral.
    /// </summary>
    internal void SetPaused(bool value)
    {
        if (paused == value)
        {
            return;
        }

        paused = value;
        accumulatedTickNumerator = 0;
        pendingTicks = 0;
        lastTimestamp = clock.GetTimestamp();
    }
}

/// <summary>One bounded batch due from <see cref="FixedSimulationClock"/>.</summary>
internal readonly record struct FixedTickSchedule(
    ulong FirstTargetTick,
    ulong ScheduledTickCount,
    ulong DeferredTickCount)
{
    internal static FixedTickSchedule None(ulong nextTargetTick) => new(nextTargetTick, 0, 0);

    internal ulong LastScheduledTargetTick => ScheduledTickCount == 0
        ? (FirstTargetTick == 0 ? 0 : FirstTargetTick - 1)
        : checked(FirstTargetTick + ScheduledTickCount - 1);
}

/// <summary>Wall-clock source used solely for presentation scheduling.</summary>
internal interface IMonotonicClock
{
    long TimestampFrequency { get; }
    long GetTimestamp();
}

internal sealed class StopwatchMonotonicClock : IMonotonicClock
{
    internal static StopwatchMonotonicClock Instance { get; } = new();

    private StopwatchMonotonicClock()
    {
    }

    public long TimestampFrequency => Stopwatch.Frequency;

    public long GetTimestamp() => Stopwatch.GetTimestamp();
}

/// <summary>
/// Deterministic monotonic clock for narrow scheduler-contract tests.  It is
/// deliberately confined to presentation scheduling and cannot reach native
/// simulation APIs.
/// </summary>
internal sealed class ManualMonotonicClock : IMonotonicClock
{
    private long timestamp;

    internal ManualMonotonicClock(long timestampFrequency)
    {
        if (timestampFrequency <= 0)
        {
            throw new ArgumentOutOfRangeException(nameof(timestampFrequency));
        }

        TimestampFrequency = timestampFrequency;
    }

    public long TimestampFrequency { get; }

    public long GetTimestamp() => timestamp;

    internal void AdvanceMilliseconds(long milliseconds)
    {
        if (milliseconds < 0)
        {
            throw new ArgumentOutOfRangeException(nameof(milliseconds));
        }

        timestamp = checked(timestamp + checked(milliseconds * TimestampFrequency / 1_000));
    }
}
