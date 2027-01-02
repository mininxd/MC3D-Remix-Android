/**
 * MC3D Remix Android — Modding SDK TypeScript Definitions
 *
 * TypeScript mods compile ahead-of-time to plain Lua 5.4 (`main.lua`) via
 * TypeScriptToLua (tstl) — ZERO JavaScript VM or runtime overhead on Android.
 */

declare namespace mc3 {
  /** SDK runtime version string. */
  const version: string;

  /** Log an informational message tagged with this mod's folder name. */
  function log(...args: unknown[]): void;

  /** Log a warning message tagged with this mod's folder name. */
  function warn(...args: unknown[]): void;

  /** Log an error message tagged with this mod's folder name. */
  function error(...args: unknown[]): void;

  type EventName = "init" | "main_menu" | "tick" | "race_start" | "radio_track";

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
    function save_data(data: string): boolean;
    function load_data(): string | undefined;
    function save_saves(data: string): boolean;
    function load_saves(): string | undefined;
  }

  namespace menu {
    /** Dynamically register a Main Menu button right after "Modloader" (max 4/mod, 16 total). */
    function add_button(label: string, callback: () => void): boolean;
  }

  namespace ui {
    function dialog(title: string, message?: string): void;
    function toast(message: string): void;
    type TextPosition = "left" | "center" | "right" | "Left" | "Center" | "Right";
    /** Show one line in the gameplay HUD. Empty text clears this position. */
    function text(message: string, position?: TextPosition, durationSec?: number, colorArgb?: number): void;
    /** Two lines in the gameplay HUD. Defaults to center. */
    function banner(
      title: string,
      subtitle?: string,
      durationSec?: number,
      titleColorArgb?: number,
      subColorArgb?: number,
      position?: TextPosition,
    ): void;
    /** Triggers MC3's authentic hudSplashManager collectible splash (localized count/total or custom text). */
    function collectible_splash(countOrText: number | string, total?: number): boolean;
  }

  interface AirState {
    vehicle_id: number;
    airborne: boolean;
    /** Simulation time in seconds since the previous tick. */
    dt: number;
    /** Vertical component of the vehicle up vector (1 = upright). */
    up_y: number;
    /** Integrated world-space rotation in radians since the last tracked tick. */
    rotation_x: number;
    rotation_y: number;
    rotation_z: number;
    nitro_active: boolean;
    /** Mapped horizontal steering, from left (-1) to right (+1). */
    steer: number;
    /** Left stick vertical input, from down (-1) to up (+1). */
    lean: number;
    /** Signed yaw and local pitch in radians between consecutive samples. */
    spin_delta: number;
    flip_delta: number;
    /** Signed rotation around the vehicle's forward axis, in radians per sample. */
    roll_delta: number;
    /** Native airborne timer in simulation seconds, zero on contact. */
    air_time: number;
    hydraulics_installed: boolean;
    hydraulics_active: boolean;
    has_nos: boolean;
    is_bike: boolean;
    speed_kmh: number;
  }

  namespace car {
    interface Wheel {
      mesh: number;
      x: number;
      y: number;
      z: number;
      radius: number;
      steer?: boolean;
    }

    type MeshAttachment = { mesh: number; groups?: never; x?: number; y?: number; z?: number };
    type ObjAttachment = { groups: string; mesh?: never; x?: number; y?: number; z?: number };
    type RiderAnimation = {
      /** Maximum steering lean in radians (0..0.75), scaled by steering and speed. */
      lean?: number;
      /** Maximum rider turn toward steering in radians (0..0.75). */
      turn?: number;
      /** Forward/down rider shift at 120 km/h, in meters (0..0.5). */
      tuck?: number;
      /** Maximum forward pitch under braking, in radians (0..0.75). */
      brake?: number;
    };
    type Rider<T> = T & { animation?: RiderAnimation };
    type Detail<T> = T & {
      id: string;
      state?: "always" | "headlights" | "tail_lights" | "brake_lights" | "manual";
      emission?: number;
    };
    interface Component {
      id: string;
      /** Standalone OBJ, relative to the mod folder. */
      obj: string;
      units?: number;
      axes?: string;
      x?: number; y?: number; z?: number;
      /** Local radians; scale is uniform and defaults to 1. */
      yaw?: number; pitch?: number; roll?: number; scale?: number;
      state?: "always" | "headlights" | "tail_lights" | "brake_lights" | "manual";
      enabled?: boolean;
      emission?: number;
      color?: AppearanceColor;
    }
    interface NitroFlame {
      /** Local emitter position in meters relative to the vehicle origin. */
      x: number;
      y: number;
      z: number;
      /** Optional local flame direction vector (defaults to rear-facing `{0, 0, 1}`). */
      dx?: number;
      dy?: number;
      dz?: number;
    }

    interface AppearanceColor {
      /** If any channel exceeds 1, all three are interpreted as 0..255. */
      r: number;
      g: number;
      b: number;
    }

    interface AppearanceOption {
      category: string;
      id: string;
      name?: string;
      price?: number;
      /** Only for a nitro option on a vehicle with appearance.nos enabled. */
      bottles?: number;
      stock?: boolean;
      material?: number;
      material_name?: string;
      groups?: string;
      texture?: string;
      color?: AppearanceColor;
    }

    interface AppearanceChoice {
      category: string;
      id: string;
      name: string;
      price: number;
      bottles: number;
      stock: boolean;
      installed: boolean;
    }

    interface AppearanceDefinition {
      nos?: boolean;
      /** Permanent BGRA8 maps keyed by OBJ material name (SDK 0.1.32). */
      textures?: Record<string, string>;
      secondary_name?: string;
      tertiary_name?: string;
      secondary_material?: number;
      tertiary_material?: number;
      options?: AppearanceOption[];
    }

    interface AppearanceState {
      primary?: AppearanceColor;
      secondary?: AppearanceColor;
      tertiary?: AppearanceColor;
      /** Minimum bottles on offline reset/refill, 0..10. */
      nos?: number;
      /** Stable option ids keyed by category, including custom categories. */
      options?: Record<string, string>;
      vinyls?: string;
      livery?: string;
      spoiler?: string;
      hood?: string;
      roof?: string;
      skirt?: string;
      exhaust?: string;
      wheels?: string;
      front_bumper?: string;
      rear_bumper?: string;
      body_kit?: string;
      nitro?: string;
    }

    type Vehicle = {
      id: string;
      name: string;
      class: "Tuner" | "Luxury" | "Exotic" | "SUV" | "Muscle" | "Chopper" | "SportBike";
      physics?: string;
      offset_y?: number;
      /** Up to eight custom exhaust/NOS/backfire flame emitters in vehicle-local meters. */
      nitro_flames?: NitroFlame[];
      /** Optional per-car bloom override (`{ power, threshold, intensity }`, or `false` to disable). */
      bloom?: BloomConfig | boolean;
    } & (({ body_mesh: number; obj?: never; wheels?: Wheel[];
            rider?: Rider<MeshAttachment>; details?: Detail<MeshAttachment>[] } &
          ({ customization: "color"; paint_material: number } | { customization?: "none"; paint_material?: never } |
           { customization: "appearance"; paint_material?: number; appearance: AppearanceDefinition & { textures?: never } })) |
         ({ obj: string; body_mesh?: never; units?: number; axes?: string;
            wheels?: (Omit<Wheel, "mesh"> & { groups: string })[];
            rider?: Rider<ObjAttachment>;
            details?: Detail<ObjAttachment>[] } &
          ({ customization: "color"; paint_name: string } | { customization?: "none"; paint_name?: never } |
           { customization: "appearance"; paint_name?: string; appearance: AppearanceDefinition })));

    function register_vehicle(vehicle: Vehicle): LuaMultiReturn<[true | undefined, string | undefined, number | undefined]>;
    /** ID of the selected profile car for this SDK session. */
    function current_vehicle_id(): number | undefined;

    interface GarageStatus {
      id: string;
      name: string;
      class: Vehicle["class"];
      vehicle_id: number;
      status: "pending" | "no_donor" | "full" | "owned";
      /** One-based garage slot, only while owned. */
      slot?: number;
      selected: boolean;
      physics?: string;
    }
    /** Read-only snapshot for a vehicle registered by this mod (SDK 0.1.32). */
    function get_garage_status(vehicleId: string | number): GarageStatus | undefined;
    /** Add or replace one component on this mod's registered vehicle. */
    function set_component(vehicleId: string | number, component: Component): LuaMultiReturn<[boolean, string | undefined]>;
    /** Remove an added component; an overridden registration detail is restored. */
    function remove_component(vehicleId: string | number, componentId: string): boolean;
    /** Toggle a detail whose registered state is manual. */
    function set_detail(vehicleId: string | number, detailId: string, enabled: boolean): boolean;
    /** Move a registered detail attachment relative to its vehicle origin, in meters. */
    function set_detail_position(vehicleId: string | number, detailId: string, x: number, y: number, z: number): boolean;
    /** Move the detail with id "exhaust", if the vehicle registered one. */
    function set_exhaust_position(vehicleId: string | number, x: number, y: number, z: number): boolean;
    /** Override the native exhaust/NOS/backfire flame emitter with one vehicle-local position (and optional direction). */
    function set_nitro_flame_position(
      vehicleId: string | number,
      x: number,
      y: number,
      z: number,
      dx?: number,
      dy?: number,
      dz?: number,
    ): boolean;
    /** Override native exhaust/NOS/backfire flame emitters with 0..8 vehicle-local entries (`{}` disables flames). */
    function set_nitro_flame_positions(vehicleId: string | number, flames: NitroFlame[]): boolean;
    /** Restore the physics donor's native exhaust/NOS/backfire flame emitters. */
    function reset_nitro_flames(vehicleId: string | number): boolean;
    /**
     * Override bloom for one registered vehicle without affecting the world.
     * Accepts `{ power, threshold, intensity }`, `{ bloom: { power, threshold, intensity } }`,
     * `false` (disable), or `nil` (reset). Setting `power = 0` disables bloom for this car.
     */
    function set_bloom(
      vehicleId: string | number,
      config?: BloomConfig | { bloom: BloomConfig } | boolean | null,
    ): boolean;
    /** Read current bloom override state for one registered vehicle. */
    function get_bloom(vehicleId: string | number): BloomState | undefined;
    /** Clear any bloom override for one registered vehicle. */
    function reset_bloom(vehicleId: string | number): boolean;
    /** Set registered-vehicle colors and GTA-style material option selections, then persist them by owner and vehicle ID. */
    function set_appearance(vehicleId: string | number, appearance: AppearanceState): boolean;
    /** Read the persisted appearance state for one registered vehicle. */
    function get_appearance(vehicleId: string | number): AppearanceState | undefined;
    /** Catalog in registration order; installed excludes temporary garage previews. */
    function get_appearance_options(vehicleId: string | number): AppearanceChoice[] | undefined;
    /** Clear all custom appearance values and selections for one registered vehicle. */
    function reset_appearance(vehicleId: string | number): boolean;
    /** Current native vehicle lamp state while driving. */
    function get_light_state(): { headlights: boolean; tail_lights: boolean; brake_lights: boolean } | undefined;

    function weight_transfer_held(): boolean;
    /** SDK 1.3: steer for a spin or lean for a flip while holding Weight Transfer. */
    function control_air_rotation(scale: number, minimumDps?: number): "spin" | "flip" | undefined;
    /** SDK 1.4: steer for a barrel roll, lean for a flip, or combine both while airborne with Weight Transfer. */
    function control_air_tricks(scale: number, minimumDps?: number): "roll" | "flip" | "roll+flip" | undefined;
    /** SDK 1.5: call every tick to let offline race opponents roll or flip on jumps. */
    function control_ai_tricks(): void;
    /** Track this airborne tick and multiply native rotation while Weight Transfer is held (1..3). */
    function scale_air_rotation(scale: number): boolean;
    /** Attempt one free native nitro burst. Returns false if busy or denied. */
    function try_reward_boost(): boolean;
    /** Available during offline driving ticks. */
    function get_air_state(): AirState | undefined;
    /** Yaw for this tick only, clamped to ±1440 degrees per second. */
    function spin_airborne(degreesPerSecond: number): boolean;
    /** Returns bottles actually added to this vehicle, up to 10 total. */
    function add_nos(count: number): number;
    function get_player_pos(): Vec3 | undefined;
    /** Offline player visuals: X width, Y height, Z length. Finite factors clamp to 0.01..100. */
    function set_scale(x: number, y: number, z: number): boolean;
    /** Current shared player scale, initially {x: 1, y: 1, z: 1}. */
    function get_scale(): Vec3;
    function reset_scale(): void;
    function get_special_fill(): number | undefined;
    function set_special_fill(value: number): boolean;
    function refill_nos(): boolean;
    function set_special_recharge_mult(mult: number): void;
    function set_ai_ratio_mult(mult: number): void;
    function set_rubberband_mult(mult: number): void;
    function is_bike(): boolean;
    function get_nos(): LuaMultiReturn<[number | undefined, number | undefined]>;
    function set_bike_nos_bonus(bonus: number): void;
  }

  interface BloomConfig {
    /** 0 disables bloom completely for this car; default 1.0 (0..4). */
    power?: number;
    /** Brightness cutoff above which this car blooms (0..1, default 0.70). */
    threshold?: number;
    /** Bloom strength multiplier for this car (0..4, default 1.0). */
    intensity?: number;
  }

  interface BloomState {
    enabled: boolean;
    active: boolean;
    power: number;
    threshold: number;
    intensity: number;
  }

  interface CruiseState extends Vec3 {
    /** First tick of this session. A pause and resume preserves the session. */
    started: boolean;
    on_foot: boolean;
    /** Driving a hijacked traffic vehicle. */
    traffic: boolean;
    /** Current hijacked or parked NPC vehicle. */
    traffic_id?: number;
    /** Normalized native engine audio input while driving, when available. */
    engine_rev?: number;
    /** No wheels touching ground, when the local simulation is available. */
    airborne?: boolean;
    zoom: number;
    /** Driven vehicle's class, or the personal class on foot. */
    vehicle_class: number;
    personal_class: number;
    bike: boolean;
    profiled: boolean;
    weight_transfer: boolean;
    /** Signed forward speed in m/s while driving. */
    forward_speed?: number;
    vehicle_pitch?: number;
    vehicle_roll?: number;
    wheelie?: boolean;
    stoppie?: boolean;
    dt: number;
    /** Scaled seconds before the simulation step is capped. */
    animation_dt: number;
    yaw: number;
    pitch: number;
    steer: number;
    forward: number;
    turn: number;
    tilt: number;
    speed: number;
    nearest: number;
    contact_speed: number;
    /** New on-foot traffic impact. Horizontal vehicle velocity and speed in m/s. */
    vehicle_hit?: { id: number; vx: number; vz: number; speed: number };
    gas: boolean;
    brake: boolean;
    handbrake: boolean;
    look_back: boolean;
    camera: boolean;
    flash: boolean;
  }

  interface CruiseOptions {
    /** Silence native and custom radio output while on foot; station timing is preserved. */
    mute_radio?: boolean;
  }

  interface EntryPreview extends Vec3 {
    vehicle_x: number;
    vehicle_y: number;
    vehicle_z: number;
    bike: boolean;
    id?: number;
    kind: "personal" | "traffic";
    /** -1 for the left door, +1 for the right door. */
    side: number;
    yaw: number;
    vehicle_yaw: number;
    distance: number;
    ready: boolean;
  }

  interface EntryTarget extends EntryPreview {
    token: number;
  }

  interface ExitLanding extends Vec3 {
    /** Signed offsets from the vehicle center in meters. */
    side: number;
    forward: number;
    yaw: number;
    carry: boolean;
    vehicle_x: number;
    vehicle_y: number;
    vehicle_z: number;
    vehicle_pitch: number;
    vehicle_roll: number;
  }

  interface VehicleProfile {
    vehicle_class: 0 | 1 | 2 | 3 | 4 | 5 | 6 | 9 | 10;
    /** km/h */
    top: number;
    /** m/s² */
    accel: number;
    /** m/s² */
    brake: number;
    drag: number;
    grip: number;
    loss: number;
    half_width?: number;
    half_length?: number;
    wheelbase?: number;
    /** Degrees of steering lock. */
    steering?: number;
    /** NPC cruising speed ceiling in km/h, zero disables it. */
    traffic_speed?: number;
  }

  interface MoveResult extends Vec3 {
    distance: number;
    airborne: boolean;
    aim_origin: Vec3;
  }

  interface TraceResult extends Vec3 {
    distance: number;
    hit: boolean;
    vehicle: boolean;
    target?: Vec3 & { id: number };
  }

  interface NearbyActor extends Vec3 {
    id: number;
    yaw: number;
    distance: number;
    speed: number;
    vx: number;
    vz: number;
  }

  type PedestrianTask = "native" | "wait" | "talk" | "recover" | "walk" | "flee" | "avoid" | "handsup" | "cower";
  type PedestrianEvent = "aim" | "shot" | "blast" | "traffic" | "hijack";
  interface PedestrianState extends Vec3 {
    id: number;
    yaw: number;
    speed: number;
    vx: number;
    vz: number;
    held: boolean;
    scripted: boolean;
    task: PedestrianTask | "move";
    remaining: number;
    look_yaw?: number;
    native_state?: number;
    native_reaction?: number;
    event?: Vec3 & {kind: PedestrianEvent};
  }
  interface Pedestrian extends NearbyActor, PedestrianState {
    /** ID zero identifies the personal car. */
    vehicle_hit?: { id: number; vx: number; vz: number; speed: number };
  }

  interface TrafficCar extends NearbyActor {
    acceleration: number;
    vehicle_class: number;
    native_class: number;
    bike: boolean;
    profiled: boolean;
    stopped: boolean;
    slowing: boolean;
    ai_stopped: boolean;
    crashing: boolean;
    held: boolean;
    controlled: boolean;
    parked: boolean;
    hit_player: boolean;
    wheel_phase: number;
    visual_wheel: number;
    jitter?: number;
    grounded?: boolean;
  }

  type PadControl = "a" | "b" | "x" | "y" | "lb" | "rb" | "lt" | "rt" | "l3" | "r3"
    | "up" | "down" | "left" | "right" | "select" | "left_stick" | "right_stick";
  interface ControlAction {
    id: string;
    pad?: PadControl;
    anchor?: "left" | "right";
    x?: number;
    y?: number;
    radius?: number;
    icon?: number;
    nub?: number;
    drag?: boolean;
    gesture?: boolean;
    continuous?: boolean;
    /** Suppress just this controller button in an overlay layout. */
    consume?: boolean;
    native?: "camera" | "city_map";
    /** 100..5000 ms. A city_map hold ignores taps and also works in exclusive mode. */
    hold_ms?: number;
  }
  interface ControlState {
    dx: number;
    dy: number;
    [action: string]: boolean | number | { x: number; y: number }
      | { down: boolean; pressed: boolean; dx: number; dy: number };
  }
  interface TouchCapture {
    down: boolean;
    pressed: boolean;
    released: boolean;
    dragged: boolean;
    pad: boolean;
    dx: number;
    dy: number;
  }
  namespace controls {
    /** Touch edges and displacement for this action. Visibility and feedback last one tick. */
    function capture(action: string, hidden?: boolean, latched?: boolean): TouchCapture | undefined;
    /** Load a 128x128 RGBA8 icon relative to the mod directory. */
    function icon(path: string): number | undefined;
    function define(layout: { exclusive?: boolean; actions: ControlAction[] }): number | undefined;
    /** Claim the layout for this tick, or release it with no argument. */
    function use(layout?: number): ControlState | undefined;
    /** Override a touch button for this tick. Angle is clockwise in radians from up. */
    function indicate(action: string, icon: number, arrow?: number, angle?: number): true | undefined;
  }

  namespace player {
    /** Claim offline Career Cruise for this tick. Starts on foot. */
    function cruise(options?: CruiseOptions): CruiseState | undefined;
    /** Nearest first; radius in meters. IDs are valid only while tracked. */
    function traffic(radius?: number, limit?: number): TrafficCar[] | undefined;
    function pedestrians(radius?: number, limit?: number): Pedestrian[] | undefined;
    function hold_traffic(id: number, seconds: number): true | undefined;
    function hold_pedestrian(id: number, seconds: number): true | undefined;
    function pedestrian_state(id: number): PedestrianState | undefined;
    function pedestrian_task(id: number, task: PedestrianTask, seconds?: number, vx?: number, vz?: number): true | undefined;
    function pedestrian_look_at(id: number, x: number, z: number, seconds: number): number | undefined;
    function pedestrian_move(id: number, vx: number, vz: number): true | undefined;
    function pedestrian_path(id: number): (Vec3 & {distance: number}) | undefined;
    function pedestrian_blocked(id: number, dx: number, dz: number): boolean | undefined;
    function pedestrian_event(kind: PedestrianEvent, x: number, y: number, z: number, radius: number, id?: number): number | undefined;
    function spawn_pedestrian(x: number, y: number, z: number, yaw: number): number | undefined;
    function remove_pedestrian(id: number): true | undefined;
    function personal_rider(): true | undefined;
    function world_to_screen(x: number, y: number, z: number): {x: number; y: number; depth: number} | undefined;
    /** ID zero is the personal vehicle. Dimensions are half-extents in meters. */
    function vehicle_bounds(id: number, width: number, length: number, bike?: boolean): true | undefined;
    /** SDK 0.1.33. Get a copy. Zero selects the personal vehicle, "active" the current drive. */
    function vehicle_profile(id: number | "active"): VehicleProfile | undefined;
    /** Replace the profile, or explicitly pass undefined to clear it. */
    function vehicle_profile(id: number | "active", profile: VehicleProfile | undefined): true | undefined;
    function replace_actor(id: number, model: number, frame?: number, yaw?: number, offsetY?: number,
                           alignGround?: boolean, smoothingSeconds?: number, fromFrame?: number, blend?: number):
                           LuaMultiReturn<[boolean | undefined, (Vec3 & {yaw: number}) | undefined]>;
    /** Renew each tick. ID zero selects the vehicle being driven. */
    function engine_sound(id: number, sample: number, gain?: number, rate?: number, pan?: number,
                          one_shot?: boolean): boolean | undefined;
    /** Scale pedestrian and NPC car spawn targets from 0 to 1. Omit both to restore. */
    function set_population(pedestrians?: number, cars?: number): LuaMultiReturn<[boolean | undefined, boolean | undefined]>;
    function move(speed: number, yaw: number, pitch: number, cameraDistance?: number, strafe?: number,
                  options?: {jump?: boolean; crouch?: boolean; look_back?: boolean; carry?: boolean;
                            jump_speed?: number; gravity?: number; heading?: number; zoom?: number}): MoveResult | undefined;
    /** Inspect the nearest eligible vehicle once per tick without changing the approach. */
    function entry_preview(): EntryPreview | undefined;
    /** Start or refresh an entry approach. Pass the token to keep tracking it. */
    function entry_target(token?: number, lateral?: number, forward?: number): EntryTarget | undefined;
    /** Enter the targeted vehicle when ready, or use the legacy boolean personal/nearest selector. */
    function enter(token?: number | boolean): "personal" | "traffic" | undefined;
    function exit(options?: {bail?: boolean}): LuaMultiReturn<[true, ExitLanding] | [undefined, undefined]>;
    function handling(top: number, accel: number, brake: number, drag: number, grip: number,
                      loss: number): true | undefined;
    /** On-foot ground height. Shares the trace budget. Total vertical span up to 30 m. */
    function ground_y(x: number, y: number, z: number, above: number, below: number): number | undefined;
    function trace(yaw: number, pitch: number, range: number, radius?: number,
                   originX?: number, originY?: number, originZ?: number): TraceResult | undefined;
    function stop_traffic(seconds: number): true | undefined;
    function stop_traffic_near(x: number, y: number, z: number, radius: number, seconds: number): number | undefined;
  }

  namespace actor {
    function load(path: string): number | undefined;
    /** Draw one frame of a textured M3A model. Fractional frames interpolate. */
    function draw(id: number, frame: number, x: number, y: number, z: number, yaw?: number, scale?: number,
                  options?: {from_frame?: number; blend?: number; pitch?: number; roll?: number; opacity?: number;
                             additive?: boolean; screen?: boolean; attach?: number; tint?: number;
                             pitch_follow?: number; roll_follow?: number}): boolean;
    /** Up to 512 groups of x, y, z, width, height, rotation in radians, ARGB multiplier. */
    function sprites(id: number, yaw: number, pitch: number, additive: boolean, values: number[]): boolean;
  }

  namespace sfx {
    function load(path: string): number | undefined;
    /** Channel 0 mixes freely. Channels 1..16 replace this mod's previous sound on that channel. */
    function play(id: number, gain?: number, channel?: number): boolean;
  }

  namespace world {
    function city_id(): number | undefined;
    function city_name(): string;
    function in_gameplay(): boolean;
    /** Loads a native MC3 .mesh (or auto-converts Wavefront .obj + .mtl to .mesh). */
    function load_mesh(relPath: string): number | undefined;
    /** Alias for load_mesh(); auto-converts .obj + .mtl to native MC3 .mesh. */
    function load_obj(relPath: string): number | undefined;
    function spawn_mesh(
      meshId: number,
      x: number,
      y: number,
      z: number,
      scale?: number,
      spinSpeed?: number,
      bobAmp?: number,
      cityId?: number,
    ): number | undefined;
    /** Spawn with independent X, Y, and Z scale values, clamped to 0.01..100. */
    function spawn_mesh_scaled(meshId: number, x: number, y: number, z: number, scaleX: number, scaleY: number, scaleZ: number, spinSpeed?: number, bobAmp?: number, cityId?: number): number | undefined;
    function set_mesh_pos(instanceId: number, x: number, y: number, z: number): boolean;
    /** Change independent X, Y, and Z scale values for an existing instance. */
    function set_mesh_scale(instanceId: number, scaleX: number, scaleY: number, scaleZ: number): boolean;
    function set_mesh_visible(instanceId: number, visible: boolean): boolean;
    function remove_mesh(instanceId: number): boolean;
    function clear_meshes(): void;
    function snap_ground(x: number, z: number, topY?: number, botY?: number): number | undefined;
    function get_flare_positions(): Vec3[];
    /** Spawns MC3's native 500-particle collectible pickup burst at (x, y, z). */
    function spawn_pickup_fx(x: number, y: number, z: number, groundY?: number): boolean;
  }

  namespace mem {
    function read_u8(va: number): number | undefined;
    function read_u32(va: number): number | undefined;
    function read_f32(va: number): number | undefined;
    function write_u8(va: number, val: number): boolean;
    function write_u32(va: number, val: number): boolean;
    function write_f32(va: number, val: number): boolean;
  }

  interface RadioFolderOptions {
    /** Display station name shown on the HUD banner. */
    station?: string;
    station_name?: string;
    /** Randomize track order when advancing (default false). */
    shuffle?: boolean;
    /** Playback gain from 0.0 to 2.0 (default 1.0). */
    volume?: number;
    /** Mute MC3's native soundtrack while playing (default true). */
    mute_native?: boolean;
    /** Show a brief HUD Now-Playing banner on track changes (default true). */
    hud_banner?: boolean;
    /** Map in-game Radio Next / Prev controls to custom radio (default true). */
    intercept_controls?: boolean;
    /** Start playing track 1 automatically (default true). */
    autoplay?: boolean;
    /** Scan subfolders recursively (default false). */
    recursive?: boolean;
  }

  interface RadioState {
    active: boolean;
    playing: boolean;
    paused: boolean;
    station_name: string;
    folder: string;
    track_title: string;
    track_path: string;
    track_index: number;
    track_count: number;
    shuffle: boolean;
    volume: number;
    mute_native: boolean;
    hud_banner: boolean;
    intercept_controls: boolean;
    elapsed_sec: number;
    duration_sec: number;
  }

  interface RadioTrackInfo {
    index: number;
    title: string;
    path: string;
  }

  namespace radio {
    /** Scans a folder (mod-relative or absolute) for audio tracks and optionally starts playback. */
    function set_folder(path: string, opts?: RadioFolderOptions): LuaMultiReturn<[number] | [undefined, string]>;
    function clear_tracks(): void;
    function add_track(path: string, title?: string): LuaMultiReturn<[boolean, string?]>;
    function play(index?: number): boolean;
    function pause(): void;
    function resume(): void;
    function stop(): void;
    function next(): boolean;
    function prev(): boolean;
    function set_station_name(name: string): void;
    function set_shuffle(enabled: boolean): void;
    function set_volume(volume: number): void;
    function set_mute_native(enabled: boolean): void;
    function set_hud_banner(enabled: boolean): void;
    function set_intercept_controls(enabled: boolean): void;
    function state(): RadioState;
    function tracks(): RadioTrackInfo[];
  }
}

declare function require(modulePath: string): unknown;
