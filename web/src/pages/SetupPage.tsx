import { Link, useLocation, useNavigate } from 'react-router-dom';
import { CopyButton, Note, PageHeader } from '../components/UI';
import { Icon } from '../components/Icon';
import { releases } from '../data/navigation';
import { usePageMeta } from '../lib/hooks';

const steps = [
  { id: 'install-the-apk', short: 'Install', title: 'Install the Android app' },
  { id: 'allow-storage-access', short: 'Allow access', title: 'Let the app read your files' },
  { id: 'import-your-game', short: 'Add game files', title: 'Add your own game files' },
  { id: 'configure-your-first-drive', short: 'Play', title: 'You’re ready to drive' },
];

export default function SetupPage() {
  usePageMeta('Set up your game', 'Install MC3D Remix, allow storage access, add your own game files, and start playing.');
  const location = useLocation();
  const navigate = useNavigate();
  const found = steps.findIndex((step) => `#${step.id}` === location.hash);
  const index = found >= 0 ? found : 0;
  const step = steps[index];
  function go(next: number) {
    navigate(`/help/install#${steps[next].id}`);
    requestAnimationFrame(() => document.getElementById(steps[next].id)?.focus({ preventScroll: true }));
  }
  return <div className="player-page setup-page">
    <PageHeader title="Set up your game" description="Follow along on your phone. You can jump to any step." back="/help" label="Help" />
    <nav className="setup-navigation" aria-label="Setup steps"><ol>{steps.map((item, position) => <li key={item.id}><Link to={`/help/install#${item.id}`} aria-current={index === position ? 'step' : undefined}><span className="step-number">{position + 1}</span><span>{item.short}</span></Link></li>)}</ol></nav>
    <section className="content-card setup-card" aria-labelledby={step.id}>
      <p className="step-label">Step {index + 1} of {steps.length}</p>
      <h2 id={step.id} tabIndex={-1}>{step.title}</h2>
      {index === 0 && <>
        <p>Download the app from the project’s GitHub release page. Look for the file ending in <strong>.apk</strong>, then open it on your Android phone.</p>
        <a className="primary-button" href={`${releases}/latest`}><Icon name="download" size={19} />Open Android downloads</a>
        <p>If Android asks, allow this download source to install the app. When installation finishes, open <strong>MC3D Remix</strong>.</p>
        <details className="disclosure"><summary>Before you start</summary><p>You need Android 10 or newer, a 64-bit ARM phone with Vulkan 1.1 graphics support, and your own legal copy of the original Xbox game.</p><Link to="/help/requirements">Check the phone requirements</Link></details>
      </>}
      {index === 1 && <>
        <p>When the app asks for <strong>All files access</strong>, allow it in Android’s settings, then return to the app.</p>
        <p>This lets the game read the files you add. If you dismissed the request, open Android’s app settings for MC3D Remix and allow the permission there.</p>
        <Note>Grant this permission in Android, not in your web browser. This website does not need access to your files.</Note>
      </>}
      {index === 2 && <>
        <p>On the first-launch screen, choose <strong>Import .ISO</strong> and select your own game disc image. The app extracts the files for you.</p>
        <Note title="Bring your own game">You need your own legal copy of Midnight Club 3: DUB Edition Remix for the original Xbox. The APK does not include it.</Note>
        <details className="disclosure"><summary>What is an ISO?</summary><p>An ISO is a disc image: a single file containing a copy of a game disc. The import flow accepts <code>.iso</code> and <code>.xiso</code> files from your device storage.</p></details>
        <details className="disclosure"><summary>I already have an extracted game folder</summary><p>Place its contents directly in this directory, rather than inside another enclosing folder:</p><div className="path-box"><code>/storage/emulated/0/mc3dr/</code><CopyButton text="/storage/emulated/0/mc3dr/" label="Copy folder path" compact /></div><p>The folder should contain <code>default.xbe</code>, <code>assets_x.dat</code>, and the remaining files from your game copy.</p></details>
      </>}
      {index === 3 && <>
        <p>Use the touchscreen controls, or connect an Xbox or Bluetooth controller before driving.</p>
        <p>If the game reports missing files, open <strong>Main Menu &gt; Options &gt; Verify Files</strong>. This checks game assets without changing your saved game options.</p>
        <Link className="primary-button" to="/help/controls"><Icon name="gamepad" size={20} />Choose your controls</Link>
        <div className="setup-finish-links"><Link to="/help/multiplayer">Play with friends</Link><Link to="/mods">Try a mod</Link></div>
      </>}
      <div className="setup-actions">{index > 0 && <button className="secondary-button" type="button" onClick={() => go(index - 1)}>Previous step</button>}{index < steps.length - 1 && <button className="primary-button" type="button" onClick={() => go(index + 1)}>Continue</button>}</div>
    </section>
    <p className="page-footnote">Hit a problem? <Link to="/help/fix/wont-start">The game won’t start</Link>.</p>
  </div>;
}
