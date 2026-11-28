import { readFileSync, copyFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';

const workspace = dirname(fileURLToPath(import.meta.url));
const [command = 'build', cydocArgument] = process.argv.slice(2);
if (!['build', 'check'].includes(command)) throw new Error('Use build or check.');
const root = resolve(cydocArgument || process.env.CYDOC_ROOT || resolve(workspace, 'node_modules/cydoc'));
const pkg = JSON.parse(readFileSync(resolve(root, 'package.json'), 'utf8'));
if (pkg.name !== 'cydoc' || pkg.version !== '0.2.0') {
  throw new Error('This manual requires the official CyDoc 0.2.0 built checkout or local package.');
}
const result = spawnSync(process.execPath, [resolve(root, 'tools/cli.mjs'), command,
  resolve(workspace, 'cydoc.config.json')], { cwd: workspace, stdio: 'inherit' });
if (result.error) throw result.error;
if (result.status === 0) {
  copyFileSync(resolve(workspace, 'reader.html'), resolve(workspace, '../Documentation/Documentation.html'));
}
process.exitCode = result.status ?? 1;
