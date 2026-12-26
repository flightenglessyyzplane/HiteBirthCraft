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

const { api } = await import('../web/js/api.js');
const instance = { id: 'target', name: 'World test', versionId: '1.21.1', loader: { type: 'fabric' } };
Object.assign(ctx, { instanceById: () => instance, pickInstance: () => instance.id,
  renderLayer() {}, isFavorite: () => false, rememberResource() {}, rerender() {} });
state.boot.instances = [instance];
let search, requests = 0;
api.call = async (method, params) => {
  if (method === 'resources.search') { search = params; return { hits: [] }; }
  assert.equal(method, 'resources.translate');
  requests++;
  if (params.text === 'limit') throw { code: 'TRANSLATE_LIMIT' };
  return { text: '<translated>', provider: 'MCIM' };
};
for (const { code } of LANGS) {
  setLang(code); state.lang = code;
  state.ui.resources = { bindInstance: true, loader: 'fabric' };
  const page = PAGES.resources;
  await page.load(ctx);
  await page.actions['resources.type'](ctx, {dataset:{value:'world'}});
  assert.equal(search.source, 'curseforge');
  assert.equal(search.gameVersion, instance.versionId);
  assert.ok(!search.loader && !page.render(ctx).includes('data-change="resources.loader"'));
  const project = { source:'curseforge', projectType:'world', name:'Test', projectId:'1', summary:'original' };
  const data = { project, projectType:'world', phase:'detail', instanceId:instance.id, versions:[], compatibleVersionIds:[] };
  state.layer = { name:'resource-detail', data };
  const detail = () => page.layers['resource-detail'].render(ctx, data);
  const before = requests;
  assert.ok(detail().includes('original') && detail().includes('resource.translate'));
  assert.equal(requests, before);
  await page.actions['resource.translate'](ctx);
  assert.ok(detail().includes('&lt;translated&gt;') && !detail().includes('<translated>'));
  await page.actions['resource.translate'](ctx);
  assert.ok(detail().includes('original'));
  assert.equal(requests, before+1);
  project.summary='limit'; delete data.translation;
  await page.actions['resource.translate'](ctx);
  assert.ok(detail().includes('limit') && detail().includes(t('res.translateLimit')));
}
console.log('PASS: map filters and on-demand translation, escaping, toggle and quota feedback');
