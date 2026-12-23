---
title: TypeScript
description: Author typed mods that compile to Lua 5.4, without a JavaScript runtime in the Android game.
section: sdk
---

## Create a TypeScript mod

```bash
mcdk init --ts
```

Answer the setup prompts, then open the project folder you chose and install its compiler dependencies:

```bash
npm install
```

The scaffold includes `main.ts`, `mc3.d.ts`, `tsconfig.json`, and a development-only `package.json`. The manifest still points at `main.lua`, because that is what the Android runtime loads.

## Write against the mc3 definitions

This example uses the same native menu and dialog APIs as a Lua mod:

```typescript
let clicks = 0;

mc3.on("init", () => {
  mc3.log(`Loaded ${mc3.mod.name()} v${mc3.mod.version()}`);
});

const registered = mc3.menu.add_button("Hello World", () => {
  clicks += 1;
  mc3.ui.dialog("Hello World", `Button pressed ${clicks} time(s).`);
});

if (!registered) {
  mc3.warn("Could not register the Hello World button");
}
```

The definitions represent Lua `nil` as TypeScript `undefined`. Narrow optional values before using them:

```typescript
mc3.on("tick", () => {
  if (!mc3.world.in_gameplay()) return;

  const position = mc3.car.get_player_pos();
  if (position === undefined) return;

  // Use position.x, position.y, and position.z here.
});
```

## Compile during packaging

From inside the mod folder:

```bash
mcdk build .
```

The packager detects `main.ts`, invokes TypeScriptToLua, then validates and packages the generated Lua. It prefers the mod’s local `node_modules/.bin/tstl`, then a global `tstl`, then `npx --no-install tstl`.

The CLI does not install the TypeScript compiler for you during the build. Run `npm install` in the scaffolded mod before packaging.

## Compiler settings

Keep `luaTarget` at `5.4` and `noImplicitSelf` enabled in the generated `tsconfig.json`. The `mc3` APIs are called as functions, not JavaScript methods bound to a browser object.

`LuaMultiReturn` in `mc3.d.ts` describes APIs such as `mc3.mod.read_file()` and `mc3.car.get_nos()`. Use the language-extension types corresponding to your TypeScriptToLua installation when authoring code that consumes multiple returns.

## What is not available

TypeScript is an authoring language here, not a JavaScript host environment. Do not assume `window`, DOM APIs, Node’s filesystem, or arbitrary npm packages are available in-game. Libraries must be compatible with TypeScriptToLua and the runtime’s Lua sandbox.

The packager excludes `.ts`, source maps, `node_modules`, and development package/configuration files from the installed ZIP. See the [CLI reference](/docs/cli#packaged-files).
