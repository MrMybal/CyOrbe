# CyOrbe documentation sources

The human manual is generated with **CyDoc 0.2.0** and Node.js 22+. Source pages live in `manual/en/` and `manual/fr/`; English is the default language. Keep page IDs, explicit anchors and revision coverage consistent across both languages.

Use a built checkout of [the official CyDoc project](https://github.com/MrMybal/CyDoc), with its `package.json` declaring version `0.2.0`, or install its locally built package under this workspace. CyDoc 0.2.0 is not distributed through the npm registry. In that checkout, run `npm ci` and `npm run build` first.

From the repository root, substitute the actual checkout directory:

```sh
node .CyDocBuild/build.mjs build /path/to/CyDoc
node .CyDocBuild/build.mjs check /path/to/CyDoc
```

The script verifies the exact version before invoking the CLI, then copies the application-owned `reader.html` shell. This preserves the native CyDoc reader while setting CyOrbe's title, description and default document language. Alternatively, set `CYDOC_ROOT` or install the official local archive into `.CyDocBuild/node_modules/cydoc`. Both commands regenerate `Documentation/`; edit sources, never generated bundles. Distribute the complete generated directory. Open `Documentation/Documentation.html` locally and check both languages, navigation, anchors, search, narrow layouts and keyboard controls.

Private working notes and screenshots belong in ignored `internal/`, outside the manual content. Existing technical Markdown under `docs/` remains available; validation reports and development plans are not imported into the human manual.
