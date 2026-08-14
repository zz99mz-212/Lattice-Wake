# Managed D4 consumer regression harness

This is a BCL-only `net8.0` console harness. It references the production C# diagnostic consumer and requires `ARENA_NATIVE_LIBRARY` to point to a root-built `libarena_simulation.so` (or platform equivalent). It deliberately does not mock or replace the native simulation authority.

Run after the owning native shared library has been built:

```bash
ARENA_NATIVE_LIBRARY=/tmp/latticewake-native-build/libarena_simulation.so \
  dotnet run --project tests/gui/Latticewake.Game.Tests/Latticewake.Game.Tests.csproj
```

Coverage: native session lifecycle/restart, v4 semantic-preview cross-session and stale rejection, native seam-preview cancellation, fixed-clock 16/33/100 ms canonical-hash parity using real Wait ticks, presentation-only state invariance, bounded intent queue overflow, real headless smoke journey, and missing-library fail-closed behavior. Native interop tests remain the negative control for deliberately malformed/tampered v4 PODs, which the managed public surface cannot manufacture.
