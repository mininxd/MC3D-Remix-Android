export const guideRoutes: Record<string, string> = {
  '/guide': '/help',
  '/guide/installation': '/help/install',
  '/guide/controls': '/help/controls',
  '/guide/multiplayer': '/help/multiplayer',
  '/guide/audio-graphics': '/help/audio',
  '/guide/cheats': '/help/cheats',
  '/guide/troubleshooting': '/help',
};

const fixRoutes: Record<string, string> = {
  'game-fails-to-boot-or-reports-missing-assets': 'wont-start',
  'audio-cracks-or-stutters': 'audio',
  'controller-bindings-do-not-match-this-guide': 'controller',
  'public-is-locked-or-regular-players-are-missing': 'cant-find-friends',
  'flash-headlights-creates-a-room-instead-of-starting': 'start-race',
  'the-special-gauge-disappears-in-an-online-race': 'special-gauge',
  'a-mod-does-not-load': 'mod-not-working',
};

export function playerRoute(path: string, hash = ''): string {
  if (path === '/guide') return '/help';
  if (path === '/guide/cheats' && hash === '#case-sensitive-code') return '/help/cheats#cheat-rjnr';
  if (path === '/guide/troubleshooting' && hash) {
    if (hash === '#report-a-reproducible-problem') return '/help/report';
    const fix = fixRoutes[hash.replace(/^#/, '')];
    return fix ? `/help/fix/${fix}` : '/help';
  }
  if (path === '/guide/installation') {
    if (hash === '#device-requirements') return '/help/requirements';
    if (hash === '#verify-files') return '/help/fix/wont-start';
    const steps = ['#install-the-apk', '#allow-storage-access', '#import-your-game', '#configure-your-first-drive'];
    return `/help/install${steps.includes(hash) ? hash : ''}`;
  }
  return `${guideRoutes[path] ?? path}${hash}`;
}

export function routeForArticle(id: string, hash = ''): string {
  return playerRoute(`/${id.replace(/\/index$/, '')}`, hash);
}

export function legacyFragment(fragment: string): string | undefined {
  if (!fragment.startsWith('#/')) return;
  const key = fragment.slice(2).replace(/^docs\//, '').toLowerCase();
  const routes: Record<string, string> = {
    settings: '/', home: '/', overview: '/', about: '/about',
    sdk: '/docs', 'modding-sdk': '/docs', docs: '/docs',
    install: '/help/install', controls: '/help/controls',
    multiplayer: '/help/multiplayer', 'audio-graphics': '/help/audio',
    cheats: '/help/cheats', build: '/development', troubleshooting: '/help',
  };
  return Object.hasOwn(routes, key) ? routes[key] : undefined;
}
