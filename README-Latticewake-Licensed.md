# Latticewake

> **Dimensional Survival Action-Strategy**  
> *A universe in disagreement with its own history. A player who can cross the seams. Every route is a promise—and every promise has a consequence.*

![Project Status](https://img.shields.io/badge/status-active%20R%26D-orange)
![Release Status](https://img.shields.io/badge/release-not%20release--ready-red)
![Design](https://img.shields.io/badge/design-offline--first-blue)
![Open Source License](https://img.shields.io/badge/code-AGPL--3.0--only-blue)
![Commercial License](https://img.shields.io/badge/commercial%20license-available-green)

> [!IMPORTANT]
> **Latticewake is an active research-and-development project.** The architecture, gameplay systems, tools, content, performance targets, licensing boundaries, and public build process are still being developed and validated. This repository should not be represented as a finished game, a release candidate, or proof that every system described in the whitepapers is currently playable.

## Overview

**Latticewake** is an offline-first, single-player survival action-strategy game built around a difficult design challenge: making higher-dimensional space understandable, tactical, and emotionally consequential through a truthful 3D player view.

The player is a **Wayfarer**—a route navigator capable of crossing axial folds that ordinary travelers cannot survive. Expeditions begin at fountain safeholds, move through sparse multidimensional world lattices, and force the player to weigh route cost, arrival time, uncertainty, threats, survival resources, and long-term consequences.

A route is never intended to be a cosmetic teleport effect. Opening one path may rescue a settlement while exposing it to invasion. Closing another may contain a threat while stranding an ally. Time may advance at different rates across a seam. The universe remembers what the player changed.

The long-term design grows from **D4 to D12**, teaching one new operational idea at each dimensional tier rather than giving the player twelve movement keys or asking them to interpret an incomprehensible hypervolume.

## The Near-Term Goal

The immediate objective is **not** to claim a complete twelve-dimensional campaign.

The next meaningful milestone is one complete, comprehensible, recoverable **D4 expedition** containing the playable spine:

- one seed-pinned world;
- one meaningful hidden-axis route and one exact inverse route;
- readable movement, combat, damage, recovery, and ability use;
- one fountain safehold;
- one bounded Echo policy and a rival or allied champion encounter;
- one boss-anchor phase;
- one causal delay with a visible consequence;
- save, cold load, deterministic replay, and failure recovery;
- a player-facing 3D presentation that teaches the fourth axis without developer overlays.

Everything broader should build on evidence from that playable spine.

## Core Player Experience

A typical expedition is intended to follow this rhythm:

1. **Prepare at a fountain** — choose a Wayfarer, field supplies, route instruments, and objectives.
2. **Read the lattice** — interpret visible geometry, hidden-axis contours, time rates, route costs, threats, and uncertainty.
3. **Preview before committing** — inspect destination, arrival timing, energy cost, return policy, and known risk.
4. **Cross a lawful fold** — transit changes canonical position; the player cannot act from both endpoints.
5. **Survive the encounter** — movement, abilities, wounds, supplies, stability, and proper time interact.
6. **Make a consequential choice** — rescue, contain, reconcile, abandon, repair, expose, or close.
7. **Return and bank progress** — the campaign preserves changes, obligations, relationships, injuries, and causal debt.
8. **Resume exactly** — cold load and replay should reconstruct the same authoritative universe state.

## What Makes Latticewake Different

### Higher-dimensional play as a learnable language

The simulation may contain four through twelve spatial axes, while the player receives a bounded and truthful 3D observation. Hidden dimensions remain inspectable through coordinate-plane cues, route ribbons, previews, labels, sound, text, and accessible alternatives.

### One universe authority

Simulation, presentation, AI, saves, tools, and optional networking are not allowed to become competing versions of reality. Only the canonical Universe and Simulation commit gameplay state.

### Persistent causality

Events have predecessors, lawful arrival times, and durable consequences. Narrative systems may select among admissible possibilities, but they should not retroactively invent facts or silently rewrite committed history.

### Bounded AI

AI actors receive limited observations and propose legal intents. They do not receive omniscience, free resources, impossible transit, or direct access to canonical mutation. Deterministic fallback behavior remains available when a learned policy is missing, late, invalid, or removed.

### Sparse scale instead of dense hypervolumes

The runtime is designed to store active nodes, edges, actors, seams, fields, and metadata—not a densely allocated twelve-dimensional volume. Higher-dimensional scale is approached through sparse topology, paging, streaming, dormancy, and bounded working sets.

### Offline-first ownership

The intended core experience does not require mandatory telemetry, an account, cloud saves, hosted inference, or a live-service backend. Optional consumers must fail without changing the campaign's canonical rules.

## Technical Direction

```text
                         Canonical Universe + Simulation
                  topology • time • causality • actors • laws
                                      |
             +------------------------+------------------------+
             |                        |                        |
      immutable snapshots      admitted commands       durable artifacts
             |                        |                        |
     +-------+-------+        +-------+-------+        +-------+-------+
     |       |       |        |               |        |               |
   3D UI   Render  Audio    Player         Bounded   Save/Replay   Migration
                            intents            AI

Only the canonical simulation publishes gameplay state.
Every other system is a bounded consumer, proposer, or durable record.
```

The intended implementation direction includes:

- a deterministic fixed-tick native simulation;
- C and C++ for the Universe, simulation, platform-sensitive runtime, rendering, and performance-critical systems;
- a versioned C ABI with explicit ownership, sizes, lifetimes, errors, and capability negotiation;
- C# for the desktop application, controls, accessibility, presentation composition, diagnostics, and authoring tools;
- a scalar CPU path as the correctness baseline;
- optional SIMD, parallel, Fortran, Vulkan, SPIR-V, GPU, and codec paths only after parity, recovery, and total-path benefit are demonstrated;
- content-addressed saves, checkpoints, replays, migration records, and evidence receipts;
- governed procedural generation that proposes content but does not become a second source of truth.

## Research Foundation: The Unified Universe Tesseract

Latticewake is also an interactive implementation archetype for the **Unified Universe Tesseract**, an authority-preserving framework for sparse, adaptive, multi-world systems.

The framework separates:

- one identity-bearing **Universe Root**;
- bounded child worlds with narrower capabilities;
- deterministic canonical transitions;
- sparse materialization and paged working sets;
- read-only projections with declared information loss;
- durable, content-addressed checkpoints and receipts;
- CPU-reference behavior before optional acceleration;
- separate context, fact, route, training, and promotion authority.

In Latticewake, the dimensions are literal spatial axes with gameplay meaning. In the broader framework, dimensions are operational coordinates and may represent partitioning, hierarchy, routing, locality, refinement, or another explicitly declared role.

> [!NOTE]
> The Unified Universe Tesseract is presented as a **conditional software-systems theorem under explicit axioms**. It is not a claim that the software proves physical cosmology, consciousness, theology, or fundamental physics.

## Current R&D Posture

The August 14, 2026 evidence snapshot describes meaningful but bounded D4–D6 implementation evidence. It does **not** describe a finished game.

| Area | Current posture |
|---|---|
| D4 | Foundations and bounded integrated paths exist; the complete human-equivalent D4 player journey remains the primary milestone. |
| D5 | A bounded campaign-continuity and deception/revelation slice has native and managed evidence. It is not a complete D5 campaign. |
| D6 | Semantic topology, route selection, timing, energy debit, cutover, export, cold import, and replay-oriented durability have bounded evidence. Broad combat and survival systems remain open. |
| D7 | Focused topology and changing-cutset work exists as an early native prototype. It is not a complete player-facing tier. |
| D7–D12 | These remain design commitments and later gates, not claims of completed playable campaigns. |
| Rendering | CPU/Vulkan parity work exists for a bounded fixture, but GPU-primary production performance and high-fidelity presentation are not yet established. |
| AI and generation | Contracts, proposals, synthetic fixtures, and deterministic fallbacks exist in bounded areas. No universal trained production model is claimed. |
| Release | No release-ready package, complete campaign, final asset catalog, legal clearance, or Steam release is claimed here. |

Repository state may move ahead of or differ from a dated whitepaper snapshot. Tagged releases, test receipts, and exact source revisions should be treated as the controlling evidence for any future claim.

## What This Repository Is Not

This repository is not presently represented as:

- a finished or fully playable game;
- a complete D4–D12 campaign;
- a shipping declaration or release candidate;
- a prospectus or guaranteed investment outcome;
- proof of physical cosmology or a universal physics simulator;
- proof of production GPU advantage merely because a GPU path exists;
- proof that generated content is automatically original, lawful, balanced, or approved;
- safety certification for robotics, vehicles, drones, infrastructure, medicine, or other high-consequence systems.

## Development Priorities

The current dependency order is intentionally conservative:

1. Complete the D4 playable spine.
2. Prove save, cold-load, replay, corruption handling, migration, and rollback.
3. Establish a coherent original world with one polished faction conflict, champion identity, Echo doctrine, boss consequence, and seasonal law.
4. Validate accessibility and comprehension with real player journeys.
5. Measure consumer hardware behavior and preserve identical campaign semantics across quality tiers.
6. Demonstrate that procedural tools improve accepted content quality or authoring time without surrendering determinism, provenance, or human review.
7. Add one operational mechanic and an ablation/comprehension gate for each higher-dimensional tier.
8. Produce reproducible Windows and Linux packages before making a release claim.

## Documentation

The primary project documents are:

- [`latticewake-whitepaper.pdf`](./latticewake-whitepaper.pdf) — product vision, gameplay systems, technical architecture, evidence posture, risks, and production roadmap.
- [`main.pdf`](./main.pdf) — the Unified Universe Tesseract framework, authority-preserving sparse composition theorem, evidence model, lifecycle, adoption blueprint, and future capability boundaries.

File names may change as the repository is organized. The documents themselves should remain versioned and dated so claims can be traced to a specific evidence snapshot.

## Building and Running

Public build and run instructions will be documented only after the clean source export, dependency manifest, platform configuration, and reproducible build path are stable enough to support outside contributors.

Until then:

- do not assume an undocumented command is supported;
- do not treat a passing local fixture as a packaged player journey;
- check repository issues, release notes, and platform-specific documentation for the current supported path;
- report the exact operating system, compiler, hardware, revision, command, and terminal output when opening a build issue.

## Contributing

Collaboration is welcome, especially from contributors interested in:

- deterministic simulation and replay;
- sparse graph and higher-dimensional topology;
- C, C++, C#, ABI design, and cross-language durability;
- Vulkan, SPIR-V, rendering, animation, audio, and accessible presentation;
- procedural world generation, constraint solving, and content admission;
- bounded game AI, self-play, quality-diversity search, and deterministic fallbacks;
- save migration, fuzzing, hostile-input handling, fault injection, and reproducible builds;
- game design, level design, narrative systems, technical art, sound, music, and user research;
- accessibility testing and teaching complex spatial mechanics through ordinary controls.

Before submitting a major pull request, open an issue or discussion describing:

1. the problem being solved;
2. which authority owns the affected state;
3. the deterministic reference behavior;
4. resource and failure bounds;
5. tests, negative controls, and rollback;
6. any third-party code, data, model, media, or licensing implications.

Contributions should not introduce a second canonical universe, hidden online dependency, mandatory hosted model, unbounded work queue, unverifiable generated asset, or gameplay rule that exists only in presentation code.

## Open-Source and Commercial Direction

The intended direction is an open-source public repository supporting collaborative R&D, followed by a real commercial game release only after the playable, legal, performance, accessibility, packaging, and distribution gates are met.

The open-source technology and the eventual commercial product are related but not interchangeable. A source snapshot is not automatically a finished retail build, and a future store release may include separately governed assets, content, trademarks, packaging, or distribution terms.

## Partnerships, Investment, and Research Collaboration

Latticewake is seeking serious collaborators who understand that the project must prove the playable spine before financing breadth.

Relevant conversations may include:

- open-source engineering and maintainership;
- game development, design, art, audio, and accessibility;
- research collaboration around deterministic sparse multidimensional systems;
- publishing, production, and platform partnerships;
- investment tied to falsifiable technical and player-experience milestones.

**Contact:** [michaelbzimmerman99@gmail.com](mailto:michaelbzimmerman99@gmail.com)

## License and Rights

Latticewake uses a **dual-licensing model** for rights-cleared source code:

1. **AGPL-3.0-only** for the open-source public branch; or
2. a **separate proprietary commercial license** for organizations that need closed-source distribution, proprietary embedding, alternative hosted-service terms, commercial support, asset rights, or other negotiated permissions.

Commercial agreements may include an upfront fee, per-copy royalty, annual minimum, usage fee, or **revenue share**. The AGPL branch itself does not impose royalties: a commercial user may choose it by fully complying with its source and copyleft obligations. A separate signed commercial agreement is the path for proprietary use and negotiated revenue participation.

Commercial licensing inquiries: **[michaelbzimmerman99@gmail.com](mailto:michaelbzimmerman99@gmail.com)**

See:

- [`LICENSE`](./LICENSE) — the unmodified GNU Affero General Public License v3.0 text;
- [`LICENSING.md`](./LICENSING.md) — dual-license structure, scope, exclusions, and commercial-use guidance;
- [`COMMERCIAL-LICENSING.md`](./COMMERCIAL-LICENSING.md) — commercial licensing and revenue-sharing process;
- [`LICENSE-ASSETS.md`](./LICENSE-ASSETS.md) — All Rights Reserved notice for non-code assets, content, documents, and branding;
- [`CONTRIBUTOR-LICENSE-AGREEMENT.md`](./CONTRIBUTOR-LICENSE-AGREEMENT.md) — contributor rights needed to preserve dual licensing; and
- [`THIRD_PARTY_NOTICES.md`](./THIRD_PARTY_NOTICES.md) — dependency, provenance, and third-party license inventory to complete before release.

The AGPL option is intended only for rights-cleared source code in the clean public tree. Unless expressly licensed otherwise, the Latticewake name and logos, characters, lore, narrative content, artwork, models, animation, audio, music, cinematics, whitepapers, marketing materials, datasets, model weights, fonts, and third-party material are not included in the AGPL code grant.

Until clean-export and provenance review are complete:

- do not assume that every file in a mixed or historical working tree is cleared for redistribution;
- third-party dependencies and contributions remain subject to their own licenses and permissions;
- substantive outside contributions should not be merged without the contributor agreement needed for continued AGPL and commercial relicensing;
- a future Steam or other commercial build may combine commercially licensed code with separately governed proprietary assets, content, branding, packaging, and platform terms.

## Project Disclaimer

Latticewake is experimental software and creative work in active development. Features may be incomplete, removed, redesigned, or rejected when player testing, correctness, provenance, accessibility, performance, legal review, or production evidence does not support them.

The project advances by making narrow claims, attaching evidence to those claims, preserving explicit fallbacks, and refusing to turn design targets into release facts.

---

**Created by Michael Brian Zimmerman**  
**Contact:** [michaelbzimmerman99@gmail.com](mailto:michaelbzimmerman99@gmail.com)
