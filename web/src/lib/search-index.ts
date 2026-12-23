import { loadAllArticles } from './content';
import { routeForArticle } from './routes';
import { cheats } from '../data/cheats';
import { helpTopics } from '../data/help';
import { plainText, type SearchEntry } from './search';

let pending: Promise<SearchEntry[]> | undefined;

export function loadSearchIndex(): Promise<SearchEntry[]> {
  if (pending) return pending;
  pending = loadAllArticles().then((articles) => {
    const entries: SearchEntry[] = [
      { title: 'Download for Android', pageTitle: 'Home', section: 'Player help', href: '/', text: 'Download the APK from GitHub Releases. Android 10 or newer, ARM64 and Vulkan 1.1. Bring your own game files.' },
      { title: 'Install a mod ZIP', pageTitle: 'Mods', section: 'Player help', href: '/mods/install', text: 'Open MC3DR Mods, tap the plus button, import your ZIP, turn the switch on, and launch the game.' },
      { title: 'Will it work on my phone?', pageTitle: 'Phone requirements', section: 'Player help', href: '/help/requirements', text: 'Android 10, 64-bit ARM arm64-v8a, Vulkan 1.1 graphics. Check device requirements.' },
    ];
    for (const topic of helpTopics) entries.push({ title: topic.title, pageTitle: 'Help', section: 'Player help', href: `/help/fix/${topic.id}`, text: `${topic.description} ${topic.steps.join(' ')}` });
    for (const article of articles) {
      const section = article.section === 'sdk' || article.id === 'development' ? 'Modding SDK' : 'Player help';
      entries.push({ title: article.title, pageTitle: article.title, section, href: routeForArticle(article.id), text: plainText(`${article.description} ${article.body}`) });
      article.headings.forEach((heading, index) => {
        if (heading.depth > 3) return;
        const end = article.headings[index + 1]?.offset ?? article.body.length;
        entries.push({ title: heading.title, pageTitle: article.title, section, href: routeForArticle(article.id, `#${heading.id}`), text: plainText(article.body.slice(heading.offset, end)) });
      });
    }
    for (const cheat of cheats) entries.push({ title: cheat.code, pageTitle: 'Cheat codes', section: 'Player help', href: `/help/cheats#cheat-${cheat.code.toLowerCase()}`, text: `${cheat.effect} ${cheat.aliases.join(' ')}${cheat.caseSensitive ? ' Case Sensitive. Enter exactly Rjnr: uppercase R, lowercase jnr.' : ''}` });
    return entries;
  }).catch((error) => { pending = undefined; throw error; });
  return pending;
}
