import { RECENT_MILESTONES, SYSTEM_STACK } from "@/data/docsData";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { Separator } from "@/components/ui/separator";

interface AboutPageProps {
  onNavigateDocs: (sectionId?: string) => void;
}

export function AboutPage({ onNavigateDocs }: AboutPageProps) {
  return (
    <div className="flex flex-col gap-6">
      <section className="overflow-hidden rounded-md border border-border bg-card">
        <div className="mc3-red-bar px-4 py-2.5 sm:px-6">
          <h1 className="font-display-mc3 text-xl font-bold uppercase tracking-wide sm:text-2xl">
            About MC3D Remix Android
          </h1>
        </div>
        <div className="grid gap-5 p-5 sm:p-6 md:grid-cols-[1.2fr_0.8fr] md:items-center">
          <div className="flex flex-col gap-3">
            <h2 className="font-display-mc3 text-2xl font-bold uppercase leading-tight text-foreground">
              Native Static Recompilation, Not Emulation
            </h2>
            <p className="text-sm leading-relaxed text-muted-foreground">
              MC3D Remix Android is an unofficial ARM64-v8a port of the original Xbox version of
              Midnight Club 3: DUB Edition Remix. Using the XboxXBERecomp SDK, the x86 executable
              (`default.xbe`, Microsoft XDK 5849) is statically lifted ahead of time into 64 C++
              partitions and compiled directly as a native Android library (`libmain.so`).
            </p>
            <p className="text-sm leading-relaxed text-muted-foreground">
              Because the game executes as native ARM64 machine code on top of Vulkan 1.1, SDL3,
              and SPSC OpenSL ES audio, it avoids JIT overhead while enabling deep hooks for live
              online Career Cruise, green optional race lobbies, native Quick Chat, and touchscreen
              controls.
            </p>
          </div>
          <div className="flex flex-col items-center justify-center rounded-md border border-border bg-zinc-950 p-5">
            <img
              src="/logo.png"
              alt="Midnight Club 3: DUB Edition Remix emblem"
              width={260}
              height={143}
              className="h-auto w-full max-w-[230px] object-contain"
            />
          </div>
        </div>
      </section>

      {/* Architecture table (responsive mobile card stack -> desktop table) */}
      <section aria-labelledby="about-stack" className="flex flex-col gap-3">
        <h2
          id="about-stack"
          className="font-display-mc3 text-xl font-bold uppercase tracking-tight text-foreground"
        >
          Engine &amp; Runtime Stack
        </h2>
        <div className="divide-y divide-border rounded-md border border-border bg-card">
          {SYSTEM_STACK.map((row) => (
            <div
              key={row.layer}
              className="grid gap-1.5 p-4 sm:grid-cols-[150px_210px_1fr] sm:items-baseline sm:gap-4"
            >
              <div className="text-xs font-semibold uppercase tracking-wide text-primary">
                {row.layer}
              </div>
              <div className="font-mono text-xs font-semibold text-foreground sm:text-sm">
                {row.tech}
              </div>
              <div className="text-sm text-muted-foreground">{row.role}</div>
            </div>
          ))}
        </div>
      </section>

      {/* Recent Engineering Highlights */}
      <section aria-labelledby="about-milestones" className="grid gap-5 lg:grid-cols-[1.2fr_0.8fr]">
        <Card>
          <CardHeader>
            <CardTitle id="about-milestones">Recent Port Engineering</CardTitle>
            <CardDescription>
              Verified capabilities implemented in the current v1.3 development stream.
            </CardDescription>
          </CardHeader>
          <CardContent>
            <ul className="flex flex-col gap-2.5 text-sm leading-relaxed text-foreground">
              {RECENT_MILESTONES.map((item) => (
                <li key={item} className="flex items-start gap-2.5">
                  <span
                    aria-hidden="true"
                    className="mt-2 h-1.5 w-1.5 shrink-0 bg-primary"
                  />
                  <span>{item}</span>
                </li>
              ))}
            </ul>
          </CardContent>
        </Card>

        <div className="flex flex-col gap-4">
          <Card>
            <CardHeader>
              <CardTitle>Legal &amp; Asset Notice</CardTitle>
            </CardHeader>
            <CardContent className="flex flex-col gap-2.5 text-sm leading-relaxed text-muted-foreground">
              <p>
                This project contains <strong className="text-foreground">no</strong> copyrighted
                game binaries (`.xbe`), disc images (`.iso`), or archives. You must provide your own
                legal copy of Midnight Club 3: DUB Edition Remix.
              </p>
              <p>
                Midnight Club 3: DUB Edition Remix is a trademark of Rockstar Games / Take-Two
                Interactive. This is an independent, non-commercial community preservation and
                static recompilation project.
              </p>
            </CardContent>
          </Card>

          <Card>
            <CardHeader>
              <CardTitle>Project Links</CardTitle>
            </CardHeader>
            <CardContent className="flex flex-col gap-2.5">
              <a
                href="https://github.com/mininxd/MC3D-Remix-Android"
                target="_blank"
                rel="noopener noreferrer"
                className="inline-flex min-h-11 items-center justify-center rounded-md bg-primary px-4 py-2 text-sm font-semibold text-primary-foreground hover:bg-[#a3111b] transition-colors"
              >
                GitHub Repository
              </a>
              <a
                href="https://github.com/mininxd/MC3D-Remix-Android/releases"
                target="_blank"
                rel="noopener noreferrer"
                className="inline-flex min-h-11 items-center justify-center rounded-md border border-input bg-card px-4 py-2 text-sm font-semibold text-foreground hover:bg-secondary transition-colors"
              >
                View Releases
              </a>
              <Separator className="my-1" />
              <Button variant="ghost" onClick={() => onNavigateDocs("install")}>
                Go to Setup Guide
              </Button>
            </CardContent>
          </Card>
        </div>
      </section>
    </div>
  );
}
