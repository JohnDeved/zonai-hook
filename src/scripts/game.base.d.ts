// The scripts' API, the part written by hand (src/scripts/game.base.d.ts). tools/gen/docs.py --dts appends the generated
// part: the natives by area (merged into Game), the game's enums, script nodes, game data paths, the SDK's events and
// game.h's offsets. docs/js/api.md.
type Vec3 = [number, number, number]
/** an actor: its address, or "player" */
type Actor = number | 'player'
type AnyString = string & {}
/** one of U's names when written as a literal (a misspelt one is an error), or any string from a variable */
type Named<T extends string, U extends string> = string extends T ? T : T extends U ? T : U
/** game.map.icon_add's options for an icon at a place in the world, each off unless given */
interface MapIconOptions {
  /** 0 sky, 1 surface (the default), 2 depths */
  layer?: 0 | 1 | 2
  /** 0xRRGGBBAA (0 or none: the SDK's) */
  color?: number
  /** on the maps: a static chevron inside its dot while it is above or below the player */
  altitude?: boolean
  /** in the world: a small marker over it with its distance, only while it can be seen (needs the world_marker library) */
  world?: boolean
  /** on the minimap: held at the rim along its bearing while it is outside (map.icon_edge) */
  edge?: boolean
}
interface PouchItem {
  index: number
  name: string
  count: number
  effect?: string
  value?: number
}
/** a marker of game.map.overlay's */
interface MapOverlayMarker {
  /** its place in the world: [x, y, z], or [x, z] when its height is not known (then no chevron above or below) */
  at: Vec3 | [x: number, z: number]
  /** 0 sky, 1 surface (the default), 2 depths */
  layer?: 0 | 1 | 2
  /** 0xRRGGBBAA */
  color?: number
  /** said while the full map's cursor is on it: one line, 255 bytes at most */
  label?: string
  /** what is to be had there: each piece by the IDs it has as found and upgraded (Armor_...). The marker goes once all
   * are in the inventory; till then its label names those still missing */
  armor?: { label?: string; ids: string[] }[]
}
/** an open line of game.map.overlay's, under its markers */
interface MapOverlayRoute {
  /** its places in order, two or more: [x, y, z] or [x, z] */
  points: (Vec3 | [x: number, z: number])[]
  /** 0 sky, 1 surface (the default), 2 depths */
  layer?: 0 | 1 | 2
  /** 0xRRGGBBAA, drawn opaque */
  color?: number
  /** 1 to 24 pixels of a 1080p picture (3) */
  width?: number
  dashed?: boolean
}
/** markers and routes of a script's own on the full map and the minimap, drawn with the map itself by the bulk_markers
 * library; nobody else's change with them, and they go with the script */
interface MapOverlay {
  /** its name for map.overlay_*: the script's, or <script>.<name> */
  readonly owner: string
  /** all of these in place of what it had: true when drawn, false while the bulk_markers library is not in (given again
   * by itself when it is). Throws why they are refused; what it had stays */
  set(all: { markers?: MapOverlayMarker[]; routes?: MapOverlayRoute[] }): boolean
  /** true when it had some */
  clear(): boolean
  /** what is there now (map.overlay_state), undefined while the library is not in */
  readonly state: { markers: number; routes: number; hidden: number; why: string } | undefined
}
/** a script's own switch (game.switch): called, whether it is on */
interface ScriptSwitch {
  (): boolean
  /** at a script's top level: fn on the game's main thread with how the switch stands as the script starts, then each
   * time that changes, whoever turns it: the panel, tools/zn, Scripts above it (fn(false) comes then too) */
  onChange(fn: (on: boolean) => void): boolean
}
/** a live number of the script's (game.value): called, the number as it is now */
interface ScriptValue {
  (): number
  /** at a script's top level: fn on the game's main thread with the number as the script starts, then each time it
   * changes, whoever sets it: the panel or tools/zn. While Scripts is off nothing is told; once it is on, what changed */
  onChange(fn: (value: number) => void): boolean
}
interface PatchContext {
  /** a register x0..x30 */
  x(i: number): number
  /** its low 32 bits, unsigned: w0..w30 */
  w(i: number): number
  setX(i: number, v: number): void
  /** a hook: the instruction there not run (on after it) */
  skip(): void
  /** the stack pointer as the game's code has it there */
  sp(): number
  /** the condition flags N Z C V as 8 4 2 1 */
  flags(): number
  setFlags(nzcv: number): void
  /** a prefix: return v at once (the function is not run) */
  ret(v: number): void
  /** a postfix: the function's argument i */
  arg(i: number): number
  /** a vector register as its float, s0..s31 */
  s(i: number): number
  /** s<i> set as the scalar instruction sets it (the rest of the register 0); a prefix returning a float: setS(0, v),
   * then ret(0) */
  setS(i: number, v: number): void
  /** a vector register as its double, d0..d31 */
  d(i: number): number
  setD(i: number, v: number): void
}
/** a patch as game.patch.* made it */
interface PatchHandle {
  /** false: the patch returns before any JavaScript (it costs nothing) */
  enabled: boolean
  /** the calls into its function so far */
  readonly calls: number
  /** left out: called more than its rate a second */
  readonly left: boolean
}
interface PatchOptions {
  /** the calls a second it may take before it is left out: 2000, at most 20000 */
  rate?: number
}
/** a DualSense trigger's slope effect as the game sets it */
interface TriggerSlope {
  /** the trigger (pass it back to game.dualsense.slope) */
  trigger: number
  start: number
  end: number
  lo: number
  hi: number
}
/** a button prompt as it is drawn: game.prompts.onDraw's */
interface ButtonPrompt {
  /** the kind of controller it is drawn for */
  device: number
  playstation: boolean
  /** the glyph's place in the button font */
  codepoint: number
  /** the player's own layout moves the buttons it names (then the drawn prompt says more than the font's) */
  moved: boolean
}
/** a mark over the game picture, in the game's UI: 1920 x 1080, [0, 0] its centre, y up. Colours 0xRRGGBBAA */
type PictureMark =
  | {
      /** a dot */
      at: [x: number, y: number]
      /** its diameter (16) */
      size?: number
      color?: number
      /** its ring (none) */
      line?: number
    }
  | {
      /** a polygon, its corners in order, three or more */
      points: [x: number, y: number][]
      /** its outline's width (3) */
      size?: number
      color?: number
      /** its outline (none) */
      line?: number
    }
interface NodeState<N extends keyof ExecuteNodes> {
  state: string
  done: boolean
  head: string
  outputs: Partial<ExecuteNodes[N]['out']>
}
interface Running<N extends keyof ExecuteNodes> {
  id: number
  readonly state: string
  readonly done: boolean
  readonly outputs: Partial<ExecuteNodes[N]['out']>
  stop(): number
  then(fn: (s: NodeState<N>) => void): void
}
interface NodeFn {
  /** a Query or OneShot node run once by its full name: its outputs and ok (game.query.<Name> and the rest: the same) */
  <N extends keyof OneShotNodes>(
    name: N,
    params?: OneShotNodes[N]['in'],
    owner?: Actor
  ): OneShotNodes[N]['out'] & { ok: boolean }
  /** a started node's state and outputs as text, by its id (what game.node.start gives has them typed) */
  state(id: number): string | undefined
  /** a started node stopped by its id: 1 when it was running */
  stop(id: number): number
  /** an Execute node over frames */
  start<N extends keyof ExecuteNodes>(
    name: N,
    params?: ExecuteNodes[N]['in'],
    owner?: Actor
  ): Running<N>
}
/** the scripts' own events; the SDK's (events.def) are added to Events by the generated part */
interface Events {
  frame: () => void
  /** the first frame after the scripts installed: the SDK's natives answer from here */
  ready: () => void
  /** before the scripts install again (unloading false: game.keep's objects go on) or are unloaded (true: false asks
   * again later, a second at most); natives marked "any thread" only */
  stop: (unloading: boolean) => boolean | void
  /** a Mac key down: its code (game.keys) */
  key: (code: number) => void
  /** 120 times a second: each Mac controller's touchpad (1 on a tap's tick, -1: it has none) and analog triggers */
  tick: (pads: { touchpad: number; lt: number; rt: number }[]) => void
  /** a command line (the command file, tools/zn) no command of the loader's took */
  command: (line: string) => void
}
/** the controller as game.pad.read() gives it */
interface PadState {
  /** the scripts take it (game.pad.take) */
  taken: boolean
  /** the buttons held, those pressed since the last read (game.buttons' bits) */
  held: number
  pressed: number
  /** the sticks, -1..1 (game.vec.axis takes a dead zone out) */
  lx: number
  ly: number
  rx: number
  ry: number
  /** the analog triggers, 0..1 (a Mac controller's; 0 without one) */
  lt: number
  rt: number
  /** when the game last read the controller, in ms */
  at: number
}
/** the event sequences' nodes (Seq...): game.seq.query.GetCameraFocusActorInfo() */
interface SeqCalls {
  query: SeqQueryCalls
  oneshot: SeqOneShotCalls
  execute: SeqExecuteCalls
}
interface Game {
  /** the Query nodes as calls, on the game's thread (in a handler): game.query.GetResidentPlayerPos() gives its
   * outputs in their types and ok, false when the node reported a failure; throws why it cannot run
   * (docs/reference/nodes) */
  query: QueryCalls
  /** the OneShot nodes, as game.query's */
  oneshot: OneShotCalls
  /** the Execute nodes, run over frames: each call starts one ({state, done, outputs, stop(), then(fn)}) */
  execute: ExecuteCalls
  /** the logic graphs' Trigger nodes, run once (their work runs as their IsDrive input rises), as game.query's */
  trigger: TriggerCalls
  /** the logic graphs' Hold nodes: each call starts one, held over frames till stopped (state "held"); a script's
   * nodes stop with it */
  hold: HoldCalls
  seq: SeqCalls
  /** the game's named events (docs/reference/events), on the game's thread */
  event: {
    /** an event started by its name (game.seq.oneshot.RequestEvent): it takes control of the game, and one that waits
     * for the player (a message) waits till they go on */
    request<E extends EventName | AnyString>(name: Named<E, EventName>): boolean
    /** whether an event plays now (game.query.IsPlayingMainEvent) */
    playing(): boolean
    /** whether the save has played that event (game.query.HavePlayedEvent) */
    played<E extends EventName | AnyString>(name: Named<E, EventName>): boolean
  }
  /** game data as properties: game.data.Pouch.Bow.Content[0].Life, game.data.DemonStatue_MeetCount = 2 (written on the
   * game's thread, in a handler); an enum by its member's name (docs/reference/gamedata) */
  data: GameData
  node: NodeFn
  /** the game's enums: game.enum.PouchCategory.Bow */
  enum: Enums
  /** at a script's top level: fn on each event */
  on<E extends keyof Events>(event: E, fn: Events[E]): boolean
  /** a library's or another script's own event (game.emit, h->emit): its data (JSON made an object) */
  on(event: string, fn: (data: unknown) => void): boolean
  /** fn on the game's main thread at its next frame */
  later(fn: () => void): void
  /** at a script's top level: a live number in the Zonai Hook panel (as <script>.<key>): a function reading it, and its
   * onChange */
  value(key: string, title: string, lo: number, hi: number, fallback: number): ScriptValue
  /** at a script's top level: a switch of its own in the Zonai Hook panel, under Scripts (as <script>.<key>, key "on"
   * by default; saved in zonai-mods.txt; off with Scripts): a function reading it, and its onChange */
  switch(title: string, key?: string): ScriptSwitch
  /** at a script's top level: another mod's switch by its key (freecam; tools/zn state lists them): a function reading it.
   * Only read. A key no mod has reads as on */
  modSwitch(key: string): () => boolean
  /** fn on the game's main thread once ms have passed (to about a frame): its id */
  after(ms: number, fn: () => void): number
  /** a timer of game.after's taken back */
  cancel(id: number): void
  /** game.h's named offsets and constants: game.offsets.WEAPON_FUSED */
  offsets: GameOffsets
  /** small 3D math on [x, y, z] (as <zonai/vec.h> in C); the game's directions: yaw about +y from +z, pitch up */
  vec: {
    add(a: Vec3, b: Vec3): Vec3
    sub(a: Vec3, b: Vec3): Vec3
    scale(a: Vec3, s: number): Vec3
    dot(a: Vec3, b: Vec3): number
    cross(a: Vec3, b: Vec3): Vec3
    len(a: Vec3): number
    /** length 1 (0 stays 0) */
    norm(a: Vec3): Vec3
    /** t 0 is a, 1 is b */
    lerp(a: Vec3, b: Vec3, t: number): Vec3
    /** the direction of a yaw and a pitch (radians) */
    dir(yaw: number, pitch: number): Vec3
    /** a direction's [yaw, pitch] */
    yawPitch(d: Vec3): [number, number]
    clamp(v: number, lo: number, hi: number): number
    /** how far toward a target to move in dt seconds at rate per second */
    ease(dt: number, rate: number): number
    /** a stick axis with its dead zone taken out */
    axis(v: number, deadzone: number): number
  }
  /** at a script's top level, fn on the game's thread there (2000 calls a second at most, then left out) */
  patch: {
    /** fn before the instruction at the place */
    hook<P extends Place | AnyString>(
      place: Named<P, Place>,
      fn: (ctx: PatchContext) => void,
      options?: PatchOptions
    ): PatchHandle
    /** fn after the instruction at the place (a load's result in its register) */
    after<P extends Place | AnyString>(
      place: Named<P, Place>,
      fn: (ctx: PatchContext) => void,
      options?: PatchOptions
    ): PatchHandle
    /** fn before the function at the place: it may change the arguments, or return at once (ctx.ret) */
    prefix<P extends Place | AnyString>(
      place: Named<P, Place>,
      fn: (ctx: PatchContext) => void,
      options?: PatchOptions
    ): PatchHandle
    /** fn when the function at the place returns: x0 / s0 / d0 its result, ctx.arg(i) its arguments */
    postfix<P extends Place | AnyString>(
      place: Named<P, Place>,
      fn: (ctx: PatchContext) => void,
      options?: PatchOptions
    ): PatchHandle
    /** a word of the game's code at the place (from the commit; taken back with the scripts) */
    word<P extends Place | AnyString>(place: Named<P, Place>, word: number): boolean
    /** the instruction at the place made a nop */
    nop<P extends Place | AnyString>(place: Named<P, Place>): boolean
  }
  /** a place's address (main + its offset), 0 for none */
  sym<P extends Place | AnyString>(place: Named<P, Place>): number
  /** an export of upstream's runtime by name: its address, 0 for none */
  upstream(name: string): number
  /** a game function (a place, or an address) by a natives.def-style signature ("i:si": returns i, p, u or v; ins i f
   * d s p u v, outs I U F D V S L T); in a handler, or in a patch on the thread it hit */
  call(place: string | number, sig: string, ...args: unknown[]): unknown
  /** one object a name, the same for every script (until they install again) */
  shared(name: string): Record<string, unknown>
  /** an event to every library and script (h->emit): data as text (an object: its JSON) */
  emit(name: string, data?: unknown): boolean
  /** the DualSense's adaptive triggers */
  dualsense: {
    /** at a script's top level: fn each time the game sets a trigger's slope effect, on the thread it sets it from
     * (natives marked "any thread" only); true takes it over (the game's own effect is not applied) */
    onSlope(fn: (effect: TriggerSlope) => boolean | void): boolean
    /** at a script's top level: fn each time the game turns a trigger's effect off */
    onOff(fn: (trigger: number) => void): boolean
    /** a slope effect on a trigger the handlers saw, as the game would set it (on the Mac's main thread, soon) */
    slope(trigger: number, start: number, end: number, lo: number, hi: number): boolean
  }
  note(text: string, bad?: boolean): void
  /** rows of the HUD, a box over the game's bottom left (16 for all mods): a row set (its label, a bar for a value
   * 0..1, a text, a colour: "#rrggbb", green, red, yellow, blue, white), or taken out (clear(): all of the script's).
   * They go when the script stops */
  hud: {
    set(key: string, row: { label?: string; value?: number; text?: string; color?: string }): void
    clear(key?: string): void
  }
  /** the controller: taken from the game (it gets one at rest; buttons held as it is given back stay away until let
   * go), read, buttons kept from the game until each is let go */
  pad: {
    take(on: boolean): void
    read(): PadState
    holdBack(buttons: number): void
  }
  input: {
    /** whether the game has an input free: no settings panel, the player's layouts do not use it */
    free(input: 'key0' | 'touchpad'): boolean
    /** whether the game has the input at all: false while the port's own settings panel or a text entry has it */
    active(): boolean
  }
  /** the button prompts the port draws */
  prompts: {
    /** at a script's top level: fn each time one is drawn, on the thread that draws it (natives marked "any thread" only);
     * true keeps the font's own glyph (a button icon mod's) in place of the drawn one. A glyph already drawn stays till
     * the port draws it anew */
    onDraw(fn: (prompt: ButtonPrompt) => boolean | void): boolean
  }
  /** dots and polygons over the game picture, for what is not on a map (there: game.map.icon_add, game.map.overlay). They
   * are the script's own and go with it; 256 marks and 8192 points for all scripts */
  marks: {
    /** key's marks, in place of those it had ([]: none), faded by alpha (0..1). Throws why they are refused; what it had
     * stays */
    set(key: string, marks: PictureMark[], alpha?: number): void
    /** key's taken out, or all of the script's */
    clear(key?: string): void
  }
  /** zonai.h's controller buttons: game.buttons.ZL */
  buttons: GameButtons
  /** zonai.h's Mac key codes: game.keys.DIGIT_0 */
  keys: GameKeys
  /** an object kept across the scripts' installs (an edit, a reload): this one's last value, or init the first time;
   * its fields as JSON (at most 64 KB, all scripts) */
  keep<T extends object>(key: string, init: T): T
}
declare const game: Game
declare const console: {
  log(...parts: unknown[]): void
  warn(...parts: unknown[]): void
  error(...parts: unknown[]): void
}
