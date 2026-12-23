import { useState } from 'react';
import { Link } from 'react-router-dom';
import { Group, PageHeader, TaskRow } from '../components/UI';
import { helpTopics } from '../data/help';
import { usePageMeta } from '../lib/hooks';

const guides = [
  { title: 'Set up the game', description: 'Install the app and add your game files.', to: '/help/install', icon: 'download' as const },
  { title: 'Check my phone', description: 'Android version and graphics requirements.', to: '/help/requirements', icon: 'phone' as const },
  { title: 'Controls', description: 'Touchscreen, controller buttons, and quick chat.', to: '/help/controls', icon: 'gamepad' as const },
  { title: 'Play with friends', description: 'Connect online, join a room, and start a race.', to: '/help/multiplayer', icon: 'globe' as const },
  { title: 'Graphics & sound', description: 'Adjust the picture and choose an audio engine.', to: '/help/audio', icon: 'settings' as const },
  { title: 'Cheat codes', description: 'Look up a code and check the online rules.', to: '/help/cheats', icon: 'book' as const },
];

export default function HelpPage() {
  usePageMeta('Help', 'Simple setup guides and fixes for MC3D Remix on Android.');
  const [query, setQuery] = useState('');
  const text = query.trim().toLowerCase();
  const matchedGuides = guides.filter((item) => `${item.title} ${item.description}`.toLowerCase().includes(text));
  const matchedFixes = helpTopics.filter((item) => `${item.title} ${item.description} ${item.steps.join(' ')}`.toLowerCase().includes(text));
  return <div className="player-page">
    <PageHeader title="How can we help?" description="Setup guides and simple fixes, all in one place." />
    <div className="search-field help-search"><label htmlFor="help-filter">What do you need help with?</label><input id="help-filter" type="search" value={query} onChange={(event) => setQuery(event.target.value)} placeholder="Try sound, game files, or friends" /></div>
    {text && <p className="result-status" role="status">{matchedGuides.length + matchedFixes.length} matching topics</p>}
    {matchedGuides.length > 0 && <Group title="Show me how">{matchedGuides.map((guide) => <TaskRow key={guide.to} {...guide} />)}</Group>}
    {matchedFixes.length > 0 && <Group title="Something isn’t working">{matchedFixes.map((fix) => <TaskRow key={fix.id} to={`/help/fix/${fix.id}`} title={fix.title} description={fix.description} icon={fix.icon} />)}</Group>}
    {matchedGuides.length === 0 && matchedFixes.length === 0 && <div className="content-card empty-state"><h2>No matching help topics</h2><p>Try a shorter phrase, or clear the filter to see everything.</p><button className="secondary-button" type="button" onClick={() => setQuery('')}>Show all topics</button></div>}
    <p className="page-footnote">Still stuck? <Link to="/help/report">Report a problem</Link>.</p>
  </div>;
}
