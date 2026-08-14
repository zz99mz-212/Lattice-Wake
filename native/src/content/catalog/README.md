# Native catalog admission seam

`catalog.hpp` defines a dependency-free C++20 consumer for a bounded
`latticewake/content-catalog/v1` cooked representation.  It does not parse
JSON, execute authored content, publish a C ABI, or own simulation state.
The current D4 JSON and Node validator remain the declarative content
authority; a future cooker must be the sole producer of `CookedCatalog`.

The cooker must preserve stable IDs, origin IDs, typed references, schema and
content generation, parent head/digest, D4 axes/planes, declared resource
budgets, and semantic admission bits.  The loader copies into fixed storage,
sorts identity/category indexes, and becomes immutable after successful
admission.  It is safe for concurrent reads only after the composing runtime
has synchronized publication; it has no callbacks, handles, allocation, or
deallocation contract.

Canonical bytes use an explicit little-endian `LTC1` field sequence, sorted by
stable ID. References are sorted and encoded as typed stable identities, never
as source-order compact indexes. Their FNV-1a-64 digest is an identity aid
only; consumers requiring equality must compare every canonical byte. This
encoding is not a save or replay format and must be versioned independently if
it ever crosses an ABI.

The D4 fixture is source-local test data that maps catalog identities, typed
relations, and source-derived admission predicates only. Its Node diff check
compares every predicate against authored fields before native tests run. It
intentionally has no gameplay effects, AI decisions, weather simulation,
localization strings, or presentation authority.
