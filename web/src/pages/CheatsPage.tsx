import { useEffect, useState } from 'react';
import { Link, useLocation } from 'react-router-dom';
import { CopyButton, Note, PageHeader, SegmentedControl } from '../components/UI';
import { cheats } from '../data/cheats';
import { useHashScroll, usePageMeta } from '../lib/hooks';

export default function CheatsPage() {
  usePageMeta('Cheat codes', 'Look up a cheat code, copy it, and understand the online fair-play rules.');
  const [query, setQuery] = useState('');
  const [category, setCategory] = useState<'all' | 'port' | 'native'>('all');
  const { hash } = useLocation();
  useEffect(() => { if (hash.startsWith('#cheat-')) { setCategory('all'); setQuery(''); } }, [hash]);
  const matches = cheats.filter((cheat) => (category === 'all' || cheat.category === category)
    && `${cheat.code} ${cheat.aliases.join(' ')} ${cheat.effect}`.toLowerCase().includes(query.trim().toLowerCase()));
  useHashScroll(category === 'all' && !query);
  return <div className="player-page"><PageHeader title="Cheat codes" description="Find a code, check what it does, and copy it." back="/help" label="Help" />
    <Note title="Playing online?">Gameplay-changing cheats move you out of the regular Public room. <a href="#public-room-rules">Read the room rules</a> before enabling them.</Note>
    <div className="search-field"><label htmlFor="cheat-filter">Find a code or effect</label><input id="cheat-filter" type="search" value={query} onChange={(event) => setQuery(event.target.value)} placeholder="Try nitrous, traffic, or a code" autoComplete="off" spellCheck={false} /></div>
    <SegmentedControl value={category} onChange={setCategory} options={[{ value: 'all', label: 'All codes' }, { value: 'port', label: 'Android port' }, { value: 'native', label: 'Original game' }]} label="Code category" />
    <section aria-labelledby="cheat-reference"><h2 className="section-label" id="cheat-reference">Cheat codes <span className="result-status" role="status">{matches.length} of {cheats.length}</span></h2>
      <ul className="group-card cheat-list">{cheats.map((cheat) => <li key={cheat.code} id={`cheat-${cheat.code.toLowerCase()}`} hidden={!matches.includes(cheat)}>
        <div className="cheat-heading"><div className="cheat-code-label"><code>{cheat.code}</code>{cheat.caseSensitive && <span className="case-sensitive-badge">Case Sensitive</span>}</div><CopyButton compact text={cheat.code} label={`Copy ${cheat.code}`} /></div>
        <p>{cheat.effect}</p>
        {cheat.caseSensitive && <p className="cheat-case-note">Enter exactly <code>{cheat.code}</code>: uppercase R, lowercase jnr. This is the only case-sensitive code.</p>}
        {cheat.aliases.length > 0 && <span className="cheat-aliases">Also works as: {cheat.aliases.join(', ')}</span>}<span className="cheat-source">{cheat.category === 'port' ? 'Android port' : 'Original game'}</span>
      </li>)}</ul>
      {matches.length === 0 && <div className="content-card empty-state"><h3>No matching codes</h3><p>Try another word, or reset the filters.</p><button className="secondary-button" type="button" onClick={() => { setQuery(''); setCategory('all'); }}>Show all codes</button></div>}
    </section>
    <details className="disclosure content-card"><summary id="public-room-rules">Online room rules</summary><p>Gameplay-changing cheats such as automatic nitrous recharge or forced specials route your session to <strong>PublicCheat</strong> or a custom room. Turn them off to return to regular <strong>Public</strong> players.</p><h3 id="host-controlled-arcade-mode">What about Arcade mode?</h3><p>The room host can enable Arcade power-ups in Public. The race flare shows a gold Arcade Mode line when it is active. Specials still follow the multiplayer rules.</p><Link to="/help/multiplayer">More about online races</Link></details>
  </div>;
}
