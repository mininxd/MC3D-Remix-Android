export interface SearchEntry {
  title: string;
  pageTitle: string;
  section: string;
  href: string;
  text: string;
}

export function plainText(markdown: string): string {
  return markdown
    .replace(/```[^\n]*\n/g, ' ')
    .replace(/```/g, ' ')
    .replace(/!\[([^\]]*)\]\([^)]*\)/g, '$1')
    .replace(/\[([^\]]+)\]\([^)]*\)/g, '$1')
    .replace(/<[^>]*>/g, ' ')
    .replace(/[#*`|>]/g, ' ')
    .replace(/\s+/g, ' ')
    .trim();
}

export function searchEntries(entries: SearchEntry[], query: string): SearchEntry[] {
  const normalized = query.trim().toLocaleLowerCase();
  const terms = normalized.split(/\s+/).filter(Boolean).slice(0, 12);
  if (!terms.length) return [];

  return entries
    .map((entry) => {
      const title = entry.title.toLocaleLowerCase();
      const pageTitle = entry.pageTitle.toLocaleLowerCase();
      const text = entry.text.toLocaleLowerCase();
      const haystack = `${title} ${pageTitle} ${text}`;
      if (!terms.every((term) => haystack.includes(term))) return { entry, score: 0 };
      const score = terms.reduce((total, term) => total + (title.includes(term) ? 12 : pageTitle.includes(term) ? 5 : 1), 0)
        + (title === normalized ? 30 : title.includes(normalized) ? 15 : 0)
        + (entry.href.includes('#') ? 1 : 0);
      return { entry, score };
    })
    .filter((result) => result.score > 0)
    .sort((a, b) => b.score - a.score || a.entry.title.localeCompare(b.entry.title))
    .slice(0, 15)
    .map((result) => result.entry);
}

export function excerpt(text: string, query: string): string {
  const term = query.trim().toLocaleLowerCase().split(/\s+/)[0] ?? '';
  const found = term ? text.toLocaleLowerCase().indexOf(term) : -1;
  const start = found > 45 ? found - 45 : 0;
  const segment = text.slice(start, start + 160);
  return `${start > 0 ? '…' : ''}${segment}${start + 160 < text.length ? '…' : ''}`;
}
