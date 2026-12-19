// Page registry (order also drives the command palette and navigation groups).
import home from './home.js';
import instances from './instances.js';
import versions from './versions.js';
import resources from './resources.js';
import mods from './mods.js';
import accounts from './accounts.js';
import friends from './friends.js';
import diagnostics from './diagnostics.js';
import appearance from './appearance.js';
import settings from './settings.js';

export const PAGES = { home, instances, versions, resources, mods, accounts, friends, diagnostics, appearance, settings };
const pageModules = [home, instances, versions, resources, mods, accounts, friends, diagnostics, appearance, settings];
export default pageModules;
