# Latticewake whitepaper

This directory contains an original, source-authored product and technical
whitepaper. The editable authority is edition 0.2 (14 August 2026); it
reconciles the current Goal charter, the prompt-to-charter working record, and
the dated evidence snapshot. It uses no external images; the diagrams are
written directly in TikZ.

Build from this directory with:

```sh
env SOURCE_DATE_EPOCH=1786665600 FORCE_SOURCE_DATE=1 \
  latexmk -lualatex -interaction=nonstopmode -halt-on-error \
  latticewake-whitepaper.tex
```

The fixed epoch is 00:00:00 UTC on the edition date. Keep it unchanged for
edition 0.2 so independent clean builds receive identical PDF metadata and
bytes; advance it only with a dated whitepaper edition.

Clean generated files with:

```sh
latexmk -c latticewake-whitepaper.tex
```

The TeX source is the editable authority; the PDF is a derived internal
vision artifact until the release gates below are satisfied. The PDF may lag
the TeX source after a textual reconciliation and must be rebuilt and
digest-bound before any external use.

Before external use, recheck current-status statements against source and
dated test results, bind the exact PDF digest to the validated clean-export and
provenance receipts, complete the applicable accessibility and public-identity
review, and obtain product-owner plus games/IP counsel approval for the exact
artifact and intended audience/territories.
