# Latticewake Licensing

Copyright © 2026 Michael Brian Zimmerman. All rights reserved except where an express license says otherwise.

## Selected licensing model

Latticewake uses a **dual-licensing** model for its rights-cleared source code:

1. **Open-source option — AGPL-3.0-only.** You may use, study, modify, run, and redistribute covered source code under the GNU Affero General Public License, version 3 only, subject to all of its conditions.
2. **Commercial option — separate proprietary agreement.** Organizations that do not want to comply with the AGPL may request a separate written commercial license. Commercial terms may include an upfront fee, annual minimum, per-copy royalty, usage-based fee, revenue share, support arrangement, or a negotiated combination.

The commercial option is an alternative license from the copyright holder. It is **not** an exception automatically granted to everyone, and no proprietary commercial rights are granted merely by reading this file.

Commercial licensing inquiries: **michaelbzimmerman99@gmail.com**

## Why AGPL-3.0-only

AGPL-3.0-only preserves a genuine open-source path while requiring covered modifications used through a network service to be accompanied by an offer of Corresponding Source to remote users. It also applies strong copyleft when covered code is conveyed as part of a combined work.

The project uses **`AGPL-3.0-only`**, not `AGPL-3.0-or-later`. This keeps the public license fixed to the reviewed version instead of automatically adopting unknown future revisions.

The AGPL option does **not** require royalties or revenue sharing. A party may use the code commercially under the AGPL if it fully complies with that license. Revenue is created when a party chooses a separately negotiated commercial license to keep a covered product or service proprietary, to obtain different distribution rights, or to receive commercial warranties, support, indemnities, or other negotiated benefits.

## Scope of the AGPL option

Unless a more specific notice applies, the AGPL option is intended to cover **rights-cleared software source code** authored for Latticewake and included in the clean public source tree.

Every covered source file should use the following header, adapted to the file's comment syntax:

```text
SPDX-FileCopyrightText: 2026 Michael Brian Zimmerman
SPDX-License-Identifier: AGPL-3.0-only
```

A directory-level license notice may be used where file-level headers are impractical, but explicit file-level identification is preferred.

## Materials not automatically licensed under the AGPL

The AGPL code license does not automatically grant rights in the following material unless a specific file or directory expressly says otherwise:

- the **Latticewake** name, logos, trade dress, domain names, or other brand identifiers;
- game lore, story, dialogue, characters, factions, worldbuilding, narrative expression, and scripts;
- artwork, concept art, textures, 3D models, rigs, animation, cinematics, maps, user-interface art, and visual assets;
- music, sound effects, recordings, voices, performances, and audio assets;
- whitepapers, research papers, design documents, marketing materials, screenshots, trailers, and press assets;
- fonts, datasets, model weights, training data, third-party code, third-party media, and other separately sourced materials;
- private, quarantined, historical, experimental, or not-yet-cleared files that are not part of the clean public export.

Those materials remain **All Rights Reserved** unless accompanied by a separate express license. See `LICENSE-ASSETS.md`.

## Commercial licensing is generally appropriate when

A separate commercial license should be discussed when a person or organization wants to:

- distribute a closed-source product incorporating or forming a combined work with covered code;
- ship a proprietary game, engine, SDK, appliance, console build, OEM product, or embedded product using covered code;
- operate a modified hosted service without providing the AGPL-required source offer to remote users;
- redistribute covered technology under terms that add restrictions inconsistent with the AGPL;
- receive a negotiated patent license, warranty, support commitment, service-level commitment, indemnity, certification, or private development arrangement;
- license proprietary Latticewake assets, lore, documentation, trademarks, or content that is outside the AGPL code grant.

Internal use of unmodified or privately modified AGPL code may already be permitted by the AGPL. A commercial license is not required merely because the user is a business; it is required when the desired rights or confidentiality are incompatible with the AGPL option.

## Revenue-sharing policy

Revenue sharing is established only in a signed commercial agreement. The project owner's preferred commercial structures may include:

- a percentage of defined **Net Product Revenue**;
- a per-copy or per-seat royalty;
- a percentage of hosted-service revenue attributable to the licensed technology;
- a minimum annual guarantee credited against royalties;
- an upfront source or field-of-use license fee plus a lower ongoing royalty;
- a publishing, co-development, or platform partnership with milestone payments and downstream participation.

No revenue-share percentage is imposed on AGPL users, and no unsigned repository notice creates a payment obligation. A commercial agreement is supplied privately for a specific transaction only after ownership, scope, economics, and legal terms are reviewed.

## Contributions and continued dual licensing

The project cannot reliably offer commercial licenses for third-party contributions unless it receives sufficient rights from each contributor. Therefore, substantive contributions should be accepted only after the contributor agrees to the project Contributor License Agreement in `CONTRIBUTOR-LICENSE-AGREEMENT.md`.

The CLA is intended to let contributors retain copyright while granting the project owner the rights needed to:

- publish the contribution under AGPL-3.0-only;
- include it in proprietary commercial releases;
- sublicense it to commercial partners;
- enforce the applicable licenses; and
- continue the dual-licensing model as the project evolves.

A Developer Certificate of Origin alone is not a substitute for these relicensing rights.

## Third-party dependencies

Third-party components remain governed by their own licenses. A commercial Latticewake license cannot grant rights that Michael Brian Zimmerman does not own or control. Before any commercial release, every dependency, asset, dataset, model, weight, codec, font, recording, and toolchain component must be identified and reviewed for compatibility with both the AGPL public branch and the intended commercial branch.

## Trademarks and attribution

No license in the repository grants permission to use the Latticewake name, logos, or branding in a way that suggests sponsorship, endorsement, origin, or an official release. Truthful nominative references are not prohibited where applicable law permits them.

A commercial agreement may grant limited brand or attribution rights. Forks should use a clearly different name and presentation unless written trademark permission is obtained.

## Clean-export boundary

Licensing applies only to material that the copyright holder has the right to license. The presence of a file in a private, historical, or mixed working tree is not proof of redistribution clearance. Files with unknown, conflicting, or incomplete provenance should remain quarantined until reviewed and expressly admitted into the public tree.

## No legal advice

This repository package records the project owner's intended licensing structure. Commercial agreements, contributor workflows, patent strategy, trademark protection, copyright registration, platform distribution, and international enforcement should be reviewed by qualified counsel before material reliance or execution.
