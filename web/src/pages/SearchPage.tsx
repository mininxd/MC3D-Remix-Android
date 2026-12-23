import { useLocation } from 'react-router-dom';
import SearchPanel from '../components/SearchPanel';
import { PageHeader } from '../components/UI';
import { usePageMeta } from '../lib/hooks';

export default function SearchPage() {
  const location = useLocation();
  usePageMeta('Find a page', 'Search player help or the separate modding SDK. Queries stay in your browser.');
  return <div className="player-page"><PageHeader title="Find what you need" description="Player help and creator tools, kept in their own lanes." /><SearchPanel key={location.search} /></div>;
}
