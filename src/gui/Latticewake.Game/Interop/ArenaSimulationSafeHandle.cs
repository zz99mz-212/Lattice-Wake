using Microsoft.Win32.SafeHandles;

namespace Latticewake.Game.Interop;

/// <summary>
/// Process-local opaque native handle.  It owns only native handle lifetime;
/// all canonical state remains inside the native deterministic simulation.
/// </summary>
public sealed class ArenaSimulationSafeHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    internal ArenaSimulationSafeHandle()
        : base(ownsHandle: true)
    {
    }

    internal ArenaSimulationSafeHandle(ulong handle)
        : this()
    {
        // arena_simulation_handle is an opaque uint64_t.  Preserve all bits:
        // later valid generation-tagged handles may have bit 63 set.
        SetHandle(unchecked((IntPtr)(long)handle));
    }

    internal ulong OpaqueValue => unchecked((ulong)handle.ToInt64());

    protected override bool ReleaseHandle()
    {
        return NativeMethods.arena_simulation_destroy(unchecked((ulong)handle.ToInt64())) == ArenaResult.Ok;
    }
}
