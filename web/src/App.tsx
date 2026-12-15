import * as React from "react";
import { HomePage } from "@/pages/HomePage";
import { DocsPage } from "@/pages/DocsPage";
import { AboutPage } from "@/pages/AboutPage";
import { SearchDialog } from "@/components/SearchDialog";
import { IconAbout, IconDocs, IconHome, IconSearch } from "@/components/icons";
import { DOC_SECTIONS } from "@/data/docsData";
import { cn } from "@/lib/utils";

type RouteKey = "home" | "docs" | "about";

interface RouteState {
  page: RouteKey;
  section: string;
}

function parseHash(): RouteState {
  const raw = window.location.hash.replace(/^#\/?/, "").trim();
  if (!raw || raw === "home") return { page: "home", section: "install" };
  if (raw === "about") return { page: "about", section: "install" };
  if (raw.startsWith("docs")) {
    const parts = raw.split("/");
    const sec = parts[1] && DOC_SECTIONS.some((s) => s.id === parts[1]) ? parts[1] : "install";
    return { page: "docs", section: sec };
  }
  return { page: "home", section: "install" };
}

export function App() {
  const [route, setRoute] = React.useState<RouteState>(() => parseHash());
  const [searchOpen, setSearchOpen] = React.useState(false);

  React.useEffect(() => {
    const onHashChange = () => setRoute(parseHash());
    window.addEventListener("hashchange", onHashChange);
    return () => window.removeEventListener("hashchange", onHashChange);
  }, []);

  React.useEffect(() => {
    const titleMap: Record<RouteKey, string> = {
      home: "MC3D Remix Android | Mobile Docs & About",
      docs: "Documentation | MC3D Remix Android",
      about: "About | MC3D Remix Android",
    };
    document.title = titleMap[route.page];
  }, [route.page]);

  const navigate = React.useCallback((page: RouteKey, section = "install") => {
    const nextHash = page === "docs" ? `#/docs/${section}` : `#/${page}`;
    if (window.location.hash !== nextHash) {
      window.location.hash = nextHash;
    } else {
      setRoute({ page, section });
    }
    window.scrollTo({ top: 0, behavior: "smooth" });
  }, []);

  const navItems: { key: RouteKey; label: string; href: string; icon: React.ComponentType<React.SVGProps<SVGSVGElement>> }[] = [
    { key: "home", label: "Home", href: "#/home", icon: IconHome },
    { key: "docs", label: "Docs", href: `#/docs/${route.section}`, icon: IconDocs },
    { key: "about", label: "About", href: "#/about", icon: IconAbout },
  ];

  return (
    <div className="flex min-h-dvh flex-col bg-background text-foreground">
      {/* Compact Sticky Top Header */}
      <header className="sticky top-0 z-40 border-b border-border bg-card/95 backdrop-blur-xs">
        <div className="mx-auto flex h-14 max-w-5xl items-center justify-between gap-3 px-4 sm:px-6">
          <a
            href="#/home"
            onClick={(e) => {
              e.preventDefault();
              navigate("home");
            }}
            className="flex min-h-11 items-center gap-2.5 text-foreground no-underline"
          >
            <img
              src="/favicon.png"
              alt=""
              width={28}
              height={28}
              className="h-7 w-7 rounded-sm border border-border object-cover"
            />
            <span className="font-display-mc3 text-base font-bold uppercase tracking-wide sm:text-lg">
              MC3D <span className="text-primary">Remix</span>
            </span>
          </a>

          {/* Desktop Primary Nav */}
          <nav aria-label="Primary navigation" className="hidden items-center gap-1 md:flex">
            {navItems.map((item) => {
              const active = route.page === item.key;
              return (
                <a
                  key={item.key}
                  href={item.href}
                  aria-current={active ? "page" : undefined}
                  onClick={(e) => {
                    e.preventDefault();
                    navigate(item.key, route.section);
                  }}
                  className={cn(
                    "inline-flex min-h-11 items-center rounded-md px-3.5 text-sm font-semibold transition-colors",
                    active
                      ? "bg-primary text-primary-foreground"
                      : "text-foreground hover:bg-secondary"
                  )}
                >
                  {item.label}
                </a>
              );
            })}
          </nav>

          {/* Search trigger button (works on mobile & desktop) */}
          <button
            type="button"
            onClick={() => setSearchOpen(true)}
            aria-label="Search documentation"
            className="inline-flex min-h-11 items-center gap-2 rounded-md border border-input bg-secondary/70 px-3 text-xs font-semibold text-foreground hover:bg-secondary transition-colors sm:text-sm"
          >
            <IconSearch className="h-4 w-4 text-primary" />
            <span>Search</span>
          </button>
        </div>
      </header>

      {/* Main Content (reserves generous bottom padding so mobile bottom nav never overlaps) */}
      <main className="mx-auto w-full max-w-5xl flex-1 px-4 pt-5 pb-24 sm:px-6 sm:pt-8 md:pb-12">
        {route.page === "home" && (
          <HomePage
            onNavigateDocs={(sec) => navigate("docs", sec ?? "install")}
            onNavigateAbout={() => navigate("about")}
          />
        )}
        {route.page === "docs" && (
          <DocsPage
            activeSection={route.section}
            onSelectSection={(sec) => navigate("docs", sec)}
          />
        )}
        {route.page === "about" && (
          <AboutPage onNavigateDocs={(sec) => navigate("docs", sec ?? "install")} />
        )}
      </main>

      {/* Compact Content-Driven Footer */}
      <footer className="border-t border-border bg-card pb-20 md:pb-0">
        <div className="mx-auto flex max-w-5xl flex-col gap-3 px-4 py-5 text-xs text-muted-foreground sm:flex-row sm:items-center sm:justify-between sm:px-6">
          <div className="font-medium text-foreground">
            MC3D Remix Android (Unofficial Static Recompilation Port)
          </div>
          <div className="flex flex-wrap items-center gap-4">
            <a
              href="#/docs/install"
              onClick={(e) => {
                e.preventDefault();
                navigate("docs", "install");
              }}
              className="hover:text-primary"
            >
              Docs
            </a>
            <a
              href="#/about"
              onClick={(e) => {
                e.preventDefault();
                navigate("about");
              }}
              className="hover:text-primary"
            >
              About
            </a>
            <a
              href="https://github.com/mininxd/MC3D-Remix-Android"
              target="_blank"
              rel="noopener noreferrer"
              className="hover:text-primary"
            >
              GitHub
            </a>
          </div>
        </div>
      </footer>

      {/* Mobile Bottom Navigation Bar (one-thumb primary destinations, >=48px targets) */}
      <nav
        aria-label="Mobile navigation"
        className="safe-bottom fixed inset-x-0 bottom-0 z-40 border-t border-border bg-card md:hidden"
      >
        <div className="mx-auto grid max-w-md grid-cols-4 gap-1 px-2 pt-1.5">
          {navItems.map((item) => {
            const Icon = item.icon;
            const active = route.page === item.key;
            return (
              <a
                key={item.key}
                href={item.href}
                aria-current={active ? "page" : undefined}
                onClick={(e) => {
                  e.preventDefault();
                  navigate(item.key, route.section);
                }}
                className={cn(
                  "flex min-h-12 flex-col items-center justify-center gap-0.5 rounded-sm text-[11px] font-semibold transition-colors",
                  active ? "text-primary bg-primary/10" : "text-muted-foreground hover:text-foreground"
                )}
              >
                <Icon className="h-5 w-5" />
                <span>{item.label}</span>
              </a>
            );
          })}
          <button
            type="button"
            onClick={() => setSearchOpen(true)}
            className="flex min-h-12 flex-col items-center justify-center gap-0.5 rounded-sm text-[11px] font-semibold text-muted-foreground hover:text-foreground transition-colors"
          >
            <IconSearch className="h-5 w-5" />
            <span>Search</span>
          </button>
        </div>
      </nav>

      <SearchDialog
        open={searchOpen}
        onClose={() => setSearchOpen(false)}
        onSelectSection={(sec) => navigate("docs", sec)}
      />
    </div>
  );
}

export default App;
