# Tesseract Observatory

A pair of self-contained, educational visualizers for the New Horizons
Tesseract program and its mathematically accurate four-dimensional foundation.

## Start here: Tesseract Universe architecture

Open `universe-architecture.html` for the flagship, audience-aware explanation
of the Plan 142 direction. It presents Universe Tesseract as the target
canonical root, with the renamed Code World Model mounted as the software
DomainWorld rather than treated as the Universe itself. The permanent status
rail keeps that target distinct from the current legacy UWM runtime and its
unearned authority cutover.

The experience includes a sparse D4–D24 topology lab, direct access to every
coordinate plane, governed DomainWorld hierarchy, bounded delta rendering,
payload inspection, an illustrative CPU/PAL/HPC and memory/I/O simulator,
performance kill criteria, New Horizons capability education, and a sourced
`$600B+` adjacent-market thesis that is explicitly not product TAM or guidance.

The experience labels current runtime, target architecture, synthetic examples,
and research theses separately. It is an offline educational projection, not a
live runtime consumer, benchmark, market forecast, or promotion receipt.

`universe-architecture-preview.png` is a desktop reference capture of the page.

## Exact Q4 geometry lab

Open `index.html` for the focused WebGL 2 laboratory for a mathematically exact
four-dimensional tesseract (4-cube).

## Run it

Open either HTML file directly in a current desktop or mobile browser. No
server, package manager, internet connection, framework, or asset download is
required.

For local development, an optional static server also works:

```bash
python3 -m http.server 8080 --directory .
```

Then visit:

- `http://localhost:8080/universe-architecture.html` for the flagship explainer.
- `http://localhost:8080/index.html` for the exact Q4 geometry lab.

## What is mathematically exact

- The 16 vertices are all sign combinations `(±1, ±1, ±1, ±1)`.
- The 32 edges connect vertices differing in exactly one coordinate.
- The 24 square faces are generated from all choices of two varying coordinates and two fixed coordinates.
- The eight cubic boundary cells are selected by fixing one coordinate to `+1` or `-1`.
- Six independent 4D rotation planes are supported: `XY`, `XZ`, `XW`, `YZ`, `YW`, and `ZW`.
- The perspective projection is `p3 = (x, y, z) * d4 / (d4 - w)` after 4D rotation.
- The cross-section `w = c`, for `-1 <= c <= 1`, is computed as an embedded cube and passed through the same rotation and projection pipeline.

Glow, color, tube thickness, and face transparency are explanatory rendering choices rather than physical properties of a tesseract.

## Controls

- Drag: orbit the 3D camera around the projected object.
- Mouse wheel or two-finger pinch: zoom.
- Space: pause or resume.
- R: reset.
- F: toggle square-face membranes.
- T: open the guided tour.
- Hover a vertex: inspect its exact original coordinates and transformed W value.

The panel includes presets, all six angular velocities, a manual plane scrubber, cell highlighting, a true 3D cross-section, 4D projection distance, 3D field of view, and a quality governor.

## Complexity and device profile

The geometry stage is linear in the fixed topology:

```text
O(V + E + F), where V = 16, E = 32, F = 24
```

The implementation reuses typed arrays, rotates each vertex once per frame, expands edges on the GPU with instancing, and creates glow with a second fixed-cost geometry pass rather than a full-screen blur. Adaptive mode adjusts only internal pixel density when frame rate falls; it never changes the mathematics.

## Browser requirement

WebGL 2 with hardware acceleration. Current Chrome, Edge, Firefox, and Safari are appropriate.
