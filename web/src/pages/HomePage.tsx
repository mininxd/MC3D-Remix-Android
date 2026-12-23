import { Link } from 'react-router-dom';
import logo from '../wasmJsMain/resources/logo.png';
import { releases } from '../data/navigation';
import { Group, Note, TaskRow } from '../components/UI';
import { Icon } from '../components/Icon';
import { usePageMeta } from '../lib/hooks';

export default function HomePage() {
  usePageMeta('Midnight Club 3, on Android', 'Download MC3D Remix for Android, set up your own game files, and find help with controls, multiplayer, and mods.');
  return <div className="player-page home-page">
    <section className="welcome-card" aria-labelledby="welcome-title">
      <img className="game-logo" src={logo} width="990" height="320" alt="Midnight Club 3: DUB Edition Remix" fetchPriority="high" />
      <h1 id="welcome-title">Midnight Club 3, on Android.</h1>
      <p>Set up your game, find your controls, and get back on the streets.</p>
      <a className="primary-button download-button" href={`${releases}/latest`}><Icon name="download" size={20} />Download for Android</a>
      <span className="download-hint">Choose the APK on GitHub Releases. Android 10 or newer.</span>
      <Link to="/help/install" className="setup-link">Already downloaded? Set up the game</Link>
    </section>
    <Note>Your own Xbox game files are required. The app does not include the game’s disc image or assets.</Note>
    <div className="home-groups">
      <Group title="Getting started">
        <TaskRow icon="download" title="Install the app" description="A short walkthrough, one step at a time." to="/help/install" />
        <TaskRow icon="folder" title="Add your game files" description="Use your own copy of the Xbox game." to="/help/install#import-your-game" />
        <TaskRow icon="phone" title="Will it work on my phone?" description="Check the Android and graphics requirements." to="/help/requirements" />
      </Group>
      <Group title="Make yourself at home">
        <TaskRow icon="gamepad" title="Choose your controls" description="Touchscreen or your favorite controller." to="/help/controls" />
        <TaskRow icon="globe" title="Play with friends" description="Join the same room and line up for a race." to="/help/multiplayer" />
        <TaskRow icon="mods" title="Install a mod" description="Add something new through MC3DR Mods." to="/mods" />
      </Group>
    </div>
    <Link className="help-banner" to="/help"><span className="row-icon"><Icon name="help" /></span><span><strong>Something not working?</strong><span>Find a fix or get help setting up.</span></span><Icon name="chevron" size={18} /></Link>
  </div>;
}
