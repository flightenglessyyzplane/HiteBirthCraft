// Run with `node tests/home-layout.mjs <path-to-chrome-or-edge>`.
// Render both launcher states in a disposable headless browser, with no live bridge.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, writeFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import assert from 'node:assert/strict';

globalThis.window = { addEventListener() {} };
globalThis.document = { addEventListener() {}, documentElement: {} };
const { default: home } = await import('../web/js/pages/home.js');
const { state, bootSettingsDefaults } = await import('../web/js/store.js');
const { LANGS, setLang } = await import('../web/js/i18n.js');
state.settings = bootSettingsDefaults();
const ctx = { pickInstance: () => '9', instanceById: id => state.boot.instances.find(x => x.id === id), backgroundUrlFor: () => '' };
const samples = [];
for (const { code } of LANGS) {
  setLang(code); state.lang = code;
  state.boot.javas = [{ vendor: 'Eclipse Adoptium OpenJDK HotSpot Runtime Environment', major: 21, path: 'java.exe' }];
  state.boot.instances = [];
  samples.push({ code, html: home.render(ctx), mode: 'new' });
  state.boot.instances = Array.from({ length: 10 }, (_, i) => ({ id: String(i), name: `${i} · Long instance name - ${'A'.repeat(36)}`, versionId: '1.21.1', gameDir: `D:\\${'example'.repeat(16)}\\.minecraft`, loader: {type:'vanilla'} }));
  samples.push({ code, html: home.render(ctx), mode: 'existing' });
}
function measure(samples) {
  const errors = [], example = {};
  const page = document.querySelector('.page');
  let runs = 0;
  for (const { code, html, mode } of samples) {
    page.innerHTML = html;
    for (const density of ['compact', 'comfortable']) {
      document.documentElement.dataset.density = density;
      for (const width of [380, 460, 600, 620, 720, 839, 840, 959, 960, 1120, 1420]) {
        page.style.width = `${width}px`;
        runs++;
        const fail = reason => errors.push(`${mode} ${code} ${width} ${density}: ${reason}`);
        // The decorative .hero-bg is intentionally oversized and clipped. Measure its foreground instead.
        for (const el of [page, ...page.querySelectorAll('.hero-inner, .hero-top, .hero-switch, .hero-main, .hero-foot, .home-tool, .ht-actions, .ht-mem, .home-side > .card, .quick-btn, .step-tile, .action-tile, .stat-card')]) {
          if (el.scrollWidth > el.clientWidth + 1) fail(`overflow ${el.className} by ${el.scrollWidth-el.clientWidth}`);
        }
        const boxes = [...page.children].map(x => x.getBoundingClientRect());
        const gap = Math.min(...boxes.slice(1).map((box, i) => box.top - boxes[i].bottom));
        if (gap < (density === 'compact' ? 20 : 26) - 0.5) fail(`section gap ${gap}`);
        for (const group of page.querySelectorAll('.steps-wide,.home-tools,.stats-row,.hero-switch,.quick-grid,.action-tiles,.home-side,.recent-list')) {
          const rects = [...group.children].map(x => x.getBoundingClientRect());
          for (const [i,a] of rects.entries()) for (const b of rects.slice(i+1)) {
            if (Math.max(b.left-a.right, a.left-b.right, b.top-a.bottom, a.top-b.bottom) < 9.5) fail(`adjacent ${group.className}`);
          }
        }
        const columns = selector => getComputedStyle(page.querySelector(selector)).gridTemplateColumns.split(' ').length;
        if (columns('.home-tools') !== (width < 620 ? 1 : width < 960 ? 2 : 3)) fail('tool columns');
        if (mode === 'new' && columns('.steps-wide') !== (width < 620 ? 1 : 3)) fail('intro columns');
        if (mode === 'existing' && !page.querySelector('.hero-pick.active[data-id="9"]')) fail('active tab not shown');
        example[density] = gap;
      }
    }
  }
  document.body.textContent = JSON.stringify({ runs, gap: example, failures: errors.length, errors: errors.slice(0,12) });
}
const css = ['base', 'pages'].map(n => readFileSync(new URL(`../web/css/${n}.css`, import.meta.url), 'utf8')).join('\n');
const dir = mkdtempSync(join(tmpdir(), 'hbc-home-test-'));
try {
  const file = join(dir, 'layout.html');
  writeFileSync(file, `<!DOCTYPE html><meta charset="utf-8"><style>${css} * { animation:none!important; transition:none!important; }</style><body><div class="page" data-page="home"></div><script>(${measure})(${JSON.stringify(samples)})</script>`);
  const output = execFileSync(process.argv[2], ['--headless', '--no-first-run', '--disable-background-networking', '--disable-extensions', `--user-data-dir=${join(dir,'profile')}`, '--dump-dom', pathToFileURL(file).href], { encoding:'utf8', timeout:45000, maxBuffer:4000000 });
  const result = JSON.parse(output.match(/<body>(\{.*\})<\/body>/)?.[1] || 'null');
  assert.ok(result, 'Browser did not complete layout checks');
  console.log(result);
  assert.equal(result.failures, 0);
} finally { rmSync(dir, { recursive:true, force:true, maxRetries:3 }); }
