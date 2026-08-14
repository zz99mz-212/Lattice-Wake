# Managed artifact-file diagnostic boundary

`NativeArtifactFileJourney` can copy a native v5 resumable save or replay to an
explicit, existing directory. It accepts a single leaf name only, rejects
visible symbolic links/reparse points, caps the opaque bytes at `8 MiB + 256`,
writes through a same-directory temporary file with `Flush(true)`, and retains
the previous destination at `<file>.previous` before BCL replacement.

This is a diagnostic player/tool journey, not the shipped durable-save store.
The BCL has no contract here for native `persistence::atomic_store`'s verified
artifact protocol, directory synchronization, safe descriptor-relative entry
handling, link-race resistance, intent journal, or crash recovery. Do not
upgrade the receipt into an atomic-durability claim. A production durable-save
consumer needs a versioned native bridge to `persistence::atomic_store`.

CLI usage has no default write location:

```text
Latticewake.Game --artifact-directory /explicit/existing/dir --export-resumable slot.lwrs
Latticewake.Game --artifact-directory /explicit/existing/dir --load-resumable slot.lwrs
Latticewake.Game --artifact-directory /explicit/existing/dir --export-replay match.lwrp
```

The replay export is native-owned evidence only. Playback/import is deliberately
unavailable until a separate versioned native replay-player contract exists.
