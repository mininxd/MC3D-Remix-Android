import { lazy, Suspense, useEffect, useRef, useState } from 'react';
import { Link, Navigate, NavLink, Route, Routes, useLocation, useNavigate } from 'react-router-dom';
import { Icon } from './components/Icon';
import { LoadingPage, PageErrorBoundary, Sheet } from './components/UI';
import { useTheme, type ThemeMode } from './components/ThemeProvider';
import HomePage from './pages/HomePage';
import HelpPage from './pages/HelpPage';
import SetupPage from './pages/SetupPage';
import ModsPage, { ModInstallPage } from './pages/ModsPage';
import { FixPage, NotFoundPage, ReportPage, RequirementsPage } from './pages/SupportPages';
import { repository, releases } from './data/navigation';
import { guideRoutes, legacyFragment, playerRoute } from './lib/routes';
import { useHashScroll, useMobileViewport } from './lib/hooks';
import logo from './wasmJsMain/resources/logo.png';

const ArticlePage = lazy(() => import('./pages/ArticlePage'));
const ControlsPage = lazy(() => import('./pages/ControlsPage'));
const CheatsPage = lazy(() => import('./pages/CheatsPage'));
const SearchPage = lazy(() => import('./pages/SearchPage'));
const SearchPanel = lazy(() => import('./components/SearchPanel'));

function Navigation({ mobile = false }: { mobile?: boolean }) {
  return <nav className={mobile ? 'bottom-navigation' : 'top-navigation'} aria-label={mobile ? 'Main, mobile' : 'Main'}>
    <NavLink to="/" end><Icon name="home" size={21} /><span>Home</span></NavLink>
    <NavLink to="/help"><Icon name="help" size={21} /><span>Help</span></NavLink>
    <NavLink to="/docs"><Icon name="code" size={21} /><span>SDK</span></NavLink>
  </nav>;
}

function LegacyGuideRedirect() {
  const { pathname, hash, search } = useLocation();
  const [target, fragment] = playerRoute(pathname, hash).split('#');
  return <Navigate to={`${target}${search}${fragment ? `#${fragment}` : ''}`} replace />;
}

function RouteEffects() {
  const location = useLocation();
  const navigate = useNavigate();
  const first = useRef(true);
  useHashScroll();
  useEffect(() => {
    const destination = legacyFragment(location.hash);
    if (destination) { navigate(destination, { replace: true }); return; }
    if (location.pathname !== '/' && location.pathname.endsWith('/')) {
      navigate(`${location.pathname.replace(/\/+$/, '')}${location.search}${location.hash}`, { replace: true });
    }
  }, [location.pathname, location.search, location.hash, navigate]);
  useEffect(() => {
    if (!first.current) document.getElementById('main-content')?.focus({ preventScroll: true });
    first.current = false;
    if (!location.hash) window.scrollTo({ top: 0, behavior: 'instant' });
  }, [location.pathname, location.search]);
  return null;
}

export default function App() {
  useMobileViewport();
  const location = useLocation();
  const [searchOpen, setSearchOpen] = useState(false);
  const [appearanceOpen, setAppearanceOpen] = useState(false);
  const { mode, setMode } = useTheme();
  const developer = location.pathname.startsWith('/docs');
  useEffect(() => { setSearchOpen(false); setAppearanceOpen(false); }, [location.pathname, location.search, location.hash]);
  useEffect(() => {
    if (!searchOpen && !appearanceOpen) return;
    const previous = document.body.style.overflow;
    document.body.style.overflow = 'hidden';
    return () => { document.body.style.overflow = previous; };
  }, [searchOpen, appearanceOpen]);
  useEffect(() => {
    const keydown = (event: KeyboardEvent) => {
      if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'k') { event.preventDefault(); setAppearanceOpen(false); setSearchOpen(true); }
    };
    document.addEventListener('keydown', keydown);
    return () => document.removeEventListener('keydown', keydown);
  }, []);

  return <>
    <a className="skip-link" href="#main-content">Skip to content</a>
    <header className="app-header"><div className="header-inner">
      <Link to="/" className="brand" aria-label="MC3D Remix home"><img className="brand-logo" src={logo} width="990" height="320" alt="MC3D Remix" /><span className="brand-caption">Android port</span></Link>
      <Navigation />
      <div className="header-actions"><button className="icon-button" type="button" aria-label="Search help and SDK" onClick={() => setSearchOpen(true)}><Icon name="search" /></button><button className="icon-button" type="button" aria-label="Appearance" onClick={() => setAppearanceOpen(true)}><Icon name="appearance" /></button></div>
    </div></header>
    <RouteEffects />
    <main id="main-content" className={`app-main${developer ? ' app-main-sdk' : ''}`} tabIndex={-1}>
      <PageErrorBoundary key={location.pathname}><Suspense fallback={<LoadingPage />}><Routes>
        <Route path="/" element={<HomePage />} />
        <Route path="/help" element={<HelpPage />} />
        <Route path="/help/install" element={<SetupPage />} />
        <Route path="/help/requirements" element={<RequirementsPage />} />
        <Route path="/help/controls" element={<ControlsPage />} />
        <Route path="/help/multiplayer" element={<ArticlePage articleId="guide/multiplayer" />} />
        <Route path="/help/audio" element={<ArticlePage articleId="guide/audio-graphics" />} />
        <Route path="/help/cheats" element={<CheatsPage />} />
        <Route path="/help/fix/:problem" element={<FixPage />} />
        <Route path="/help/report" element={<ReportPage />} />
        <Route path="/mods" element={<ModsPage />} />
        <Route path="/mods/install" element={<ModInstallPage />} />
        <Route path="/docs/*" element={<ArticlePage />} />
        <Route path="/about" element={<ArticlePage articleId="about" />} />
        <Route path="/development" element={<ArticlePage articleId="development" />} />
        <Route path="/search" element={<SearchPage />} />
        {Object.keys(guideRoutes).map((path) => <Route key={path} path={path} element={<LegacyGuideRedirect />} />)}
        <Route path="*" element={<NotFoundPage />} />
      </Routes></Suspense></PageErrorBoundary>
    </main>
    <footer className="app-footer"><div><strong>MC3D Remix</strong><span>Unofficial Android port. Your own game files required.</span></div><nav aria-label="Project links"><Link to="/about">About</Link><a href={releases}>Releases</a><Link to="/docs">Create mods</Link><a href={repository}>GitHub</a></nav></footer>
    <Navigation mobile />
    <Sheet open={searchOpen} onClose={() => setSearchOpen(false)} title={developer ? 'Search the SDK' : 'Find a little help'} className="search-sheet">
      {searchOpen && <PageErrorBoundary embedded><Suspense fallback={<LoadingPage message="Opening search…" />}><SearchPanel developer={developer} onNavigate={() => setSearchOpen(false)} /></Suspense></PageErrorBoundary>}
    </Sheet>
    <Sheet open={appearanceOpen} onClose={() => setAppearanceOpen(false)} title="Appearance">
      <p className="sheet-introduction">Make yourself comfortable. This only changes the website.</p>
      <fieldset className="appearance-options"><legend className="sr-only">Color theme</legend>{([
        { value: 'system', title: 'Follow my device', description: 'Use your phone or computer’s appearance.' },
        { value: 'light', title: 'Light', description: 'Light gray surfaces and white panels.' },
        { value: 'dark', title: 'Dark', description: 'Dimmer surfaces for darker surroundings.' },
      ] as { value: ThemeMode; title: string; description: string }[]).map((option) => <label key={option.value}><span><strong>{option.title}</strong><span>{option.description}</span></span><input type="radio" name="website-theme" value={option.value} checked={mode === option.value} onChange={() => setMode(option.value)} /></label>)}</fieldset>
      <button className="primary-button sheet-done" type="button" onClick={() => setAppearanceOpen(false)}>Done</button>
    </Sheet>
  </>;
}
