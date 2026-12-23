import { Children, Component, isValidElement, useEffect, useId, useRef, useState, type ReactNode, type ErrorInfo } from 'react';
import { Link } from 'react-router-dom';
import { Icon, type IconName } from './Icon';

export function PageHeader({ title, description, back, label }: { title: string; description?: string; back?: string; label?: string }) {
  return <header className="page-heading">
    {back && <Link className="back-link" to={back}><Icon name="back" size={17} />{label ?? 'Back'}</Link>}
    <h1>{title}</h1>
    {description && <p>{description}</p>}
  </header>;
}

export function Group({ title, description, children, className = '' }: { title: string; description?: string; children: ReactNode; className?: string }) {
  const id = useId();
  return <section className={`task-section ${className}`} aria-labelledby={id}>
    <div className="section-heading"><h2 id={id}>{title}</h2>{description && <p>{description}</p>}</div>
    <ul className="group-card">{children}</ul>
  </section>;
}

export function TaskRow({ to, title, description, icon, external = false }: { to: string; title: string; description?: string; icon?: IconName; external?: boolean }) {
  const content = <>
    {icon && <span className="row-icon"><Icon name={icon} size={21} /></span>}
    <span className="row-content"><span className="row-title">{title}</span>{description && <span className="row-description">{description}</span>}</span>
    <Icon name="chevron" size={17} />
  </>;
  return <li className="task-row">{external ? <a href={to}>{content}</a> : <Link to={to}>{content}</Link>}</li>;
}

export function Note({ title, children }: { title?: string; children: ReactNode }) {
  return <aside className="note"><Icon name="info" size={19} /><div>{title && <strong>{title}</strong>}<div>{children}</div></div></aside>;
}

export function SegmentedControl<T extends string>({ value, onChange, options, label }: { value: T; onChange: (value: T) => void; options: { value: T; label: string }[]; label: string }) {
  const name = useId();
  return <fieldset className="segmented-control"><legend className="sr-only">{label}</legend>{options.map((option) =>
    <label key={option.value} className={value === option.value ? 'is-selected' : ''}>
      <input type="radio" name={name} value={option.value} checked={value === option.value} onChange={() => onChange(option.value)} />
      <span>{option.label}</span>
    </label>,
  )}</fieldset>;
}

export function Sheet({ open, onClose, title, children, className = '' }: { open: boolean; onClose: () => void; title: string; children: ReactNode; className?: string }) {
  const ref = useRef<HTMLDialogElement>(null);
  const titleId = useId();
  useEffect(() => {
    const dialog = ref.current;
    if (!dialog) return;
    if (open && !dialog.open) dialog.showModal();
    else if (!open && dialog.open) dialog.close();
  }, [open]);
  return <dialog ref={ref} className={`sheet ${className}`} aria-labelledby={titleId} onClose={onClose} onCancel={(event) => { event.preventDefault(); onClose(); }} onClick={(event) => {
    if (event.target !== event.currentTarget) return;
    const bounds = event.currentTarget.getBoundingClientRect();
    if (event.clientX < bounds.left || event.clientX > bounds.right || event.clientY < bounds.top || event.clientY > bounds.bottom) onClose();
  }}>
    <div className="sheet-handle" aria-hidden="true" />
    <header className="sheet-heading"><h2 id={titleId}>{title}</h2><button type="button" className="icon-button" onClick={onClose} aria-label={`Close ${title}`}><Icon name="close" /></button></header>
    <div className="sheet-body">{children}</div>
  </dialog>;
}

export function CopyButton({ text, label = 'Copy', compact = false }: { text: string; label?: string; compact?: boolean }) {
  const [status, setStatus] = useState<'idle' | 'copying' | 'copied' | 'error'>('idle');
  useEffect(() => {
    if (status !== 'copied' && status !== 'error') return;
    const timeout = window.setTimeout(() => setStatus('idle'), 2400);
    return () => window.clearTimeout(timeout);
  }, [status]);
  async function copy() {
    setStatus('copying');
    try { await navigator.clipboard.writeText(text); setStatus('copied'); }
    catch { setStatus('error'); }
  }
  return <span className="copy-control">
    <button type="button" className={compact ? 'icon-button copy-compact' : 'copy-button'} onClick={copy} disabled={status === 'copying'} aria-label={status === 'copied' ? 'Copied' : label}>
      <Icon name={status === 'copied' ? 'check' : 'copy'} size={17} />
      {!compact && <span>{status === 'copied' ? 'Copied' : status === 'error' ? 'Try again' : label}</span>}
    </button>
    <span className={status === 'error' ? 'copy-error' : 'sr-only'} role="status">{status === 'copied' ? 'Copied to clipboard.' : status === 'error' ? 'Could not copy. Select the text to copy it manually.' : ''}</span>
  </span>;
}

function nodeText(node: ReactNode): string {
  return Children.toArray(node).map((child): string => {
    if (typeof child === 'string' || typeof child === 'number') return String(child);
    return isValidElement<{ children?: ReactNode }>(child) ? nodeText(child.props.children) : '';
  }).join('');
}

export function CodeBlock({ children }: { children?: ReactNode }) {
  const child = Children.toArray(children)[0];
  const language = isValidElement<{ className?: string }>(child) ? child.props.className?.match(/language-([\w-]+)/)?.[1] : undefined;
  const names: Record<string, string> = { bash: 'Shell', sh: 'Shell', ts: 'TypeScript', typescript: 'TypeScript', json: 'JSON', lua: 'Lua', text: 'Text' };
  return <figure className="code-block"><figcaption className="code-toolbar"><span>{language ? names[language] ?? language : 'Code'}</span><CopyButton text={nodeText(children)} label="Copy code" /></figcaption><pre tabIndex={0} aria-label="Code sample, horizontally scrollable">{children}</pre></figure>;
}

export function LoadingPage({ message = 'Opening page…' }: { message?: string }) {
  return <div className="loading-page" role="status"><span className="loading-mark" aria-hidden="true" />{message}</div>;
}

export class PageErrorBoundary extends Component<{ children: ReactNode; embedded?: boolean }, { failed: boolean }> {
  state = { failed: false };
  static getDerivedStateFromError() { return { failed: true }; }
  componentDidCatch(error: Error, _info: ErrorInfo) { console.error('Could not open this page:', error); }
  render() {
    if (!this.state.failed) return this.props.children;
    if (this.props.embedded) return <div className="embedded-error" role="alert"><p>This part of the page couldn’t load. Check your connection and reload to try again.</p><button className="secondary-button" type="button" onClick={() => window.location.reload()}>Reload page</button></div>;
    return <div className="player-page"><PageHeader title="This page couldn’t open" description="The connection may have dropped, or the website may have been updated." /><div className="content-card"><p>Reload the page to try again. Your installed game and mods are not affected.</p><button className="primary-button" type="button" onClick={() => window.location.reload()}>Reload page</button><p><a href="/">Back to home</a></p></div></div>;
  }
}
