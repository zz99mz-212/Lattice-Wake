# Content package staging

`src/stage.mjs` stages an already-cooked `catalog.receipt.json` and its one
content-addressed LTC1 object for an installed package. It checks regular,
single-link inputs, receipt/object address binding, bounded sizes, and SHA-256;
copies both byte-for-byte into a fresh destination; normalizes mode/timestamps;
and atomically names the finished staging directory. It does not generate
binaries, recook content, or rewrite the receipt, so parent-generation ancestry
and provenance recorded by the cooker remain intact.

Example (a root-owned package command, not executed by this lane):

```sh
node tools/package-content/src/stage.mjs --source build/content --output-dir build/package-stage/content
```
