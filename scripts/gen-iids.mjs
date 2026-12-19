// Generates IID constants for WebView2 interfaces. MinGW ignores DECLSPEC_UUID,
// so we read the UUIDs straight from Microsoft's SDK header.
import fs from 'node:fs';

const headerPath = process.argv[2] || 'third_party/webview2/WebView2.h';
const outPath = process.argv[3] || 'src/platform/webview_iids.h';
const header = fs.readFileSync(headerPath, 'utf8');
const re = /MIDL_INTERFACE\("([0-9a-fA-F-]+)"\)\s*\r?\n\s*(I[A-Za-z0-9_]+)\s*:\s*public\s+[A-Za-z0-9_]+/g;
const out = [];
let m;
while ((m = re.exec(header))) {
  const p = m[1].split('-');
  const tail = p[3] + p[4];
  const bytes = tail.match(/../g).map((b) => '0x' + b).join(', ');
  out.push(`inline constexpr GUID IIDV2_${m[2]} = {0x${p[0]}, 0x${p[1]}, 0x${p[2]}, {${bytes}}};`);
}
const file = [
  '#pragma once',
  '#include <guiddef.h>',
  '// Generated from the WebView2 SDK header. WebView2 uses DECLSPEC_UUID, which MinGW ignores.',
  'namespace hbc_wv {',
  ...out,
  '}',
  '',
].join('\n');
fs.writeFileSync(outPath, file);
console.log(`Generated ${out.length} WebView2 IIDs -> ${outPath}`);
