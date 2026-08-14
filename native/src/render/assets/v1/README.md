# Cooked render asset transport v1

This E1 directory is an owner-authored, presentation-only foundation for one
independently streamable mesh/material unit. It is not the production asset
manifest, an installed-pack scanner, a GPU uploader, a render-graph pass, a
simulation material authority, or evidence of device acceleration.

`cook_mesh_asset_v1` deterministically emits a fixed little-endian container
with seven typed, 16-byte-aligned sections. The header binds the source and
whole-asset SHA-256 digests; every section and virtual texture page has its own
SHA-256 digest. Provenance records the tool ID/version, source URI, license ID,
tool binary digest, settings digest, and canonical source digest. Only raw
RGBA8 pages are admitted in V1, so CPU decode is a bounded copy and there is no
compression expansion. Parser unit limits apply to one streamable artifact,
not to a world, campaign, actor population, or canonical simulation.

The packed output contains:

- 96-byte vertices with four declared dimensional-coordinate semantic
  channels;
- conventional `uint32_t` indices as the required CPU/non-mesh-shader draw
  fallback;
- 80-byte meshlet records with material identity, exact index ranges, LOD,
  sphere/AABB bounds, and geometric error;
- 128-byte metallic-roughness PBR records covering base color, normal,
  occlusion, emissive, transmission, clearcoat, and subsurface flags and
  virtual-page references; and
- 96-byte raw-RGBA8 virtual-page entries with decoded caps and content digests.

`PersistentResidencyPlannerV1` consumes an exact
`PresentationPlanV1`/`AdaptiveQualityReceiptV1` binding. Geometry, texture,
resident-chunk, chunk-size, and per-frame upload limits therefore come from the
adaptive plan. Admission structurally revalidates the LPAL capability/memory
receipts, full adaptive receipt digest, and the live adaptive policy's privately
committed generation/digest. These inputs remain caller-supplied E1 metadata:
there is no trusted hardware authentication authority in this lane. The
planner therefore always emits `gpu_candidate == false`, marks the budget as
an untrusted advisory, and retains the conventional indexed CPU fallback.
There is no callback, identity token, or caller-controlled switch that can
elevate it. Root must integrate a platform-owned opaque LPAL session authority
before a later contract may propose GPU residency or make a trusted/named-
device claim. The planner proposes LOD/pages and
retains a generation-fenced proposal, but allocates no GPU object, performs no
I/O, starts no worker, and cannot mutate gameplay, save, replay, topology,
collision, AI, or physics. Cancellation, stale generations, malformed plans,
and backpressure preserve the previous committed proposal.

The intended next consumers, owned and integrated by root, are a Vulkan v1
conventional indexed draw/upload lane plus scheduler-governed page I/O and
transfer jobs. Those consumers must add scheduler lease receipts, render-graph
resources/passes, persistent LPAL allocations, device-loss recovery, actual
page priority inputs derived from visible ScenePacket identities, and matched
upload/synchronization/frame-tail measurements. This E1 source makes no E2
runtime, E3 device journey, E4 performance, or E5 release claim.

Focused validation is compiled directly because this bounded assignment does
not edit the shared CMake graph. Rollback is deletion of
`render/{assets,materials}/v1` and the matching test directory; no shared ABI,
renderer, backend, manifest, save, replay, or gameplay authority changes.
