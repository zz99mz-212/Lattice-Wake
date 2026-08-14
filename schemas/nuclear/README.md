# Nuclear pack schemas

`isotope-decay-pack-v1.schema.json` describes the offline cooker output. It is
not a runtime save schema and does not authorize any upstream source. Numeric
durations and energies are decimal strings so JSON parsing cannot round a
canonical `DurationV1` or neV field; a future native adapter must range-check
and convert them to the current contract's bounded integer fields.

Every output pack carries incomplete coverage, source/legal/parser/review
receipts, and source-conflict records. Fission is intentionally represented
only as an excluded future distribution lane; this v1 cooker rejects fission
before an output pack is produced.

The public cooker path is proposal-only. Self-hashed JSON is evidence of
integrity, not authority: approved legal/review decisions are accepted only
when a private trusted external-review capability is supplied by a future
integration bridge. No exported constructor or serialized field can mint that
capability. Parser-authored conflicts, including `source=unverified` and
`value=ambiguous`, remain in `conflicts` and keep `unresolved_conflicts` nonzero
until an explicit trusted review resolves them. Each conflict also carries
canonical `opinions` entries so an unverified source label and raw lexical
value cannot be replaced by a derived winner field.
