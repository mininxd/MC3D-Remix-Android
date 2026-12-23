import { useEffect, useId, useState } from 'react';
import { Link, useSearchParams } from 'react-router-dom';
import { excerpt, searchEntries, type SearchEntry } from '../lib/search';
import { Icon } from './Icon';
import { SegmentedControl } from './UI';

export default function SearchPanel({ developer = false, onNavigate }: { developer?: boolean; onNavigate?: () => void }) {
  const id = useId();
  const [params] = useSearchParams();
  const [query, setQuery] = useState(params.get('q') ?? '');
  const [scope, setScope] = useState<'players' | 'sdk'>(developer ? 'sdk' : 'players');
  const [entries, setEntries] = useState<SearchEntry[] | null>(null);
  const [status, setStatus] = useState<'idle' | 'loading' | 'ready' | 'error'>('idle');
  const [attempt, setAttempt] = useState(0);
  const trimmed = query.trim();
  useEffect(() => {
    if (!trimmed || entries) return;
    let active = true;
    const timer = window.setTimeout(() => {
      setStatus('loading');
      import('../lib/search-index').then((module) => module.loadSearchIndex()).then((index) => {
        if (active) { setEntries(index); setStatus('ready'); }
      }).catch(() => { if (active) setStatus('error'); });
    }, 160);
    return () => { active = false; window.clearTimeout(timer); };
  }, [trimmed, entries, attempt]);
  const matches = trimmed && entries ? searchEntries(entries.filter((entry) => scope === 'sdk' ? entry.section === 'Modding SDK' : entry.section !== 'Modding SDK'), trimmed) : [];
  return <div className="search-panel">
    <form onSubmit={(event) => event.preventDefault()}><div className="search-field"><label htmlFor={`${id}-query`}>What are you looking for?</label><div className="search-input-wrap"><Icon name="search" size={20} /><input id={`${id}-query`} type="search" value={query} onChange={(event) => setQuery(event.target.value)} placeholder={scope === 'players' ? 'Game files, controller, sound…' : 'Lua, load_mesh, CLI…'} autoComplete="off" spellCheck={false} autoFocus /><button className="text-button" type="button" onClick={() => setQuery('')} disabled={!query}>Clear</button></div></div></form>
    <SegmentedControl value={scope} onChange={setScope} options={[{ value: 'players', label: 'Player help' }, { value: 'sdk', label: 'Modding SDK' }]} label="Search in" />
    <p className="result-status" role="status">{!trimmed ? 'Type a few words to find a page. Searches stay in your browser.' : status === 'error' ? 'Could not load search. Check your connection and try again.' : !entries ? 'Loading search…' : matches.length ? `Showing ${matches.length} ${matches.length === 1 ? 'result' : 'results'}.` : 'No matches. Try a shorter phrase or change the search category.'}</p>
    {trimmed && status === 'error' && <button className="secondary-button" type="button" onClick={() => setAttempt((value) => value + 1)}>Retry search</button>}
    {matches.length > 0 && <ul className="group-card search-results">{matches.map((entry) => <li key={`${entry.href}-${entry.title}`}><Link to={entry.href} onClick={onNavigate}><span className="search-result-context">{entry.pageTitle !== entry.title ? entry.pageTitle : entry.section}</span><strong>{entry.title}</strong><span>{excerpt(entry.text, trimmed)}</span></Link></li>)}</ul>}
  </div>;
}
