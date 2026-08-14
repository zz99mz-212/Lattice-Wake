# Cooked catalog reader

`read_ltc1` is the bounded native consumer of the source cooker's existing
`LTC1` little-endian canonical bytes. It decodes into local fixed-capacity
candidates, rejects unknown versions/categories/semantic bits, checks counts
before every bounded loop, rejects truncation and trailing data, invokes the
authoritative catalog admission contract, and finally requires exact
byte-for-byte canonical re-encoding and the receipt-supplied FNV identity.
Caller outputs change only after all checks pass.

The reader does not perform file I/O or parse the JSON publication receipt.
The platform/package layer must atomically read `catalog.receipt.json`, verify
the referenced content-addressed object's SHA-256 and size, then pass the
bounded object span here. FNV-1a-64 returned by the reader is the existing
catalog identity aid, not an integrity or signature primitive.
