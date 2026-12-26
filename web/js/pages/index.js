// Page registry (order also drives the command palette and navigation groups).
import home from './home.js';
import instances from './instances.js';
import versions from './versions.js';
import resources from './resources.js';
import mods from './mods.js';
import accounts from './accounts.js';
import friends from './friends.js';
import servers from './servers.js';
import diagnostics from './diagnostics.js';
import appearance from './appearance.js';
import settings from './settings.js';

export const PAGES = { home, instances, versions, resources, mods, accounts, friends, servers, diagnostics, appearance, settings };
const pageModules = Object.values(PAGES);
export default pageModules;
