# D5 content overlay v2

This schema describes an authored D5 proposal, not a runtime format. It has no
runtime JSON consumer. The fixed-size `overlay_v2` cooker contract accepts an
overlay only when it pins the exact canonical bytes, digest, and generation of
an already-admitted D4 catalog.

The runtime loader re-decodes canonical little-endian bytes and repeats
admission. It rejects malformed or oversized data, unknown categories,
restricted legacy identities, unresolved references, duplicate stable IDs,
missing accessibility/counterplay/fallback contracts, invalid route or
aftermath bindings, and every parent evidence mismatch.

The proposal uses original Wayfarer, Echo, Route, fountain, and aftermath
terminology. It never becomes simulation, progression, encounter, or
world-generation authority merely by validating as JSON.
