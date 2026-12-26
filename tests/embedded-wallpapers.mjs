import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';

const exe = readFileSync(process.argv[2]);
const root = new URL('../web/', import.meta.url);
const files = readdirSync(new URL('assets/backgrounds/', root)).filter(f => f.endsWith('.svg'));
assert.ok(files.length >= 11);
for (const path of ['js/pages/appearance.js', ...files.map(f => `assets/backgrounds/${f}`)]) {
  const bytes = readFileSync(new URL(path, root));
  assert.ok(bytes.length > 0 && exe.includes(bytes), `Not embedded: ${path}`);
}
console.log(`PASS: appearance selector and ${files.length} wallpapers embedded in EXE`);
