import * as React from "react";
import { CHEAT_LIST, DOC_SECTIONS, SDK_API_METHODS, TROUBLESHOOTING_ITEMS } from "@/data/docsData";
import { IconClose, IconSearch } from "@/components/icons";
import { Input } from "@/components/ui/input";
import { Button } from "@/components/ui/button";

interface SearchDialogProps {
  open: boolean;
  onClose: () => void;
  onSelectSection: (sectionId: string) => void;
}

export function SearchDialog({ open, onClose, onSelectSection }: SearchDialogProps) {
  const [query, setQuery] = React.useState("");
  const inputRef = React.useRef<HTMLInputElement>(null);

  React.useEffect(() => {
    if (!open) return;
    const prevOverflow = document.body.style.overflow;
    document.body.style.overflow = "hidden";
    const timer = window.setTimeout(() => inputRef.current?.focus(), 20);
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Escape") onClose();
    };
    window.addEventListener("keydown", onKey);
    return () => {
      window.clearTimeout(timer);
      document.body.style.overflow = prevOverflow;
      window.removeEventListener("keydown", onKey);
    };
  }, [open, onClose]);

  if (!open) return null;

  const q = query.trim().toLowerCase();
  const matchedSections = DOC_SECTIONS.filter(
    (s) =>
      !q ||
      s.title.toLowerCase().includes(q) ||
      s.summary.toLowerCase().includes(q) ||
      s.keywords.some((k) => k.includes(q))
  );
  const matchedFixes = q
    ? TROUBLESHOOTING_ITEMS.filter(
        (t) => t.question.toLowerCase().includes(q) || t.answer.toLowerCase().includes(q)
      )
    : [];

  const matchedCheats = q
    ? CHEAT_LIST.filter(
        (c) =>
          c.code.toLowerCase().includes(q) ||
          c.effect.toLowerCase().includes(q) ||
          (c.aliases?.some((a) => a.toLowerCase().includes(q)) ?? false)
      ).slice(0, 6)
    : [];

  const matchedSdkApis = q
    ? SDK_API_METHODS.filter(
        (m) =>
          m.name.toLowerCase().includes(q) ||
          m.signature.toLowerCase().includes(q) ||
          m.description.toLowerCase().includes(q)
      ).slice(0, 6)
    : [];

  const hasResults =
    matchedSections.length > 0 ||
    matchedFixes.length > 0 ||
    matchedCheats.length > 0 ||
    matchedSdkApis.length > 0;

  return (
    <div
      role="dialog"
      aria-modal="true"
      aria-label="Search documentation"
      className="fixed inset-0 z-50 flex items-start justify-center bg-black/50 p-3 pt-12 sm:pt-20"
      onClick={(e) => {
        if (e.target === e.currentTarget) onClose();
      }}
    >
      <div className="w-full max-w-lg overflow-hidden rounded-md border border-border bg-card shadow-lg">
        <div className="mc3-red-bar flex items-center justify-between px-4 py-2.5">
          <span className="font-display-mc3 text-sm font-semibold uppercase tracking-wider">
            Search Documentation
          </span>
          <button
            type="button"
            onClick={onClose}
            aria-label="Close search dialog"
            className="inline-flex h-10 w-10 items-center justify-center rounded-sm text-white hover:bg-white/15"
          >
            <IconClose className="h-4 w-4" />
          </button>
        </div>

        <div className="p-4">
          <label htmlFor="mc3-doc-search-modal" className="sr-only">
            Filter documentation topics
          </label>
          <div className="relative flex items-center">
            <IconSearch className="pointer-events-none absolute left-3 h-4 w-4 text-muted-foreground" />
            <Input
              ref={inputRef}
              id="mc3-doc-search-modal"
              type="search"
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              placeholder="Search OpenSL ES, green circle, Quick Chat, PublicCheat..."
              className="pl-9"
            />
          </div>

          <div className="mt-3 max-h-[55dvh] overflow-y-auto">
            {!hasResults ? (
              <div className="rounded-md border border-border bg-secondary/50 p-5 text-center">
                <p className="text-sm font-semibold text-foreground">No matching documentation found</p>
                <p className="mt-1 text-xs text-muted-foreground">
                  Try searching for install, headlights, Quick Chat, Vulkan, or OpenSL ES.
                </p>
                <Button
                  variant="outline"
                  size="sm"
                  className="mt-3"
                  onClick={() => setQuery("")}
                >
                  Clear search
                </Button>
              </div>
            ) : (
              <div className="flex flex-col gap-1.5">
                {matchedSections.map((section) => (
                  <button
                    key={section.id}
                    type="button"
                    onClick={() => {
                      onSelectSection(section.id);
                      onClose();
                    }}
                    className="flex min-h-12 w-full flex-col items-start rounded-md border border-transparent px-3 py-2.5 text-left hover:border-border hover:bg-secondary transition-colors"
                  >
                    <span className="text-sm font-semibold text-foreground">{section.title}</span>
                    <span className="text-xs text-muted-foreground">{section.summary}</span>
                  </button>
                ))}
                {matchedCheats.map((cheat) => (
                  <button
                    key={cheat.code}
                    type="button"
                    onClick={() => {
                      onSelectSection("cheats");
                      onClose();
                    }}
                    className="flex min-h-12 w-full flex-col items-start rounded-md border border-transparent px-3 py-2.5 text-left hover:border-border hover:bg-secondary transition-colors"
                  >
                    <span className="font-mono text-xs font-semibold text-primary">
                      Cheat: {cheat.code}
                    </span>
                    <span className="text-xs text-muted-foreground">{cheat.effect}</span>
                  </button>
                ))}
                {matchedSdkApis.map((api) => (
                  <button
                    key={api.name}
                    type="button"
                    onClick={() => {
                      onSelectSection("modding-sdk");
                      onClose();
                    }}
                    className="flex min-h-12 w-full flex-col items-start rounded-md border border-transparent px-3 py-2.5 text-left hover:border-border hover:bg-secondary transition-colors"
                  >
                    <span className="font-mono text-xs font-semibold text-primary">
                      SDK API: {api.name}
                    </span>
                    <span className="text-xs text-muted-foreground">{api.description}</span>
                  </button>
                ))}
                {matchedFixes.map((fix) => (
                  <button
                    key={fix.id}
                    type="button"
                    onClick={() => {
                      onSelectSection("troubleshooting");
                      onClose();
                    }}
                    className="flex min-h-12 w-full flex-col items-start rounded-md border border-transparent px-3 py-2.5 text-left hover:border-border hover:bg-secondary transition-colors"
                  >
                    <span className="text-xs font-semibold uppercase tracking-wide text-primary">
                      Troubleshooting
                    </span>
                    <span className="text-sm font-medium text-foreground">{fix.question}</span>
                  </button>
                ))}
              </div>
            )}
          </div>
        </div>
      </div>
    </div>
  );
}
