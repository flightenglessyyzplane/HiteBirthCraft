// Render without a WebView or access to accounts, network, clipboard or media players.
import assert from 'node:assert/strict';
import fs from 'node:fs';
globalThis.window = { addEventListener() {} };
Object.defineProperty(globalThis, 'localStorage', { value: { getItem() {}, setItem() {} } });
globalThis.document = { addEventListener() {}, documentElement: {}, querySelector() { return null; } };
const { PAGES } = await import('../web/js/pages/index.js');
const { state, bootSettingsDefaults } = await import('../web/js/store.js');
const { LANGS, setLang, t } = await import('../web/js/i18n.js');
const ctx = { backgroundUrlFor: () => '', renderMain() {}, async persistSettings(patch) { Object.assign(state.settings, patch); } };
state.settings = bootSettingsDefaults();
for (const { code } of LANGS) {
  setLang(code);
  state.lang = code;
  const html = PAGES.servers.render(ctx);
  assert.ok(html.includes(t('nav.servers')) && t('nav.servers') !== 'nav.servers');
  assert.equal((html.match(/type="checkbox"/g) || []).length, 2);
  assert.doesNotMatch(html, /type="checkbox"[^>]*checked/);
  assert.match(html, /value="false" checked/);
  let denied = false;
  await PAGES.servers.actions['srv.create']({ toast(type) { denied = type === 'error'; } });
  assert.ok(denied);
  for (const value of ['dark', 'light', 'system', 'fresh', 'cyberpunk', 'blossom']) {
    await PAGES.appearance.actions['appearance.theme'](ctx, { dataset: { value } });
    const page = PAGES.appearance.render(ctx);
    assert.ok(page.includes(`data-value="${value}" aria-pressed="true"`));
    assert.equal((page.match(/data-action="appearance.bg"/g) || []).length, 11);
    assert.ok(page.includes('LX Music') && page.includes('Ceru Music'));
    for (const [, src] of page.matchAll(/<img src="(assets\/backgrounds\/[^" ]+)"/g)) {
      assert.ok(fs.existsSync(new URL('../web/' + src, import.meta.url)), src);
    }
  }
}
for (const [kind, engines] of Object.entries({vanilla:['vanilla'],plugins:['paper','purpur'],mods:['fabric','forge','neoforge'],hybrid:['arclight','mohist','banner']})) {
  PAGES.servers.actions['srv.kind'](ctx, {dataset:{kind}});
  for (const engine of engines) {
    PAGES.servers.actions['srv.engine'](ctx, {dataset:{engine}});
    const html = PAGES.servers.render(ctx);
    assert.ok(html.includes(`data-kind="${kind}" aria-pressed="true"`));
    assert.equal(html.includes('data-key="coreAccepted"'), engine !== 'vanilla');
    assert.equal(html.includes('data-action="srv.jar"'), ['mohist','banner'].includes(engine));
  }
}
console.log('PASS: 4 server categories and 9 engine choices');
PAGES.appearance.changes['externalMusic.player'](ctx, { value: 'ceru' });
assert.match(PAGES.appearance.render(ctx), /value="ceru" selected/);
console.log('PASS: 4 locales, 6 themes, 11 wallpapers, external player selection, server consent and scope');
