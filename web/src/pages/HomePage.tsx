import * as React from "react";
import { Button } from "@/components/ui/button";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Badge } from "@/components/ui/badge";
import { Separator } from "@/components/ui/separator";
import { IconAudio, IconCheck, IconCopy, IconFlag, IconGamepad } from "@/components/icons";

interface HomePageProps {
  onNavigateDocs: (sectionId?: string) => void;
  onNavigateAbout: () => void;
}

const GAME_DATA_PATH = "/storage/emulated/0/mc3dr/";

export function HomePage({ onNavigateDocs, onNavigateAbout }: HomePageProps) {
  const [copied, setCopied] = React.useState(false);

  const handleCopyPath = async () => {
    try {
      await navigator.clipboard.writeText(GAME_DATA_PATH);
      setCopied(true);
      window.setTimeout(() => setCopied(false), 2000);
    } catch {
      setCopied(false);
    }
  };

  return (
    <div className="flex flex-col gap-6 sm:gap-10">
      {/* Hero section modeled after MC3 DUB menu card framing */}
      <section className="overflow-hidden rounded-md border border-border bg-card">
        <div className="mc3-red-bar flex items-center justify-between px-4 py-2 sm:px-6">
          <span className="font-display-mc3 text-xs font-semibold uppercase tracking-widest sm:text-sm">
            DUB Edition Remix / Android Recomp
          </span>
          <span className="font-mono text-[11px] font-medium opacity-95">ARM64-v8a</span>
        </div>

        <div className="grid gap-6 p-5 sm:p-8 md:grid-cols-[1.15fr_0.85fr] md:items-center">
          <div className="flex flex-col gap-4">
            <h1 className="font-display-mc3 text-3xl font-bold uppercase leading-[1.08] tracking-tight text-foreground sm:text-4xl lg:text-[2.75rem]">
              Midnight Club 3 on Android, recompiled natively.
            </h1>
            <p className="text-sm leading-relaxed text-muted-foreground sm:text-base">
              Ahead-of-time static recompilation of the original Xbox release (XDK 5849) built for
              Android 10+ with Vulkan 1.1 rendering, SPSC OpenSL ES audio, and online Career Cruise
              multiplayer rooms.
            </p>
            <div className="flex flex-wrap gap-2.5 pt-1 sm:items-center">
              <Button size="lg" onClick={() => onNavigateDocs("install")}>
                Read Documentation
              </Button>
              <Button size="lg" variant="secondary" onClick={() => onNavigateDocs("modding-sdk")}>
                Developer Modding SDK
              </Button>
              <Button size="lg" variant="outline" onClick={onNavigateAbout}>
                About the Port
              </Button>
            </div>
          </div>

          <div className="flex flex-col items-center justify-center rounded-md border border-border bg-zinc-950 p-5 sm:p-6">
            <img
              src="/logo.png"
              alt="Midnight Club 3: DUB Edition Remix Android logo"
              width={320}
              height={176}
              fetchPriority="high"
              className="h-auto w-full max-w-[260px] object-contain sm:max-w-[300px]"
            />
            <p className="mt-3 text-center font-mono text-[11px] text-zinc-300">
              XboxXBERecomp + SDL3 + Vulkan 1.1
            </p>
          </div>
        </div>

        {/* Verified hardware & build spec bar */}
        <div className="grid grid-cols-2 gap-px border-t border-border bg-border sm:grid-cols-4">
          {[
            { label: "Target ABI", value: "ARM64-v8a" },
            { label: "Minimum OS", value: "Android 10+" },
            { label: "Graphics API", value: "Vulkan 1.1" },
            { label: "Audio Engine", value: "OpenSL ES / AAudio" },
          ].map((spec) => (
            <div key={spec.label} className="bg-card px-4 py-3">
              <div className="text-[11px] font-medium uppercase tracking-wide text-muted-foreground">
                {spec.label}
              </div>
              <div className="mt-0.5 font-display-mc3 text-base font-semibold uppercase text-foreground">
                {spec.value}
              </div>
            </div>
          ))}
        </div>
      </section>

      {/* Flagship Online Multiplayer highlight + supporting feature stack (varied rhythm) */}
      <section aria-labelledby="home-capabilities" className="flex flex-col gap-4">
        <div className="flex items-end justify-between gap-3">
          <div>
            <h2
              id="home-capabilities"
              className="font-display-mc3 text-2xl font-bold uppercase tracking-tight text-foreground"
            >
              Built for Mobile Cruise &amp; Racing
            </h2>
            <p className="mt-1 text-sm text-muted-foreground">
              Native game hooks rather than external overlays, designed around touchscreens and
              Bluetooth gamepads.
            </p>
          </div>
        </div>

        <div className="grid gap-4 lg:grid-cols-[1.25fr_0.75fr]">
          <Card className="flex flex-col justify-between">
            <div>
              <CardHeader>
                <div className="flex flex-wrap items-center gap-2">
                  <Badge variant="room">Green Circle Room</Badge>
                  <Badge variant="arcade">Arcade Mode</Badge>
                </div>
                <CardTitle className="mt-1 flex items-center gap-2 text-xl">
                  <IconFlag className="h-5 w-5 text-primary shrink-0" />
                  <span>Online Career Cruise &amp; Race Rooms</span>
                </CardTitle>
                <CardDescription>
                  Drive up to any optional race (red circle) and tap Flash Headlights to open a room.
                  The circle and 3D smoke flare turn green for everyone in the city, listing joined
                  players and the host natively in the flare banner.
                </CardDescription>
              </CardHeader>
              <CardContent className="flex flex-col gap-2.5 text-sm text-foreground">
                <div className="rounded-sm border border-border bg-secondary/60 px-3.5 py-2.5">
                  <span className="font-semibold">Synchronized race starts:</span> guests take
                  road-probed starting grid slots, wait together on MC3&apos;s native loading screen,
                  and sync before 3-2-1-GO! with a centered &quot;Waiting for players (1/2)&quot;
                  HUD display.
                </div>
                <div className="rounded-sm border border-border bg-secondary/60 px-3.5 py-2.5">
                  <span className="font-semibold">Fair-play isolation:</span> gameplay-altering
                  cheats lock the Public room and route to PublicCheat or custom rooms; Zone cars
                  automatically disable race specials for balanced lobbies.
                </div>
              </CardContent>
            </div>
            <div className="border-t border-border px-4 py-3 sm:px-5">
              <Button variant="link" onClick={() => onNavigateDocs("multiplayer")}>
                Open Online Multiplayer guide
              </Button>
            </div>
          </Card>

          <div className="flex flex-col gap-4">
            <Card>
              <CardHeader className="pb-2">
                <CardTitle className="flex items-center gap-2 text-base">
                  <IconGamepad className="h-4 w-4 text-primary shrink-0" />
                  <span>Touch &amp; Gamepad Quick Chat</span>
                </CardTitle>
              </CardHeader>
              <CardContent className="text-sm text-muted-foreground leading-relaxed">
                Tap the outline Quick Chat button on touch controls, or flick Right Stick Up / Down
                on a controller to open 4-way native HUD banks with a 350ms selection grace period.
                <div className="mt-2.5">
                  <Button variant="link" onClick={() => onNavigateDocs("controls")}>
                    View control bindings
                  </Button>
                </div>
              </CardContent>
            </Card>

            <Card>
              <CardHeader className="pb-2">
                <CardTitle className="flex items-center gap-2 text-base">
                  <IconAudio className="h-4 w-4 text-primary shrink-0" />
                  <span>SPSC OpenSL ES Audio &amp; Verify Files</span>
                </CardTitle>
              </CardHeader>
              <CardContent className="text-sm text-muted-foreground leading-relaxed">
                Lock-free SPSC OpenSL ES audio is prioritized by Auto in Audio Options to eliminate
                stuttering. Main Menu Settings includes native Verify Files checking without
                overwriting user options.
                <div className="mt-2.5">
                  <Button variant="link" onClick={() => onNavigateDocs("audio-graphics")}>
                    Audio &amp; Vulkan details
                  </Button>
                </div>
              </CardContent>
            </Card>
          </div>
        </div>
      </section>

      <Separator />

      {/* Quick Start Folder Path block */}
      <section aria-labelledby="home-quickstart" className="grid gap-5 md:grid-cols-[0.9fr_1.1fr] md:items-start">
        <div>
          <h2
            id="home-quickstart"
            className="font-display-mc3 text-2xl font-bold uppercase tracking-tight text-foreground"
          >
            Quick Setup on Android
          </h2>
          <p className="mt-1.5 text-sm leading-relaxed text-muted-foreground">
            Choose Download Data on first launch or select your Midnight Club 3: DUB Edition Remix
            .iso / .xiso from anywhere on device storage. Extracted game data is managed
            automatically in the folder below.
          </p>
          <div className="mt-4 flex flex-col gap-2">
            <span className="text-xs font-semibold uppercase tracking-wide text-muted-foreground">
              Game Data Directory
            </span>
            <div className="flex flex-wrap items-center gap-2 rounded-md border border-border bg-card p-2">
              <code className="min-w-0 flex-1 break-all px-2 font-mono text-xs font-medium text-foreground sm:text-sm">
                {GAME_DATA_PATH}
              </code>
              <Button
                variant="secondary"
                size="sm"
                onClick={handleCopyPath}
                aria-label="Copy Android game directory path"
              >
                {copied ? (
                  <>
                    <IconCheck className="h-3.5 w-3.5 text-green-700" />
                    <span>Copied</span>
                  </>
                ) : (
                  <>
                    <IconCopy className="h-3.5 w-3.5" />
                    <span>Copy Path</span>
                  </>
                )}
              </Button>
            </div>
          </div>
        </div>

        <ol className="divide-y divide-border rounded-md border border-border bg-card">
          {[
            {
              step: "01",
              title: "Install MC3D-Remix APK",
              detail: "Install on an ARM64-v8a device running Android 10 (API 29) or newer with Vulkan 1.1.",
            },
            {
              step: "02",
              title: "Grant All Files Access",
              detail: "Allow Manage External Storage when prompted so the engine can read your game folder.",
            },
            {
              step: "03",
              title: "Download Data or Import .ISO",
              detail: "Choose Download Data or tap Import .ISO to pick your .iso / .xiso from anywhere on your phone; extraction runs automatically.",
            },
            {
              step: "04",
              title: "Verify & Launch",
              detail: "Open Main Menu > Options > Verify Files if needed, connect a controller or use touch controls, and drive.",
            },
          ].map((item) => (
            <li key={item.step} className="flex gap-3.5 p-4">
              <span className="font-display-mc3 text-lg font-bold text-primary">{item.step}</span>
              <div className="min-w-0">
                <div className="text-sm font-semibold text-foreground">{item.title}</div>
                <p className="mt-0.5 text-xs leading-relaxed text-muted-foreground sm:text-sm">
                  {item.detail}
                </p>
              </div>
            </li>
          ))}
        </ol>
      </section>
    </div>
  );
}
