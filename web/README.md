# MC3D Remix player website

Vite + React + TypeScript, with mobile-first Miuix-style web components. The website borrows grouped rows, large titles, simple segmented choices, and detail sheets from the Android mod launcher. It does not use the Kotlin/Compose Miuix library or Astro.

The Android app, native engine, and server are independent of this website. The standalone SDK installer is maintained at the repository root, with its CLI and definitions in `modsdk/`.

## Run

Use Node.js 22.12 or newer. In `web/`:

```bash
npm install
npm run dev
```

Open `http://localhost:5173`. Vite listens on the local network too; use the network address it prints to open the site on your phone. Clipboard access may need HTTPS on a remote device; failed copying shows manual-copy guidance.

`npm run build` bundles the site to `dist/`; `npm run preview` serves that output. These are instructions for later, not commands run during this refactor. No project install/postinstall hook builds the website.

## Player routes

- `/`: download and grouped getting-started tasks.
- `/help`: plain-language help topics and local topic filtering.
- `/help/install`: four navigable setup steps, with browser-history support.
- `/help/requirements`: phone and game-file requirements.
- `/help/controls`: touch and controller bindings.
- `/help/multiplayer`: playing online and staging a race.
- `/help/audio`: graphics and audio settings.
- `/help/cheats`: code filtering, copying, and room rules.
- `/help/fix/:problem`: one problem and its recommended next steps.
- `/mods` and `/mods/install`: installing and managing mods in the Android app.
- `/docs`: the separate MCDK creator manual, GitHub shell-installation instructions, and API reference. The installed commands are `mcdk` and its alias `mc3dk`.
- `/about`, `/development`, and `/search`: project information and search.

Legacy `/guide` routes and the old Kotlin/Wasm hash destinations redirect to the relevant player pages. The site is a client-rendered app; Vercel rewrites non-asset requests to `index.html`, and React shows the not-found screen for unknown routes. A client-rendered 404 has the shell’s HTTP status, not a server-generated 404 status.

## Mobile behavior

The base CSS is the phone layout. Wider viewports gain spacing, side-by-side home task groups, desktop navigation, and finally an SDK-only sidebar at content-driven breakpoints.

- Home / Help / SDK bottom navigation stays within thumb reach. Player mod-installation help remains available from Home.
- Safe-area insets and reserved bottom space keep content above the navigation.
- Setup shows one step at a time, with full-width primary actions on phones.
- Search and appearance use native modal dialogs styled as bottom sheets.
- The visual viewport constrains sheets when an on-screen keyboard opens; the bottom navigation hides while editing with the keyboard visible.
- Search fields use a 16px base size to avoid small-input zoom on iOS.
- Native radios support touch, keyboard, and visible focus. Primary controls have at least 44px targets.
- Code and tables scroll inside their own containers rather than widening the page.
- Normal player pages never show the SDK sidebar or API filters.
- There are no fake browser controls for installed Android mods.

## Source map

- `src/App.tsx`: application shell, routing, sheets, and old-link compatibility.
- `src/pages/`: player pages and the lazy-loaded article reader.
- `src/components/`: semantic React components, Markdown rendering, search, and theme preferences.
- `src/data/help.ts`: problem-specific help content.
- `src/data/cheats.ts`: code reference shared with search. `Rjnr` preserves its exact case on display and copy, and is the only entry with a Case Sensitive badge.
- `src/data/navigation.ts`: SDK ordering and project links.
- `src/content/docs/`: retained source articles, including the full SDK manual.
- `src/lib/content.ts`: validated YAML frontmatter, lazy Markdown loading, and heading extraction.
- `src/lib/search-index.ts`: locally constructed search entries, loaded on the first query.
- `src/styles/global.css`: theme tokens and mobile-first responsive styles.

SDK articles remain self-contained Markdown. They are checked against the SDK README, CLI source, `mc3.d.ts`, and `mc3_types.lua` when edited. Heading slugs use the same GitHub-slugger convention for the rendered articles and their search results. Markdown is rendered without raw HTML execution.

Search separates player help from SDK results by default. Nothing is sent to a search service. The heavy Markdown reader and all-article index stay outside the initial player-page flow.

The existing PNG logo is reused directly, with no black CSS background. Its source remains under `src/wasmJsMain/resources/` to avoid modifying the supplied binary asset. Old ignored Astro/Gradle caches are not part of the build and have not been deleted.

## Design direction

Reading this as a mobile player companion for ordinary Android users, using the existing mod launcher’s Miuix visual language. Energy / rhythm / motion: **1 / 2 / 1**.

- Rounded grouped panels connect related tasks, rather than boxing every paragraph.
- Familiar blue action surfaces follow Miuix conventions; the supplied game logo carries the project identity.
- System fonts and sentence-case labels prioritize familiar reading over a developer-tool aesthetic.
- Chevrons indicate rows that open another page. Icons identify the actual task, not decorative features.
- A prominent download action gives the homepage one primary job; architecture and creator tools are secondary.
- Light/dark appearance follows the device until a user chooses otherwise.
- Only modal sheets use an elevation shadow. There are no looping animations, decorative illustrations, or invented usage numbers.

## Deployment

Both Vercel configurations serve `dist/`, with immutable caching limited to Vite’s hashed `/assets/` files. The repository-root config installs dependencies in `web/`; the nested config works with `web/` as the Vercel project root.

The website GitHub Actions workflow is updated for Vite and locked npm dependencies. Its build runs only when that workflow is invoked, not as part of the local changes here.

## Delivery gate: source inspection only

- Scope PASS: the website refactor leaves the Android app and game runtime unchanged. The SDK installer is a separately requested change.
- Content PASS: player tasks use existing setup/mod-launcher behavior; the SDK source articles are retained.
- Design intent PASS: mobile-first grouped tasks and Miuix-style sheets have the reasons recorded above.
- Interaction wiring PASS by source inspection: navigation has real routes, downloads link to GitHub releases, theme choices persist, search has loading/empty/error paths, mod actions are instructions only, and copy failures have feedback.
- Runtime, mobile rendering, focus behavior, actual contrast ratios, and browser click-through NOT RUN at the user’s request. No claim of a fully verified delivery gate or measured performance is made.

The only authorized local command is `npm install`. No build, test, type-check, development server, or browser automation is run for this refactor.
