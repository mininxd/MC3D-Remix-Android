import { Link } from 'react-router-dom';
import { Group, Note, PageHeader, TaskRow } from '../components/UI';
import { Icon } from '../components/Icon';
import { usePageMeta } from '../lib/hooks';

export default function ModsPage() {
  usePageMeta('Mods', 'Learn to import a mod ZIP and manage it in the MC3DR Mods Android app.');
  return <div className="player-page">
    <PageHeader title="Mods for your game" description="Install mods through the MC3DR Mods app on your phone." />
    <div className="feature-card"><span className="feature-icon"><Icon name="mods" size={30} /></span><h2>Have a mod ZIP?</h2><p>You don’t need to write code. Import the file, turn the mod on, and launch the game.</p><Link className="primary-button" to="/mods/install">Show me how to install it</Link></div>
    <Group title="Using your mods">
      <TaskRow icon="folder" title="Import a mod" description="Add a .zip file from your phone." to="/mods/install" />
      <TaskRow icon="settings" title="Turn mods on or off" description="Use the switch beside a mod in the app." to="/mods/install#manage-your-mods" />
      <TaskRow icon="help" title="A mod isn’t working" description="A few things to check before trying again." to="/help/fix/mod-not-working" />
    </Group>
    <Note title="Your mods stay in the Android app">This website cannot see, install, or switch your phone’s mods. No mods are bundled with the game APK.</Note>
    <details className="disclosure creator-disclosure"><summary>Want to create your own mod?</summary><p>The separate modding SDK explains Lua, TypeScript, 3D assets, and packaging.</p><Link to="/docs">Open the modding SDK</Link></details>
  </div>;
}

export function ModInstallPage() {
  usePageMeta('Install a mod', 'Import a ZIP into MC3DR Mods, enable it, and launch the game with your changes.');
  return <div className="player-page">
    <PageHeader title="Install your first mod" description="Keep the mod as a ZIP. The Android app handles the import." back="/mods" label="Mods" />
    <section className="content-card"><h2>Have your mod file ready</h2><p>Save a mod’s <strong>.zip</strong> file somewhere you can find it on your phone, such as Downloads. Only install mods from a source you trust.</p><ol className="instruction-list">
      <li><strong>Open MC3DR Mods.</strong><p>Look for the separate launcher icon. Some releases also provide a Mods card on the game’s title screen.</p></li>
      <li><strong>Tap the + button.</strong><p>Select your mod ZIP from Android’s file picker. If the app asks for storage access, allow it and try the import again.</p></li>
      <li><strong>Check that the switch is on.</strong><p>The imported mod appears in the list. The switch beside it controls whether it is enabled.</p></li>
      <li><strong>Use the launch action at the top.</strong><p>Open the game from the mod app to play with your updated selection.</p></li>
    </ol></section>
    <section className="content-card" aria-labelledby="manage-your-mods"><h2 id="manage-your-mods">Manage your mods</h2><dl className="plain-details"><div><dt>Turn one off</dt><dd>Switch it off in MC3DR Mods, then launch the game again.</dd></div><div><dt>Read its details</dt><dd>Tap the mod’s row to see its description and information.</dd></div><div><dt>Remove a mod</dt><dd>Open its details, choose Remove, and confirm. This deletes the installed mod folder.</dd></div><div><dt>Find an installed mod</dt><dd>When there are multiple mods, use All, Active, or Off to filter the list.</dd></div></dl></section>
    <Note>These are instructions for the Android launcher, not controls for your installed mods in this browser.</Note>
    <p className="page-footnote"><Link to="/help/fix/mod-not-working">Need help with a mod?</Link></p>
  </div>;
}
