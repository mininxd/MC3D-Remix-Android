import { parse } from 'yaml';
import GithubSlugger from 'github-slugger';
import { unified } from 'unified';
import remarkParse from 'remark-parse';
import remarkGfm from 'remark-gfm';
import { toString } from 'mdast-util-to-string';
import type { Section } from '../data/navigation';

export interface ArticleHeading {
  id: string;
  title: string;
  depth: number;
  offset: number;
}

export interface Article {
  id: string;
  title: string;
  description: string;
  section: Section;
  body: string;
  headings: ArticleHeading[];
  source: string;
}

const loaders = import.meta.glob<string>('../content/docs/**/*.md', { query: '?raw', import: 'default' });
const cache = new Map<string, Promise<Article>>();

function keyFor(id: string) { return `../content/docs/${id}.md`; }

export function hasArticle(id: string): boolean { return Object.hasOwn(loaders, keyFor(id)); }

export function articleIdForPath(pathname: string): string {
  const id = pathname.replace(/^\/+|\/+$/g, '');
  return hasArticle(id) ? id : `${id}/index`;
}

export function loadArticle(id: string): Promise<Article> {
  const cached = cache.get(id);
  if (cached) return cached;
  const loader = loaders[keyFor(id)];
  if (!loader) return Promise.reject(new Error('This article does not exist.'));

  const pending = loader().then((raw) => {
    const match = /^---\r?\n([\s\S]*?)\r?\n---(?:\r?\n|$)([\s\S]*)$/.exec(raw);
    if (!match) throw new Error(`Missing article metadata: ${id}`);
    const metadata = parse(match[1]) as Record<string, unknown>;
    if (!metadata || typeof metadata.title !== 'string' || typeof metadata.description !== 'string'
      || !['guide', 'sdk', 'project'].includes(String(metadata.section))) {
      throw new Error(`Invalid article metadata: ${id}`);
    }
    const body = match[2];
    const tree = unified().use(remarkParse).use(remarkGfm).parse(body);
    const slugger = new GithubSlugger();
    const headings = tree.children.filter((node) => node.type === 'heading').map((node) => {
      const title = toString(node);
      return { id: slugger.slug(title), title, depth: node.depth, offset: node.position?.start.offset ?? 0 };
    });
    return {
      id, title: metadata.title, description: metadata.description, section: metadata.section as Section,
      body, headings, source: typeof metadata.source === 'string' ? metadata.source : `web/src/content/docs/${id}.md`,
    };
  }).catch((error) => { cache.delete(id); throw error; });
  cache.set(id, pending);
  return pending;
}

export async function loadAllArticles(): Promise<Article[]> {
  return Promise.all(Object.keys(loaders).map((key) => loadArticle(key.replace('../content/docs/', '').replace(/\.md$/, ''))));
}
