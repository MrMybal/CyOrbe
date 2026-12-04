---
id: licenses
title: License and components
description: Understand the library license and the scope of optional dependencies.
section: Reference
order: 51
revision: 3
---

## CyOrbe {#cyorbe}

CyOrbe is distributed under the MIT license. Copyright © 2026 MrMybal CyberAlien. The repository's `LICENSE` contains the full terms. Preserve the copyright and permission notice when redistributing covered software.

Core and CAbi link two Cyngine libraries, CySkalyr and CySokl (MIT, same author), and embed no third-party runtime library. The C++ standard library and platform runtime remain subject to their toolchain distribution terms.

## Optional components {#components}

| Component | License | Scope |
| --- | --- | --- |
| CySkalyr 0.11.1 | MIT | Maths (vectors, quaternions, transforms, sectors), required by Core and CAbi |
| CySokl 0.3.1 | MIT | Foundation library used by CySkalyr, required by Core and CAbi |
| CyKive | MIT | Optional persistence, streaming, replication and rollback target |
| CyInsightLib 0.1.1 | MIT | Optional shared tracing runtime; enabled only with `CYORBE_TRACE=ON` |
| CyDoc 0.2.0 | MIT | This documentation reader and its generation tools |
| marked | MIT | Build-time Markdown compilation |
| PrismJS | MIT | Build-time code highlighting |
| esbuild | MIT | Documentation bundle generation |

The manual includes no optional image, video, GIF, mesh, gallery or graph reader. In particular it does not include Three.js. Node.js and documentation generation tools are not ECS runtime requirements.

## Full notices {#notices}

The manual distributes license copies for CyOrbe, CySkalyr, CySokl, CyKive, CyInsightLib, CyDoc, marked, PrismJS and esbuild under `DocData/assets/licenses/`. Keep the notices supplied with any additional components in your own application; this table does not replace their full terms.
