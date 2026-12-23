import { Link, useParams } from 'react-router-dom';
import { Group, Note, PageHeader, TaskRow } from '../components/UI';
import { helpTopics } from '../data/help';
import { repository } from '../data/navigation';
import { usePageMeta } from '../lib/hooks';

export function RequirementsPage() {
  usePageMeta('Will it work on my phone?', 'Check the Android version, processor, and graphics support required by MC3D Remix.');
  return <div className="player-page"><PageHeader title="Will it work on my phone?" description="Here’s what the Android app needs." back="/help" label="Help" />
    <section className="content-card"><h2>Before you download</h2><dl className="plain-details"><div><dt>Android 10 or newer</dt><dd>Check your Android version in your phone’s Settings, usually under About phone.</dd></div><div><dt>A 64-bit ARM device</dt><dd>The app is made for arm64-v8a, not 32-bit Android devices.</dd></div><div><dt>Vulkan 1.1 graphics support</dt><dd>Check the device or GPU specifications if you are not sure.</dd></div><div><dt>Your own Xbox game files</dt><dd>You need a legal copy of Midnight Club 3: DUB Edition Remix. Game assets are not included.</dd></div></dl></section>
    <Note>This page cannot automatically check your phone. Meeting the requirements does not promise a particular frame rate.</Note>
    <Group title="Next"><TaskRow icon="download" title="Set up the game" description="Install the app and bring your game files." to="/help/install" /></Group>
  </div>;
}

export function FixPage() {
  const { problem } = useParams();
  const topic = helpTopics.find((item) => item.id === problem);
  usePageMeta(topic?.title ?? 'Help topic not found', topic?.description ?? 'Find help with MC3D Remix.');
  if (!topic) return <NotFoundPage />;
  return <div className="player-page"><PageHeader title={topic.title} description={topic.description} back="/help" label="Help" />
    <section className="content-card"><h2>Try this</h2><ol className="instruction-list">{topic.steps.map((step) => <li key={step}>{step}</li>)}</ol></section>
    <Group title="Related help"><TaskRow icon={topic.icon} title={topic.related.label} to={topic.related.to} /></Group>
    <p className="page-footnote">Still happening? <Link to="/help/report">Report a problem</Link>.</p>
  </div>;
}

export function ReportPage() {
  usePageMeta('Report a problem', 'What to include when asking the MC3D Remix project for help.');
  return <div className="player-page"><PageHeader title="Report a problem" description="A few details make a bug report much easier to understand." back="/help" label="Help" /><section className="content-card"><h2>Include these details</h2><ul className="check-list"><li>Your phone model and Android version.</li><li>The game app release you installed.</li><li>What you were doing before the problem happened.</li><li>The exact error message, if there is one.</li><li>Whether it also happens with mods and cheats turned off.</li></ul><p>If possible, attach a screenshot or relevant logs. Do not attach game disc images, binaries, or copyrighted game archives.</p><a className="primary-button" href={`${repository}/issues/new`}>Open a GitHub issue</a><p className="subtle-text">You’ll need a GitHub account to submit the report.</p></section></div>;
}

export function NotFoundPage() {
  usePageMeta('Page not found', 'Find setup instructions, player help, and modding documentation.');
  return <div className="player-page"><PageHeader title="This page took a wrong turn" description="The link may be old, or the page may have moved." /><div className="content-card empty-state"><p>Head back home, or find the topic in Help.</p><div className="button-row"><Link className="primary-button" to="/">Back to home</Link><Link className="secondary-button" to="/help">Find help</Link></div></div></div>;
}
