import * as React from "react";
import {
  CHEAT_LIST,
  DOC_SECTIONS,
  GAMEPAD_CONTROLS,
  QUICK_CHAT_BANK_1,
  QUICK_CHAT_BANK_2,
  SDK_API_CATEGORIES,
  SDK_API_METHODS,
  SDK_CLI_COMMANDS,
  TOUCH_CONTEXT_CONTROLS,
  TOUCH_DRIVING_CONTROLS,
  TROUBLESHOOTING_ITEMS,
  type SdkApiCategory,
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
  const [sdkFilter, setSdkFilter] = React.useState<"all" | SdkApiCategory>("all");
  const [sdkQuery, setSdkQuery] = React.useState("");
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

  const filteredSdkApis = SDK_API_METHODS.filter((m) => {
    if (sdkFilter !== "all" && m.category !== sdkFilter) return false;
    const sq = sdkQuery.trim().toLowerCase();
    if (!sq) return true;
    return (
      m.name.toLowerCase().includes(sq) ||
      m.signature.toLowerCase().includes(sq) ||
      m.description.toLowerCase().includes(sq)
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
            Setup, online multiplayer rooms, controls, cheat rules, developer Modding SDK, and audio/GPU tuning.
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
            Clear the filter to browse all documentation chapters.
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
                    <CardTitle>First-Launch Setup &amp; Verify Files</CardTitle>
                    <CardDescription>
                      Choose Download Data or Import .ISO directly on first launch. No manual file
                      copying required.
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-3 text-sm text-muted-foreground">
                    <ol className="flex flex-col gap-2.5 text-foreground">
                      <li>
                        <strong>1. Grant Storage Permission:</strong> Allow &quot;All files access&quot;
                        (Manage External Storage) when prompted on first launch.
                      </li>
                      <li>
                        <strong>2. Choose Setup Method:</strong> Select <strong>Download Data</strong>{" "}
                        to download game assets directly, or <strong>Import .ISO</strong> to pick
                        your Midnight Club 3: DUB Edition Remix `.iso` / `.xiso` from anywhere on
                        your phone storage. The app extracts everything automatically into its
                        managed game folder.
                      </li>
                    </ol>
                    <p>
                      To check or repair game files anytime later, open{" "}
                      <strong className="text-foreground">Main Menu &gt; Options &gt; Verify Files</strong>{" "}
                      (available in Main Menu Settings, right before Credits). Your saved game
                      options and profiles are automatically excluded and preserved.
                    </p>
                  </CardContent>
                </Card>
              </div>
            )}

            {currentSectionId === "multiplayer" && (
              <div className="flex flex-col gap-4">
                <Card>
                  <CardHeader>
                    <CardTitle>Connecting to Online Career Cruise</CardTitle>
                    <CardDescription>
                      Cruise San Diego, Atlanta, Detroit, and Tokyo live with other players directly
                      inside Career mode.
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-2.5 text-sm leading-relaxed text-foreground">
                    <p>
                      Open <strong>Options &gt; Networking</strong> to enable <strong>Online Mode</strong>,
                      set your display <strong>Nickname</strong>, and pick a <strong>Room Name</strong>{" "}
                      (leave as <code className="font-mono text-xs">Public</code> for open lobbies or
                      enter any shared custom room name to cruise privately with friends).
                    </p>
                    <p className="text-muted-foreground">
                      Once you enter Cruise in Career mode, nearby players appear on your radar and
                      in the city with full vehicle collisions, custom visual modifications, and live
                      top-right HUD Quick Chat.
                    </p>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <div className="flex flex-wrap gap-2">
                      <Badge variant="room">Green Map Circle</Badge>
                      <Badge variant="arcade">Gold Arcade Mode</Badge>
                    </div>
                    <CardTitle>Hosting &amp; Joining Race Rooms</CardTitle>
                    <CardDescription>
                      Multiplayer races use Career optional races (red circles on the map). Story,
                      Club, and Tournament progression races remain untouched single-player events.
                    </CardDescription>
                  </CardHeader>
                  <CardContent>
                    <ol className="flex flex-col gap-3 text-sm text-foreground">
                      <li>
                        <span className="font-semibold">1. Create a Room:</span> Drive to any red
                        optional race circle and tap <code className="font-mono text-xs">Flash Headlights</code>.
                        The map circle and 3D smoke flare turn green for everyone in the city, even
                        for players who have not unlocked that race in their own career save yet.
                      </li>
                      <li>
                        <span className="font-semibold">2. Join a Room:</span> Pull up to the green
                        flare and tap <code className="font-mono text-xs">Flash Headlights</code> to
                        join. The in-world flare shows the race name, each joined player on its own
                        line with <code className="font-mono text-xs">(host)</code>, and a gold{" "}
                        <code className="font-mono text-xs">Arcade Mode</code> line when enabled by
                        the host.
                      </li>
                      <li>
                        <span className="font-semibold">3. Start the Race:</span> Hold{" "}
                        <code className="font-mono text-xs">Flash Headlights</code> as host to launch
                        everyone together. If no one else joined, it launches as a normal solo race
                        so you can pause freely.
                      </li>
                      <li>
                        <span className="font-semibold">4. Synchronized Start &amp; Finish:</span>{" "}
                        Racers spawn on staggered starting grid slots, wait together while loading,
                        and hold at <code className="font-mono text-xs">Waiting for players (1/2)</code>{" "}
                        until everyone finishes the race preview before 3-2-1-GO! Podium times and
                        gaps post automatically to HUD chat as racers cross the finish line.
                      </li>
                    </ol>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Checking Server Status &amp; User ID</CardTitle>
                  </CardHeader>
                  <CardContent className="text-sm leading-relaxed text-muted-foreground">
                    Open <strong className="text-foreground">Options &gt; Networking &gt; Server Status</strong>{" "}
                    to view live connection state, active room, and city player counts. Tap the
                    center of the Server Status screen to copy your User ID to the Android clipboard.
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

                <TabsContent value="touch" className="flex flex-col gap-4">
                  <Card>
                    <CardHeader>
                      <CardTitle>Driving Touch Controls</CardTitle>
                      <CardDescription>
                        Contextual controls appear only when relevant to your current car and mode.
                        Touch buttons fade out automatically when you press a physical gamepad.
                      </CardDescription>
                    </CardHeader>
                    <CardContent>
                      <div className="divide-y divide-border rounded-sm border border-border">
                        {TOUCH_DRIVING_CONTROLS.map((row) => (
                          <div
                            key={row.control}
                            className="grid gap-1 p-3 sm:grid-cols-[190px_1fr] sm:items-baseline sm:gap-4"
                          >
                            <div className="font-mono text-xs font-semibold text-foreground">
                              {row.control}
                            </div>
                            <div className="text-sm text-foreground">
                              <span className="font-medium">{row.action}</span>
                              {row.notes && (
                                <p className="mt-0.5 text-xs text-muted-foreground">{row.notes}</p>
                              )}
                            </div>
                          </div>
                        ))}
                      </div>
                    </CardContent>
                  </Card>

                  <Card>
                    <CardHeader>
                      <CardTitle>Menus, Garage &amp; Customization</CardTitle>
                      <CardDescription>
                        Open Options &gt; Touchscreen Options or tap the top-right Layout Settings
                        button to tailor controls to your phone screen.
                      </CardDescription>
                    </CardHeader>
                    <CardContent className="flex flex-col gap-4">
                      <div className="divide-y divide-border rounded-sm border border-border">
                        {TOUCH_CONTEXT_CONTROLS.map((row) => (
                          <div
                            key={row.control}
                            className="grid gap-1 p-3 sm:grid-cols-[190px_1fr] sm:items-baseline sm:gap-4"
                          >
                            <div className="font-mono text-xs font-semibold text-foreground">
                              {row.control}
                            </div>
                            <div className="text-sm text-foreground">
                              <span className="font-medium">{row.action}</span>
                              {row.notes && (
                                <p className="mt-0.5 text-xs text-muted-foreground">{row.notes}</p>
                              )}
                            </div>
                          </div>
                        ))}
                      </div>
                      <div className="rounded-sm border border-border bg-secondary/50 p-3.5 text-xs leading-relaxed text-muted-foreground sm:text-sm">
                        <strong className="text-foreground">Touchscreen Options:</strong> Configure{" "}
                        <span className="text-foreground">Steering Mode</span> (Arrow Buttons or
                        Virtual Analog Stick),{" "}
                        <span className="text-foreground">Controls Opacity</span>,{" "}
                        <span className="text-foreground">Modified HUD</span> (top radar),{" "}
                        <span className="text-foreground">Auto Burnout</span>,{" "}
                        <span className="text-foreground">Auto Weight Transfer</span>, and{" "}
                        <span className="text-foreground">Edit Control Layout</span> to drag and
                        resize buttons freely.
                      </div>
                    </CardContent>
                  </Card>
                </TabsContent>

                <TabsContent value="gamepad" className="flex flex-col gap-4">
                  <Card>
                    <CardHeader>
                      <CardTitle>Default Controller Bindings</CardTitle>
                      <CardDescription>
                        Works plug-and-play with Xbox and standard Bluetooth gamepads via SDL3.
                        Custom remaps, stick deadzones, and sensitivity can be tuned in Options &gt;
                        Controller and persist automatically.
                      </CardDescription>
                    </CardHeader>
                    <CardContent>
                      <div className="divide-y divide-border rounded-sm border border-border">
                        {GAMEPAD_CONTROLS.map((row) => (
                          <div
                            key={row.control}
                            className="grid gap-1 p-3 sm:grid-cols-[190px_1fr] sm:items-baseline sm:gap-4"
                          >
                            <div className="font-mono text-xs font-semibold text-foreground">
                              {row.control}
                            </div>
                            <div className="text-sm text-foreground">
                              <span className="font-medium">{row.action}</span>
                              {row.notes && (
                                <p className="mt-0.5 text-xs text-muted-foreground">{row.notes}</p>
                              )}
                            </div>
                          </div>
                        ))}
                      </div>
                    </CardContent>
                  </Card>

                  <Card>
                    <CardHeader>
                      <CardTitle>Online Quick Chat Radial (Right Stick)</CardTitle>
                      <CardDescription>
                        During online driving (when not using Hydraulics), flick Right Stick Up or
                        Down to open a 4-way native HUD bank. Move the stick to choose a message
                        and release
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
                    <CardTitle>Display &amp; Graphics Quality</CardTitle>
                    <CardDescription>
                      Tune sharpness and frame rate inside Options &gt; Display / Quality Options.
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-2.5 text-sm leading-relaxed text-muted-foreground">
                    <p>
                      <strong className="text-foreground">Render Scale:</strong> Scales 3D
                      resolution, geometry detail distance, and reflection buffers while keeping 2D
                      menus, HUD gauges, and minimap sharp at full native screen resolution. Lower
                      Render Scale on midrange GPUs for steadier frame rates.
                    </p>
                    <p>
                      <strong className="text-foreground">Vulkan 1.1 Renderer:</strong> Translates
                      the Xbox Direct3D 8 pipeline natively to Vulkan on a dedicated render thread,
                      preserving full car modifications and front/rear bumpers even in crowded
                      multiplayer sessions.
                    </p>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Audio Options &amp; Engine Selector</CardTitle>
                    <CardDescription>
                      Located inside Options &gt; Audio Options.
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-2.5 text-sm leading-relaxed text-muted-foreground">
                    <p>
                      <strong className="text-foreground">Audio Engine:</strong> Choose between{" "}
                      <code className="font-mono text-xs text-foreground">Auto</code>,{" "}
                      <code className="font-mono text-xs text-foreground">OpenSL ES</code>, and{" "}
                      <code className="font-mono text-xs text-foreground">AAudio</code> at the top
                      of Audio Options. <strong className="text-foreground">Auto</strong> selects
                      OpenSL ES first for consistent low-latency sound without crackling.
                    </p>
                    <p>
                      <strong className="text-foreground">Display Logs:</strong> Detailed debug
                      logging stays turned off by default to minimize overhead and only activates
                      when you select <strong>Debug</strong> under Display Logs.
                    </p>
                  </CardContent>
                </Card>
              </div>
            )}

            {currentSectionId === "modding-sdk" && (
              <div className="flex flex-col gap-4">
                <Card>
                  <CardHeader>
                    <div className="flex flex-wrap items-center gap-2">
                      <Badge variant="default">Lua 5.4 Sandbox</Badge>
                      <Badge variant="secondary">TypeScript via tstl</Badge>
                      <Badge variant="secondary">Native .mesh Engine</Badge>
                    </div>
                    <CardTitle>Getting Started with modsdk/</CardTitle>
                    <CardDescription>
                      Create standalone Lua 5.4 or compiled TypeScript mods, convert 3D models to native MC3{" "}
                      <code className="font-mono text-xs text-foreground">.mesh</code> assets, and import as{" "}
                      <code className="font-mono text-xs text-foreground">.zip</code> in the Android Modloader.
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-3">
                    <div className="flex flex-col gap-2.5">
                      {SDK_CLI_COMMANDS.map((item) => (
                        <div
                          key={item.cmd}
                          className="rounded-sm border border-border bg-secondary/70 p-3"
                        >
                          <code className="block overflow-x-auto font-mono text-xs font-semibold text-foreground select-all">
                            {item.cmd}
                          </code>
                          <p className="mt-1 text-xs text-muted-foreground">{item.note}</p>
                        </div>
                      ))}
                    </div>
                    <p className="text-xs leading-relaxed text-muted-foreground sm:text-sm">
                      Place static Xbox file replacements (mirroring{" "}
                      <code className="font-mono text-xs text-foreground">D:\</code> paths) inside{" "}
                      <code className="font-mono text-xs text-foreground">override/</code>, add a{" "}
                      <code className="font-mono text-xs text-foreground">metadata.json</code> manifest,
                      and optional <code className="font-mono text-xs text-foreground">icon.png</code>.
                    </p>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Starter Manifest &amp; Code Patterns</CardTitle>
                    <CardDescription>
                      Switch tabs to compare Lua 5.4, TypeScript (zero JS VM overhead), and native 3D{" "}
                      <code className="font-mono text-xs text-foreground">.mesh</code> spawning.
                    </CardDescription>
                  </CardHeader>
                  <CardContent>
                    <Tabs defaultValue="lua-3d">
                      <TabsList className="w-full justify-start overflow-x-auto">
                        <TabsTrigger value="lua-3d">Lua 5.4 (3D .mesh)</TabsTrigger>
                        <TabsTrigger value="ts-mod">TypeScript (main.ts)</TabsTrigger>
                        <TabsTrigger value="manifest">metadata.json &amp; .mesh</TabsTrigger>
                      </TabsList>

                      <TabsContent value="lua-3d" className="mt-3">
                        <pre className="overflow-x-auto rounded-sm border border-border bg-secondary p-3.5 font-mono text-xs leading-relaxed text-foreground">
{`-- Place collectibles.mesh (or collectibles.obj + .mtl) beside main.lua
local CITY_TOKYO = 3
local mesh_id = mc3.world.load_mesh("collectibles.mesh")
local inst_id = nil

mc3.on("tick", function()
    if not mc3.world.in_gameplay() or mc3.world.city_id() ~= CITY_TOKYO then
        return
    end
    if not inst_id and mesh_id then
        local gy = mc3.world.snap_ground(-185.0, 120.0, 24.0, -20.0) or 1.0
        inst_id = mc3.world.spawn_mesh(mesh_id, -185.0, gy + 1.15, 120.0, 1.15, 2.0, 0.14, CITY_TOKYO)
    end
    local pos = mc3.car.get_player_pos()
    if pos and inst_id then
        local dx, dz = pos.x - (-185.0), pos.z - 120.0
        if (dx * dx + dz * dz) < 12.25 then
            mc3.world.remove_mesh(inst_id)
            inst_id = nil
            mc3.car.set_bike_nos_bonus(1)
            mc3.car.refill_nos()
            mc3.ui.toast("Collected! Bikes gained +1 Nitro!")
        end
    end
end)`}
                        </pre>
                      </TabsContent>

                      <TabsContent value="ts-mod" className="mt-3">
                        <pre className="overflow-x-auto rounded-sm border border-border bg-secondary p-3.5 font-mono text-xs leading-relaxed text-foreground">
{`// Compiled ahead-of-time to Lua 5.4 (main.lua) via \`mc3dr build\`
let presses = 0;

mc3.on("init", () => {
  mc3.log(\`Loaded \${mc3.mod.name()} v\${mc3.mod.version()}\`);
});

mc3.menu.add_button("Boost NOS", () => {
  presses += 1;
  if (mc3.car.refill_nos()) {
    mc3.ui.toast(\`NOS refilled (\${presses})\`);
  } else {
    mc3.ui.dialog(mc3.mod.name(), "Jump into Free Roam or a race first.");
  }
});`}
                        </pre>
                      </TabsContent>

                      <TabsContent value="manifest" className="mt-3 flex flex-col gap-3">
                        <pre className="overflow-x-auto rounded-sm border border-border bg-secondary p-3.5 font-mono text-xs leading-relaxed text-foreground">
{`{
  "mod_name": "Extra Collectibles",
  "description": "Adds 12 hidden collectibles across Tokyo for +1 Bike Nitro.",
  "author": "Mininxd",
  "version": "1.0.0",
  "entry": "main.lua",
  "load_order": 100
}`}
                        </pre>
                        <p className="text-xs leading-relaxed text-muted-foreground">
                          <strong className="text-foreground">Native .mesh Converter:</strong> Wavefront{" "}
                          <code className="font-mono text-xs text-foreground">.obj</code> +{" "}
                          <code className="font-mono text-xs text-foreground">.mtl</code> files are converted into
                          MC3 ASCII <code className="font-mono text-xs text-foreground">version: 1.10</code>{" "}
                          <code className="font-mono text-xs text-foreground">.mesh</code> materials and drawn natively
                          by <code className="font-mono text-xs text-foreground">modModel::Draw</code> &amp;{" "}
                          <code className="font-mono text-xs text-foreground">modShader</code> during{" "}
                          <code className="font-mono text-xs text-foreground">sub_0021E110</code>.
                        </p>
                      </TabsContent>
                    </Tabs>
                  </CardContent>
                </Card>

                <Card>
                  <CardHeader>
                    <CardTitle>Complete mc3.* Runtime API Reference</CardTitle>
                    <CardDescription>
                      Filter by subsystem or search any function name below (strictly sandboxed Lua 5.4).
                    </CardDescription>
                  </CardHeader>
                  <CardContent className="flex flex-col gap-4">
                    <div className="flex flex-col gap-3 sm:flex-row sm:items-center sm:justify-between">
                      <div className="flex flex-wrap gap-1.5" role="group" aria-label="Filter SDK API namespace">
                        {SDK_API_CATEGORIES.map((cat) => {
                          const active = sdkFilter === cat.id;
                          return (
                            <button
                              key={cat.id}
                              type="button"
                              aria-pressed={active}
                              onClick={() => setSdkFilter(cat.id)}
                              className={cn(
                                "min-h-10 rounded-sm border px-3 py-1.5 text-xs font-semibold transition-colors",
                                active
                                  ? "border-primary bg-primary text-primary-foreground"
                                  : "border-border bg-secondary text-foreground hover:bg-zinc-200/80"
                              )}
                            >
                              {cat.label}
                            </button>
                          );
                        })}
                      </div>

                      <div className="relative w-full sm:w-56">
                        <label htmlFor="sdk-api-search-input" className="sr-only">
                          Search SDK APIs
                        </label>
                        <IconSearch className="pointer-events-none absolute left-3 top-1/2 h-4 w-4 -translate-y-1/2 text-muted-foreground" />
                        <Input
                          id="sdk-api-search-input"
                          type="search"
                          value={sdkQuery}
                          onChange={(e) => setSdkQuery(e.target.value)}
                          placeholder="Filter API symbol..."
                          className="pl-9"
                        />
                      </div>
                    </div>

                    {filteredSdkApis.length === 0 ? (
                      <div className="rounded-md border border-border bg-secondary/50 p-5 text-center">
                        <p className="text-sm font-semibold text-foreground">No matching SDK API symbols</p>
                        <Button
                          variant="outline"
                          size="sm"
                          className="mt-3"
                          onClick={() => {
                            setSdkFilter("all");
                            setSdkQuery("");
                          }}
                        >
                          Reset API filter
                        </Button>
                      </div>
                    ) : (
                      <div className="grid gap-3 md:grid-cols-2">
                        {filteredSdkApis.map((api) => (
                          <div
                            key={api.name}
                            className="flex flex-col justify-between gap-2.5 rounded-md border border-border bg-background p-4"
                          >
                            <div className="flex flex-col gap-1.5">
                              <div className="flex flex-wrap items-center justify-between gap-2">
                                <code className="font-mono text-sm font-bold text-foreground">
                                  {api.name}
                                </code>
                                <Badge variant="secondary">{api.returns}</Badge>
                              </div>
                              <code className="block break-all rounded-xs bg-secondary px-2 py-1 font-mono text-[11px] text-foreground">
                                {api.signature}
                              </code>
                              <p className="text-xs leading-relaxed text-muted-foreground">
                                {api.description}
                              </p>
                            </div>
                          </div>
                        ))}
                      </div>
                    )}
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
  modsdk/          Lua 5.4 / TypeScript Modding SDK, CLI & .obj->.mesh tools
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
