# Runtime content receipt loader

`load_catalog_receipt` is the installed-product boundary for the immutable
LTC1 publication made by `tools/content-cooker`. It is deliberately a
consumer: it neither interprets authored gameplay JSON nor creates catalog
state. On Linux it walks an absolute package root with descriptor-relative
`openat`, `O_NOFOLLOW`, and `O_NONBLOCK`; accepts only non-writable,
single-link regular receipt/object files; bounds the receipt to 64 KiB and the
object to the catalog's existing 64 KiB limit; then verifies the receipt's
strict fields, object content-address, SHA-256, byte count, and FNV identity
before calling `read_ltc1`.

The SHA-256 implementation is a small original, fixed-buffer implementation
of the algorithm specified by FIPS PUB 180-4, §6.2.2. It is used only for
package integrity binding; `read_ltc1` and catalog admission remain the
authority for catalog semantics. No external crypto component is imported.

Failure is fail-closed and leaves the caller's catalog outputs untouched.
Linux is the implemented platform. Other platforms return
`UnsupportedPlatform` until they receive an equivalent handle-based boundary.
