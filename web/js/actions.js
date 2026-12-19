// Registries filled by feature modules at import time. app.js dispatches DOM
// events via data-action / data-input / data-change to these tables.

export const ACTIONS = {};
export const LAYERS = {};
export const INPUT_HANDLERS = {};
export const CHANGE_HANDLERS = {};

/** Register everything a page module exports. */
export function registerPage(mod) {
  if (!mod) return;
  Object.assign(ACTIONS, mod.actions || {});
  Object.assign(LAYERS, mod.layers || {});
  Object.assign(INPUT_HANDLERS, mod.inputs || {});
  Object.assign(CHANGE_HANDLERS, mod.changes || {});
}

export function registerActions(map) {
  Object.assign(ACTIONS, map || {});
}
