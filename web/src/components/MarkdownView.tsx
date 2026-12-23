import ReactMarkdown from 'react-markdown';
import { Link } from 'react-router-dom';
import remarkGfm from 'remark-gfm';
import rehypeSlug from 'rehype-slug';
import rehypeHighlight from 'rehype-highlight';
import { CodeBlock } from './UI';
import { playerRoute } from '../lib/routes';

export function MarkdownView({ body }: { body: string }) {
  return <div className="markdown"><ReactMarkdown
    remarkPlugins={[remarkGfm]}
    rehypePlugins={[rehypeSlug, [rehypeHighlight, { detect: false, ignoreMissing: true }]]}
    skipHtml
    components={{
      a: ({ href, children, ...props }) => {
        const { node: _node, ...attributes } = props;
        if (href?.startsWith('/') && !href.startsWith('//')) {
          const [path, fragment] = href.split('#');
          return <Link to={playerRoute(path, fragment ? `#${fragment}` : '')} {...attributes}>{children}</Link>;
        }
        return href?.startsWith('#') ? <Link to={href} {...attributes}>{children}</Link> : <a href={href} {...attributes}>{children}</a>;
      },
      h1: ({ children }) => <h2>{children}</h2>,
      h2: ({ id, children }) => <h2 id={id}>{children}{id && <a className="heading-anchor" href={`#${id}`} aria-label="Link to this section">#</a>}</h2>,
      h3: ({ id, children }) => <h3 id={id}>{children}{id && <a className="heading-anchor" href={`#${id}`} aria-label="Link to this section">#</a>}</h3>,
      pre: ({ children }) => <CodeBlock>{children}</CodeBlock>,
      table: ({ children }) => <div className="table-container" role="region" aria-label="Reference table, horizontally scrollable" tabIndex={0}><table>{children}</table></div>,
      img: ({ alt }) => <span>{alt || 'Image'}</span>,
    }}
  >{body}</ReactMarkdown></div>;
}
