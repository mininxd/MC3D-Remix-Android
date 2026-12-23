import { useEffect, useState } from 'react';
import { Link, useLocation } from 'react-router-dom';
import { MarkdownView } from '../components/MarkdownView';
import { LoadingPage, PageHeader } from '../components/UI';
import { sdkNavigation, repository } from '../data/navigation';
import { articleIdForPath, hasArticle, loadArticle, type Article } from '../lib/content';
import { useHashScroll, usePageMeta } from '../lib/hooks';
import { NotFoundPage } from './SupportPages';

function SDKNavigation() {
  const { pathname } = useLocation();
  return <nav className="sdk-navigation" aria-label="Modding SDK" onClick={(event) => {
    if (event.target instanceof Element && event.target.closest('a')) event.currentTarget.closest('details')?.removeAttribute('open');
  }}><Link className="sdk-back" to="/mods">Back to player mods</Link>{sdkNavigation.map((group) => <section key={group.title} aria-label={group.title}><p className="sdk-group-title">{group.title}</p><ul>{group.items.map((item) => <li key={item.href}><Link to={item.href} aria-current={pathname === item.href ? 'page' : undefined}>{item.title}</Link></li>)}</ul></section>)}</nav>;
}

export default function ArticlePage({ articleId }: { articleId?: string }) {
  const { pathname } = useLocation();
  const id = articleId ?? articleIdForPath(pathname);
  const [state, setState] = useState<{ id: string; article?: Article; error?: boolean }>({ id });
  const [attempt, setAttempt] = useState(0);
  const article = state.id === id ? state.article : undefined;
  const failed = state.id === id && state.error;
  const isSDK = id.startsWith('docs/');
  const exists = hasArticle(id);
  usePageMeta(exists ? article?.title ?? (isSDK ? 'Modding SDK' : 'Player guide') : 'Page not found', article?.description ?? 'Help and guides for MC3D Remix.');
  useHashScroll(Boolean(article));
  useEffect(() => {
    let active = true;
    setState({ id });
    if (hasArticle(id)) loadArticle(id).then((result) => { if (active) setState({ id, article: result }); }).catch(() => { if (active) setState({ id, error: true }); });
    return () => { active = false; };
  }, [id, attempt]);
  if (!exists) return <NotFoundPage />;
  const links = sdkNavigation.flatMap((group) => group.items);
  const index = links.findIndex((link) => link.href === pathname);
  const previous = index > 0 ? links[index - 1] : undefined;
  const next = index >= 0 ? links[index + 1] : undefined;
  return <div className={isSDK ? 'sdk-layout' : 'player-page article-page'}>
    {isSDK && <><aside className="sdk-sidebar"><SDKNavigation /></aside><details className="sdk-mobile-navigation"><summary>Browse the modding SDK</summary><SDKNavigation /></details></>}
    <div className={isSDK ? 'sdk-main' : ''}>
      {!article && !failed && <LoadingPage message="Opening guide…" />}
      {failed && <><PageHeader title="This guide couldn’t load" description="Check your connection, then try again." /><div className="content-card"><button className="primary-button" type="button" onClick={() => setAttempt((value) => value + 1)}>Try again</button><p><Link to={isSDK ? '/docs' : '/help'}>Choose another topic</Link></p></div></>}
      {article && <>
        <PageHeader title={article.title} description={article.description} back={isSDK ? '/mods' : '/help'} label={isSDK ? 'Create mods' : 'Help'} />
        {isSDK && article.headings.filter((heading) => heading.depth === 2).length > 1 && <details className="disclosure article-contents"><summary>On this page</summary><ul>{article.headings.filter((heading) => heading.depth === 2).map((heading) => <li key={heading.id}><a href={`#${heading.id}`}>{heading.title}</a></li>)}</ul></details>}
        <article className="content-card article-card"><MarkdownView body={article.body} /><footer className="article-source"><a href={`${repository}/blob/main/${article.source}`}>View source on GitHub</a></footer></article>
        {isSDK && <nav className="article-pagination" aria-label="SDK pages">{previous ? <Link to={previous.href}><span>Previous</span>{previous.title}</Link> : <span />}{next && <Link to={next.href}><span>Next</span>{next.title}</Link>}</nav>}
      </>}
    </div>
  </div>;
}
