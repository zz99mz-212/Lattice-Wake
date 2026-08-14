namespace Latticewake.Game.Input;

/// <summary>
/// Single-threaded, bounded queue. It deliberately drops no input silently:
/// callers receive a failure they can present accessibly.
/// </summary>
internal sealed class BoundedIntentQueue
{
    internal const int Capacity = 64;
    private readonly Queue<PlayerIntent> queue = new(Capacity);

    internal int Count => queue.Count;

    internal bool TryEnqueue(PlayerIntent intent) {
        if (queue.Count == Capacity)
        {
            return false;
        }

        queue.Enqueue(intent);
        return true;
    }

    internal bool TryDequeue(out PlayerIntent intent) => queue.TryDequeue(out intent);

    /// <summary>
    /// Drops presentation-owned intents only after a successful native state
    /// replacement, because their old target ticks are no longer meaningful.
    /// </summary>
    internal void Clear() => queue.Clear();
}
