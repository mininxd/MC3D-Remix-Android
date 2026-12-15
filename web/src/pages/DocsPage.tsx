import * as React from "react";
import {
  CHEAT_LIST,
  DOC_SECTIONS,
  QUICK_CHAT_BANK_1,
  QUICK_CHAT_BANK_2,
  TROUBLESHOOTING_ITEMS,
} from "@/data/docsData";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Badge } from "@/components/ui/badge";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Tabs, TabsContent, TabsList, TabsTrigger } from "@/components/ui/tabs";
import { Accordion } from "@/components/ui/accordion";
import { IconSearch } from "@/components/icons";
import { cn } from "@/lib/utils";

interface DocsPageProps {
  activeSection: string;
  onSelectSection: (sectionId: string) => void;
}

export function DocsPage({ activeSection, onSelectSection }: DocsPageProps) {
  const [filterText, setFilterText] = React.useState("");
  const [cheatFilter, setCheatFilter] = React.useState<"all" | "port" | "native">("all");
  const [cheatQuery, setCheatQuery] = React.useState("");
  const [arcadeTipOpen, setArcadeTipOpen] = React.useState(false);
  const q = filterText.trim().toLowerCase();

  React.useEffect(() => {
    if (!arcadeTipOpen) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Escape") setArcadeTipOpen(false);
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [arcadeTipOpen]);

  const filteredCheats = CHEAT_LIST.filter((c) => {
    if (cheatFilter === "port" && c.category !== "port") return false;
    if (cheatFilter === "native" && c.category !== "native") return false;
    const cq = cheatQuery.trim().toLowerCase();
    if (!cq) return true;
    return (
      c.code.toLowerCase().includes(cq) ||
      c.effect.toLowerCase().includes(cq) ||
      (c.aliases?.some((a) => a.toLowerCase().includes(cq)) ?? false)
    );
  });

  const visibleSections = DOC_SECTIONS.filter(
    (s) =>
      !q ||
      s.title.toLowerCase().includes(q) ||
      s.summary.toLowerCase().includes(q) ||
      s.keywords.some((k) => k.includes(q))
  );

  const currentSectionId = visibleSections.some((s) => s.id === activeSection)
    ? activeSection
    : visibleSections[0]?.id ?? "";

  const currentMeta = DOC_SECTIONS.find((s) => s.id === currentSectionId);

  return (
    <div className="flex flex-col gap-5">
      {/* MC3 Red Title Banner */}
      <div className="overflow-hidden rounded-md border border-border bg-card">
        <div className="mc3-red-bar px-4 py-2.5 sm:px-6">
          <h1 className="font-display-mc3 text-xl font-bold uppercase tracking-wide sm:text-2xl">
            Documentation
          </h1>
        </div>
        <div className="flex flex-col gap-3 p-4 sm:flex-row sm:items-center sm:justify-between sm:px-6">
          <p className="text-sm text-muted-foreground">
            Setup, online multiplayer rooms, controls, fair-play cheat rules, and audio/GPU tuning.
          </p>
          <div className="relative w-full sm:w-64">
            <label htmlFor="docs-filter-input" className="sr-only">
              Filter documentation chapters
            </label>
            <IconSearch className="pointer-events-none absolute left-3 top-1/2 h-4 w-4 -translate-y-1/2 text-muted-foreground" />
            <Input
              id="docs-filter-input"
              type="search"
              value={filterText}
              onChange={(e) => setFilterText(e.target.value)}
              placeholder="Filter chapters..."
              className="pl-9"
            />
          </div>
        </div>
      </div>

      {/* Mobile horizontal chapter selector (sticky thumb-friendly strip) */}
      <nav aria-label="Documentation chapters" className="lg:hidden">
        <div className="flex gap-2 overflow-x-auto pb-1">
          {visibleSections.map((sec) => {
            const selected = sec.id === currentSectionId;
            return (
              <button
                key={sec.id}
                type="button"
                aria-current={selected ? "page" : undefined}
                onClick={() => onSelectSection(sec.id)}
                className={cn(
                  "min-h-11 shrink-0 rounded-md border px-3.5 py-2 text-xs font-semibold uppercase tracking-wide transition-colors",
                  selected
                    ? "border-primary bg-primary text-primary-foreground"
                    : "border-border bg-card text-foreground hover:bg-secondary"
                )}
              >
                {sec.shortTitle}
              </button>
            );
          })}
        </div>
      </nav>

      {visibleSections.length === 0 ? (
        <Card className="p-6 text-center">
          <p className="text-sm font-semibold text-foreground">No chapters match &quot;{filterText}&quot;</p>
          <p className="mt-1 text-xs text-muted-foreground">
            Clear the filter to browse all seven documentation sections.
          </p>
          <Button variant="outline" size="sm" className="mt-4" onClick={() => setFilterText("")}>
            Show all chapters
          </Button>
        </Card>
      ) : (
        <div className="grid gap-6 lg:grid-cols-[230px_minmax(0,1fr)] lg:items-start">
          {/* Desktop sticky sidebar */}
          <aside className="hidden lg:sticky lg:top-20 lg:block">
            <nav
              aria-label="Documentation sidebar"
              className="flex flex-col gap-1 rounded-md border border-border bg-card p-2"
            >
              {visibleSections.map((sec) => {
                const selected = sec.id === currentSectionId;
                return (
                  <button
                    key={sec.id}
                    type="button"
                    aria-current={selected ? "page" : undefined}
                    onClick={() => onSelectSection(sec.id)}
                    className={cn(
                      "flex min-h-11 w-full items-center justify-between rounded-sm px-3 py-2 text-left text-sm font-medium transition-colors",
                      selected
                        ? "bg-primary text-primary-foreground font-semibold"
                        : "text-foreground hover:bg-secondary"
                    )}
                  >
                    <span>{sec.shortTitle}</span>
                  </button>
                );
              })}
            </nav>
          </aside>

          {/* Active Chapter Body */}
          <article className="min-w-0 flex flex-col gap-5">
            {currentMeta && (
              <div className="flex flex-col gap-1">
                <h2 className="font-display-mc3 text-2xl font-bold uppercase tracking-tight text-foreground sm:text-3xl">
                  {currentMeta.title}
                </h2>
                <p className="text-sm text-muted-foreground">{currentMeta.summary}</p>
              </div>
            )}

            {currentSectionId === "install" && (
              <div className="flex flex-col gap-4">
                <Card>
                  <CardHeader>
                    <CardTitle>System Requirements</CardTitle>
                  </CardHeader>
                  <CardContent>
                    <ul className="flex flex-col gap-2 text-sm text-foreground">
                      <li>Android 10+ (API 29 or higher), 64-bit ARM (`arm64-v8a`) processor.</li>
                      <li>GPU with Vulkan 1.1 support.</li>
                      <li>Your own legal original Xbox copy of Midnight Club 3: DUB Edition Remix (`.iso` or extracted folder).</li>
                      <li>Physical Xbox or Bluetooth controller recommended; full touch controls are also built in.</li>
                    </ul>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Folder Placement &amp; Verify Files</CardTitle>
                    <CardDescription>
                      The engine discovers `.iso` images and extracted Xbox game assets automatically.
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-3 text-sm text-muted-foreground">
                    <div className="overflow-x-auto rounded-sm border border-border bg-secondary p-3 font-mono text-xs text-foreground">
                      /storage/emulated/0/mc3dr/
                      <br />
                      &nbsp;&nbsp;default.xbe (or MC3DR.iso)
                      <br />
                      &nbsp;&nbsp;assets_x.dat
                    </div>
                    <p>
                      Open <strong className="text-foreground">Main Menu &gt; Options &gt; Verify Files</strong>{" "}
                      (placed directly before Credits, available only in Main Menu Settings and not
                      during in-game pause). The native screen checks asset completeness while
                      explicitly excluding your local game options file.
                    </p>
                  </CardContent>
                </Card>
              </div>
            )}

            {currentSectionId === "multiplayer" && (
              <div className="flex flex-col gap-4">
                <Card>
                  <CardHeader>
                    <div className="flex flex-wrap gap-2">
                      <Badge variant="room">Green Map Circle</Badge>
                      <Badge variant="arcade">Gold Arcade Line 5</Badge>
                    </div>
                    <CardTitle>Optional Race Room Lifecycle</CardTitle>
                    <CardDescription>
                      Multiplayer racing operates exclusively on optional races (red circles) during
                      Online Career Cruise.
                    </CardDescription>
                  </CardHeader>
                  <CardContent>
                    <ol className="flex flex-col gap-3 text-sm text-foreground">
                      <li>
                        <span className="font-semibold">1. Create a Room:</span> Drive to any red
                        optional race circle and tap <code className="font-mono text-xs">Flash Headlights</code>.
                        The map circle and 3D smoke flare turn green for every player in the city, even
                        for guests who do not yet have that red circle unlocked in their own career save.
                      </li>
                      <li>
                        <span className="font-semibold">2. Join a Room:</span> Other players drive into
                        the green flare and tap <code className="font-mono text-xs">Flash Headlights</code>{" "}
                        to join. The native flare displays Online Room, the race name, host prompt, a
                        multi-line player list with <code className="font-mono text-xs">(host)</code>, and
                        a gold <code className="font-mono text-xs">Arcade Mode</code> banner on Line 5 if active.
                      </li>
                      <li>
                        <span className="font-semibold">3. Start the Race:</span> The host holds{" "}
                        <code className="font-mono text-xs">Flash Headlights</code> to launch. If nobody else
                        joined, the race starts as a regular single-player race so pausing works normally.
                      </li>
                      <li>
                        <span className="font-semibold">4. Synchronized Grid &amp; Countdown:</span>{" "}
                        Joined racers take road-probed staggered grid positions (`vehCarSim::PlaceOnRoad`),
                        wait together on MC3&apos;s native loading screen, and hold before 3-2-1-GO! with
                        a centered native <code className="font-mono text-xs">Waiting for players (1/2)</code>{" "}
                        banner until everyone exits the pre-race preview camera.
                      </li>
                    </ol>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Native Server Status Window</CardTitle>
                  </CardHeader>
                  <CardContent className="text-sm leading-relaxed text-muted-foreground">
                    Inside <strong className="text-foreground">Options &gt; Networking &gt; Server Status</strong>,
                    connection details render natively in MC3&apos;s red-header Credits layout with
                    left-right key/value rows. Tap the center of the Server Status window to copy
                    your User ID directly to the Android clipboard.
                  </CardContent>
                </Card>
              </div>
            )}

            {currentSectionId === "controls" && (
              <Tabs defaultValue="touch">
                <TabsList aria-label="Control scheme selector">
                  <TabsTrigger value="touch">Touchscreen</TabsTrigger>
                  <TabsTrigger value="gamepad">Xbox / Bluetooth Gamepad</TabsTrigger>
                </TabsList>

                <TabsContent value="touch">
                  <Card>
                    <CardHeader>
                      <CardTitle>Touchscreen Layout</CardTitle>
                      <CardDescription>
                        Customize positions and visibility inside Options &gt; Touchscreen Options.
                      </CardDescription>
                    </CardHeader>
                    <CardContent className="flex flex-col gap-3 text-sm text-foreground">
                      <ul className="flex flex-col gap-2">
                        <li>
                          <strong>Quick Chat button:</strong> Outline button placed on the touch layer;
                          tap to pick any of the 8 quick chat messages rendered natively at top-right HUD.
                        </li>
                        <li>
                          <strong>Hydraulics button:</strong> Dedicated outline touch control for
                          equipped vehicles.
                        </li>
                        <li>
                          <strong>Brake cancels Lock Gas:</strong> Hold Brake for 200ms to release
                          locked accelerator immediately.
                        </li>
                        <li>
                          <strong>Auto-Weight:</strong> Disabled by default in Touchscreen Options for
                          predictable bike and car handling.
                        </li>
                      </ul>
                    </CardContent>
                  </Card>
                </TabsContent>

                <TabsContent value="gamepad">
                  <Card>
                    <CardHeader>
                      <CardTitle>Right-Stick Native Quick Chat</CardTitle>
                      <CardDescription>
                        Flick Right Stick Up or Down to open a 4-way native HUD bank. A 350ms open
                        grace period lets you rotate to your message before release-to-send triggers.
                      </CardDescription>
                    </CardHeader>
                    <CardContent className="grid gap-4 sm:grid-cols-2">
                      <div className="rounded-sm border border-border bg-secondary/50 p-3.5">
                        <div className="font-display-mc3 text-sm font-semibold uppercase text-primary">
                          RS Up (Bank 1/2)
                        </div>
                        <dl className="mt-2 flex flex-col gap-1.5 text-sm">
                          {QUICK_CHAT_BANK_1.map((item) => (
                            <div key={item.dir} className="flex justify-between gap-2">
                              <dt className="font-mono text-xs text-muted-foreground">{item.dir}</dt>
                              <dd className="font-medium text-foreground">{item.text}</dd>
                            </div>
                          ))}
                        </dl>
                      </div>
                      <div className="rounded-sm border border-border bg-secondary/50 p-3.5">
                        <div className="font-display-mc3 text-sm font-semibold uppercase text-primary">
                          RS Down (Bank 2/2)
                        </div>
                        <dl className="mt-2 flex flex-col gap-1.5 text-sm">
                          {QUICK_CHAT_BANK_2.map((item) => (
                            <div key={item.dir} className="flex justify-between gap-2">
                              <dt className="font-mono text-xs text-muted-foreground">{item.dir}</dt>
                              <dd className="font-medium text-foreground">{item.text}</dd>
                            </div>
                          ))}
                        </dl>
                      </div>
                    </CardContent>
                  </Card>
                </TabsContent>
              </Tabs>
            )}

            {currentSectionId === "cheats" && (
              <div className="flex flex-col gap-4">
                <Card>
                  <CardHeader>
                    <CardTitle>Public Room Lock &amp; PublicCheat Isolation</CardTitle>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-3 text-sm leading-relaxed text-foreground">
                    <p>
                      When any gameplay-altering cheat is enabled (such as infinite/auto-recharge
                      nitro or forced specials), joining the standard <code className="font-mono text-xs">Public</code>{" "}
                      room is locked. Career Cruise automatically routes cheated sessions to{" "}
                      <code className="font-mono text-xs">PublicCheat</code>, while custom room names
                      remain available for private lobbies with friends.
                    </p>
                    <p>
                      <strong className="text-foreground">Arcade Mode exception:</strong> The Arcade
                      power-ups cheat is allowed inside the Public room. It only activates in a
                      multiplayer race when the room host enables it, and the flare displays{" "}
                      <Badge variant="arcade">Arcade Mode</Badge> so joining racers know before launch.
                    </p>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Fair-Play Special Rules</CardTitle>
                  </CardHeader>
                  <CardContent className="text-sm leading-relaxed text-muted-foreground">
                    Because Zone slows down local time, Zone specials are disabled in multiplayer
                    races. When a race lobby includes any Tuner, Sport Bike, Exotic, or forced-Zone
                    setup, all specials and the HUD special gauge hide automatically for every racer
                    in that race. Roar and Agro remain active in non-Zone rooms.
                  </CardContent>
                </Card>

                {/* Complete Cheat List (Port + Native MC3) */}
                <Card>
                  <CardHeader>
                    <CardTitle>All Cheat Codes ({CHEAT_LIST.length})</CardTitle>
                    <CardDescription>
                      Enter codes in Options &gt; Cheat Codes. Activated cheats are saved to your
                      in-game Cheat Collection so you can toggle them without retyping.
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-4">
                    <div className="flex flex-col gap-3 sm:flex-row sm:items-center sm:justify-between">
                      <div className="flex flex-wrap gap-1.5" role="group" aria-label="Filter cheat category">
                        {[
                          { id: "all" as const, label: `All (${CHEAT_LIST.length})` },
                          { id: "port" as const, label: "Android Port (7)" },
                          { id: "native" as const, label: "Native MC3 (13)" },
                        ].map((tab) => {
                          const active = cheatFilter === tab.id;
                          return (
                            <button
                              key={tab.id}
                              type="button"
                              aria-pressed={active}
                              onClick={() => setCheatFilter(tab.id)}
                              className={cn(
                                "min-h-10 rounded-sm border px-3 py-1.5 text-xs font-semibold transition-colors",
                                active
                                  ? "border-primary bg-primary text-primary-foreground"
                                  : "border-border bg-secondary text-foreground hover:bg-zinc-200/80"
                              )}
                            >
                              {tab.label}
                            </button>
                          );
                        })}
                      </div>

                      <div className="relative w-full sm:w-56">
                        <label htmlFor="cheat-search-input" className="sr-only">
                          Search cheat codes
                        </label>
                        <IconSearch className="pointer-events-none absolute left-3 top-1/2 h-4 w-4 -translate-y-1/2 text-muted-foreground" />
                        <Input
                          id="cheat-search-input"
                          type="search"
                          value={cheatQuery}
                          onChange={(e) => setCheatQuery(e.target.value)}
                          placeholder="Search code or effect..."
                          className="pl-9"
                        />
                      </div>
                    </div>

                    {filteredCheats.length === 0 ? (
                      <div className="rounded-md border border-border bg-secondary/50 p-5 text-center">
                        <p className="text-sm font-semibold text-foreground">No matching cheat codes</p>
                        <p className="mt-1 text-xs text-muted-foreground">
                          Try searching for ghosttown, zerocost, ontheroad, or arcade.
                        </p>
                        <Button
                          variant="outline"
                          size="sm"
                          className="mt-3"
                          onClick={() => {
                            setCheatFilter("all");
                            setCheatQuery("");
                          }}
                        >
                          Reset cheat filter
                        </Button>
                      </div>
                    ) : (
                      <div className="grid gap-3 md:grid-cols-2">
                        {filteredCheats.map((cheat) => (
                          <div
                            key={cheat.code}
                            className="flex flex-col justify-between gap-3 rounded-md border border-border bg-background p-4"
                          >
                            <div className="flex flex-col gap-1.5">
                              <div className="min-w-0">
                                <code className="block break-all font-mono text-lg font-bold tracking-wider text-foreground select-all sm:text-xl">
                                  {cheat.code}
                                </code>
                                {cheat.aliases && cheat.aliases.length > 0 && (
                                  <div className="mt-0.5 font-mono text-xs font-medium tracking-wide text-muted-foreground">
                                    Alias: {cheat.aliases.join(", ")}
                                  </div>
                                )}
                              </div>
                              <p className="text-xs leading-relaxed text-muted-foreground sm:text-sm">
                                {cheat.effect}
                              </p>
                            </div>

                            <div className="flex flex-wrap items-center gap-1.5">
                              <Badge variant="secondary">
                                {cheat.category === "port" ? "Android Port" : "Native MC3"}
                              </Badge>
                              {cheat.arcadeTooltip && (
                                <div
                                  className="relative inline-flex"
                                  onMouseEnter={() => setArcadeTipOpen(true)}
                                  onMouseLeave={() => setArcadeTipOpen(false)}
                                >
                                  <button
                                    type="button"
                                    aria-expanded={arcadeTipOpen}
                                    aria-describedby="arcade-mode-tooltip"
                                    onClick={() => setArcadeTipOpen((prev) => !prev)}
                                    onFocus={() => setArcadeTipOpen(true)}
                                    onBlur={() => setArcadeTipOpen(false)}
                                    className="inline-flex min-h-10 items-center gap-1.5 rounded-sm border border-amber-300 bg-[#fef9e7] px-2.5 py-1 text-xs font-semibold text-[#8a5a00] hover:bg-amber-100/90 transition-colors"
                                  >
                                    <span>Enable Arcade Mode</span>
                                    <span
                                      aria-hidden="true"
                                      className="inline-flex h-4 w-4 items-center justify-center rounded-full border border-amber-400/80 font-mono text-[10px] leading-none"
                                    >
                                      ?
                                    </span>
                                  </button>
                                  {arcadeTipOpen && (
                                    <div
                                      id="arcade-mode-tooltip"
                                      role="tooltip"
                                      className="absolute bottom-full left-0 z-30 mb-2 w-64 max-w-[calc(100vw-3rem)] rounded-md border border-border bg-card p-3 text-xs leading-relaxed text-foreground shadow-md"
                                    >
                                      <div className="font-semibold text-[#8a5a00]">
                                        Multiplayer Arcade Mode
                                      </div>
                                      <p className="mt-1 text-muted-foreground">
                                        {cheat.arcadeTooltip}
                                      </p>
                                    </div>
                                  )}
                                </div>
                              )}
                            </div>
                          </div>
                        ))}
                      </div>
                    )}
                  </CardContent>
                </Card>
              </div>
            )}

            {currentSectionId === "audio-graphics" && (
              <div className="flex flex-col gap-4">
                <Card>
                  <CardHeader>
                    <CardTitle>SPSC OpenSL ES / AAudio Engine</CardTitle>
                  </CardHeader>
                  <CardContent className="text-sm leading-relaxed text-muted-foreground">
                    Oboe has been replaced with a lock-free SPSC audio pipeline supporting native
                    OpenSL ES and AAudio. The <strong className="text-foreground">Audio Engine</strong>{" "}
                    selector sits at the top of Audio Options, with <strong className="text-foreground">Auto</strong>{" "}
                    prioritizing OpenSL ES to avoid crackling and buffer underruns on mobile chipsets.
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Vulkan 1.1 Renderer &amp; Multi-Car Models</CardTitle>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-2.5 text-sm leading-relaxed text-muted-foreground">
                    <p>
                      Direct3D 8 draw calls translate to Vulkan 1.1 on a dedicated render thread.
                      Player vehicle modifications are shown by default, and the renderer preserves
                      front/rear bumpers, skirts, hoods, and spoilers across multiple cars by
                      preventing MC3&apos;s native LOD2 bodykit skip and stale part-cull masks.
                    </p>
                    <p>
                      Verbose debug logging stays disabled by default until you explicitly enable
                      Debug in Display Logs.
                    </p>
                  </CardContent>
                </Card>
              </div>
            )}

            {currentSectionId === "build" && (
              <div className="flex flex-col gap-4">
                <Card>
                  <CardHeader>
                    <CardTitle>Repository Structure</CardTitle>
                  </CardHeader>
                  <CardContent>
                    <pre className="overflow-x-auto rounded-sm border border-border bg-secondary p-3.5 font-mono text-xs leading-relaxed text-foreground">
{`mc3dr/
  app/             Android Gradle application (MC3DActivity)
  config/          Recompilation config (game.toml, XDK 5849 symbols)
  generated/game/  64 lifted C++ partitions (x86_recomp.*.cpp)
  native/          Android host, SDL3, Vulkan backend, online client
  src/d3d/         Direct3D 8 to Vulkan 1.1 translator
  src/sound/       DirectSound software mixer & SPSC audio
  src/common/      Options, settings, online client interfaces
  src/game/        Gameplay, HUD, race rooms & multiplayer hooks
  server/          Rust multiplayer cruise & race room relay
  web/             Vite + shadcn/ui Light documentation site`}
                    </pre>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Building the Android APK</CardTitle>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-2 text-sm text-muted-foreground">
                    <p>
                      Release APKs are built automatically via GitHub Actions on every push to{" "}
                      <code className="font-mono text-xs text-foreground">main</code> and on{" "}
                      <code className="font-mono text-xs text-foreground">v*</code> tags.
                    </p>
                    <div className="overflow-x-auto rounded-sm border border-border bg-secondary p-3 font-mono text-xs text-foreground">
                      ./gradlew assembleRelease
                    </div>
                  </CardContent>
                </Card>
              </div>
            )}

            {currentSectionId === "troubleshooting" && (
              <Accordion items={TROUBLESHOOTING_ITEMS} />
            )}

            {/* Next / Previous chapter navigation */}
            {visibleSections.length > 1 && (
              <div className="flex items-center justify-between gap-3 border-t border-border pt-4">
                {(() => {
                  const idx = visibleSections.findIndex((s) => s.id === currentSectionId);
                  const prev = idx > 0 ? visibleSections[idx - 1] : null;
                  const next = idx >= 0 && idx < visibleSections.length - 1 ? visibleSections[idx + 1] : null;
                  return (
                    <>
                      {prev ? (
                        <Button variant="outline" size="sm" onClick={() => onSelectSection(prev.id)}>
                          Prev: {prev.shortTitle}
                        </Button>
                      ) : (
                        <span />
                      )}
                      {next && (
                        <Button variant="default" size="sm" onClick={() => onSelectSection(next.id)}>
                          Next: {next.shortTitle}
                        </Button>
                      )}
                    </>
                  );
                })()}
              </div>
            )}
          </article>
        </div>
      )}
    </div>
  );
}
