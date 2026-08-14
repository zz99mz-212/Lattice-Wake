# RGBA capture analysis v1

This bounded scalar analyzer consumes caller-owned RGBA bytes and exact source,
projection, renderer, camera and quality identities. It publishes a pointer-free
pixel-health receipt only after buffer shape, expected hash, alpha,
accessibility-equivalent and cancellation checks pass.

The receipt covers exposure distribution, clipping, contrast, blank/background
occupancy and UI-safe-region occupancy through 1280×720. It performs no I/O or
allocation and cannot prove actor/object identity, depth, occlusion, topology,
semantic visibility, temporal stability or marketing eligibility. Those claims
require separate depth, object-ID, visibility and accessibility attachments
bound to a real runtime/package capture.
