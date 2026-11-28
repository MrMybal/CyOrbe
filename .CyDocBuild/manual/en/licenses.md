---
id: licenses
title: License and components
description: Understand the library license and the scope of optional dependencies.
section: Reference
order: 51
revision: 1
---

## CyOrbe {#cyorbe}

CyOrbe is distributed under the MIT license. Copyright © 2026 MrMybal CyberAlien. The repository's `LICENSE` contains the full terms. Preserve the copyright and permission notice when redistributing covered software.

Core and CAbi do not embed third-party runtime libraries. The C++ standard library and platform runtime remain subject to their toolchain distribution terms.

## Optional components {#components}

| Component | License | Scope |
| --- | --- | --- |
| CyKive | MIT | Optional persistence, streaming, replication and rollback target |
| CyDoc 0.2.0 | MIT | This documentation reader and its generation tools |
| marked | MIT | Build-time Markdown compilation |
| PrismJS | MIT | Build-time code highlighting |
| esbuild | MIT | Documentation bundle generation |

The manual includes no optional image, video, GIF, mesh, gallery or graph reader. In particular it does not include Three.js. Node.js and documentation generation tools are not ECS runtime requirements.

## Full notices {#notices}

The manual distributes license copies for CyOrbe, CyKive, CyDoc, marked, PrismJS and esbuild under `DocData/assets/licenses/`. Keep the notices supplied with any additional components in your own application; this table does not replace their full terms.
