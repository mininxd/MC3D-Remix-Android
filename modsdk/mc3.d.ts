/**
 * MC3D Remix Android — Modding SDK TypeScript Definitions
 *
 * TypeScript mods compile ahead-of-time to plain Lua 5.4 (`main.lua`) via
 * TypeScriptToLua (tstl) — ZERO JavaScript VM or runtime overhead on Android.
 */

declare namespace mc3 {
  /** SDK version string. */
  const version: string;

  /** Log an informational message tagged with this mod's folder name. */
  function log(...args: unknown[]): void;

  /** Log a warning message tagged with this mod's folder name. */
  function warn(...args: unknown[]): void;

  /** Log an error message tagged with this mod's folder name. */
  function error(...args: unknown[]): void;

  type EventName = "init" | "main_menu" | "tick" | "race_start";

  /** Register a lifecycle event callback. */
  function on(event: EventName, callback: () => void): void;

  interface Vec3 {
    x: number;
    y: number;
    z: number;
  }

  namespace mod {
    function name(): string;
    function folder(): string;
    function dir(): string;
    function version(): string;
    function author(): string;
    function read_file(relPath: string): LuaMultiReturn<[string | undefined, string | undefined]>;
  }

  namespace menu {
    /** Dynamically register a Main Menu button right after "Modloader" (max 4/mod, 16 total). */
    function add_button(label: string, callback: () => void): boolean;
  }

  namespace ui {
    function dialog(title: string, message?: string): void;
    function toast(message: string): void;
  }

  namespace car {
    function get_player_pos(): Vec3 | undefined;
    function get_special_fill(): number | undefined;
    function set_special_fill(value: number): boolean;
    function refill_nos(): boolean;
    function set_special_recharge_mult(mult: number): void;
    function set_ai_ratio_mult(mult: number): void;
    function set_rubberband_mult(mult: number): void;
  }

  namespace mem {
    function read_u8(va: number): number | undefined;
    function read_u32(va: number): number | undefined;
    function read_f32(va: number): number | undefined;
    function write_u8(va: number, val: number): boolean;
    function write_u32(va: number, val: number): boolean;
    function write_f32(va: number, val: number): boolean;
  }
}

declare function require(modulePath: string): unknown;
