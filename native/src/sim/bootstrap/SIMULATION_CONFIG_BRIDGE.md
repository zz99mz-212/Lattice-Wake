# D4 bootstrap to simulation bridge

`D4BootstrapResult` validates and reports the exact admitted content and
climate heads. It now builds a `SimulationConfig::content_setup` fixed image
and `make_d4_bootstrap_simulation` is the in-memory-only hand-off to a live
native `Simulation`. The config has no catalog/manifest ownership: the
catalog identity/control image is copied by value and `D4ClimateSetup` is
deep-copied at construction.

The native setup image is deliberately not smuggled into a seed or generation
field:

```cpp
struct D4ContentSetup {
  uint32_t contract_version;       // starts at 1
  uint64_t catalog_digest;
  uint32_t content_generation;
  uint32_t canonical_bytes;
};
struct SimulationConfig {
  // existing fields unchanged
  D4ContentSetup content_setup;
  D4ClimateSetup climate_setup;
};
```

The simulation constructor validates its generation against
`content_compatibility_generation`, binds the full image (including Q/W/D
entry indices) into the canonical hash, exports it in both the configuration
and redundant environment pins, and clears only caller-owned `climate_setup`
after its existing deep copy. `CanonicalBaseState` is now v4. The C ABI must
append a versioned plain-data equivalent (never native object layout), C# must
pass it unchanged, and durable artifact readers/writers must encode all fields
before content-enabled saves can be release-compatible.

The legacy zero `content_setup` remains intentionally available for baseline
compatibility; any partial/noncanonical setup fails closed before a tick.
