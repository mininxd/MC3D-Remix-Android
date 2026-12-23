export const repository = 'https://github.com/mininxd/MC3D-Remix-Android';
export const releases = `${repository}/releases`;

export type Section = 'guide' | 'sdk' | 'project';
export interface NavigationItem {
  title: string;
  href: string;
}
export interface NavigationGroup {
  title: string;
  items: NavigationItem[];
}

export const sdkNavigation: NavigationGroup[] = [
  {
    title: 'Start here',
    items: [
      { title: 'MCDK overview', href: '/docs' },
      { title: 'Install MCDK', href: '/docs/installation' },
      { title: 'Your first mod', href: '/docs/first-mod' },
    ],
  },
  {
    title: 'Writing mods',
    items: [
      { title: 'Lua', href: '/docs/lua' },
      { title: 'TypeScript', href: '/docs/typescript' },
      { title: 'Mod manifest', href: '/docs/manifest' },
      { title: 'Lifecycle & sandbox', href: '/docs/lifecycle' },
    ],
  },
  {
    title: 'Tools & assets',
    items: [
      { title: 'CLI reference', href: '/docs/cli' },
      { title: 'Meshes & 3D objects', href: '/docs/assets/meshes' },
      { title: 'Asset overrides', href: '/docs/assets/overrides' },
      { title: 'Example mods', href: '/docs/examples' },
      { title: 'Debugging', href: '/docs/debugging' },
    ],
  },
  {
    title: 'Runtime API',
    items: [
      { title: 'API overview', href: '/docs/api' },
      { title: 'Core & events', href: '/docs/api/core' },
      { title: 'Mod & save data', href: '/docs/api/mod' },
      { title: 'Main menu', href: '/docs/api/menu' },
      { title: 'Native UI', href: '/docs/api/ui' },
      { title: 'Vehicles', href: '/docs/api/car' },
      { title: 'World & meshes', href: '/docs/api/world' },
      { title: 'Guest memory', href: '/docs/api/mem' },
    ],
  },
];

