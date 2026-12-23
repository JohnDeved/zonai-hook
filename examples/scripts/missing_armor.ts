// The armor you do not have yet, on the map: a marker at each chest that holds a piece and each stand that sells one,
// with its name (and price) under the cursor and an arrow while it is above or below you. A marker goes by itself as
// soon as its piece is in the inventory, upgraded or not, and comes back when it is sold. The places are read from the
// game's own map files through the SDK (game.item); pieces that people hand over or that shops keep behind the counter
// are not in those, so not here. Nothing in the game is changed, and only the script's own markers go with it.
// It is told of its switch, of "spoiler-free" (onChange) and of a loaded save (game_loaded). Only for what the game has
// no event for, a quest's step while spoiler-free and a player not in the world yet, it looks again once a second.
//
// "Spoiler-free" in the panel (off at first) leaves only what is proven to need no solving: everything that belongs to a
// quest or a puzzle goes, and everything it is not known of. For a quest not yet accepted, where the one who gives it is
// known, a marker "Quest start" stands there instead; it goes once the quest is accepted, and the reward stays hidden.
import { ACCESS } from './lib/armor_access'

const COLOR = { chest: 0x28e5deff, sale: 0xffa44aff, start: 0xffffffff }
const LOOK_AGAIN = 1000 // ms between two looks at what no event tells of

const wanted = game.switch('Missing armor on the map')
const spoilerFree = game.value('spoiler_free', 'Missing armor: spoiler-free (0 off, 1 on)', 0, 1, 0)
const overlay = game.map.overlay()

interface Find {
  item: string
  how: string
  at: Vec3
  layer: 0 | 1 | 2
  price: number
  /** what is proven of how it is reached; anything else is "unknown" */
  access: 'free' | 'puzzle' | 'quest' | 'gated' | 'unknown'
  quest: string | undefined
}

/** what the map files prove, and only where they prove nothing the list made by hand */
function accessOf(
  item: string,
  x: number,
  z: number,
  proven: string,
  quest: string
): Pick<Find, 'access' | 'quest'> {
  if (proven === 'open') {
    return { access: 'free', quest: undefined }
  }
  if (proven === 'quest' || proven === 'gated') {
    return { access: proven, quest: proven === 'quest' ? quest : undefined }
  }
  const known = ACCESS[`${item}@${Math.round(x)},${Math.round(z)}`] ?? ACCESS[item]
  return { access: known?.is ?? 'unknown', quest: known?.quest }
}

const layerOf = (layer: number): Find['layer'] => (layer === 0 || layer === 2 ? layer : 1)

/** every place the map files have a piece of armor at */
function finds(): Find[] {
  const all: Find[] = []
  for (let first = 0; first >= 0;) {
    const page = game.item.places('Armor_*', first)
    if (!page) {
      break
    }
    for (const row of page.rows.split('\n').filter(Boolean)) {
      const [item = '', how = '', x, y, z, layer, price, proven = '', quest = ''] = row.split(' ')
      const at: Vec3 = [Number(x), Number(y), Number(z)]
      const access = accessOf(item, at[0], at[2], proven, quest)
      all.push({ item, how, at, layer: layerOf(Number(layer)), price: Number(price), ...access })
    }
    first = page.next
  }
  return all
}

/** the piece by every ID it can have: as found, and after each upgrade */
const idsOf = (item: string): string[] =>
  game.item.ranks(item)?.split('\n').filter(Boolean) ?? [item]

function marker({ item, how, at, layer, price }: Find): MapOverlayMarker {
  const name = game.msg.text('ActorMsg/PouchContent', `${item}_Name`) || item // in the game's language
  const label = how === 'sale' ? `${name} (${price.toLocaleString('en')} Rupees)` : name
  return {
    at,
    layer,
    color: how === 'sale' ? COLOR.sale : COLOR.chest,
    label,
    armor: [{ label, ids: idsOf(item) }],
  }
}

/** true or false by the quest's own step; undefined when it cannot be read */
function accepted(quest: string): boolean | undefined {
  const step = game.gd.get_enum(`Step_${quest}`)
  return step ? step !== 'NotReady' && step !== 'Ready' : undefined
}

/** the quests with a chest among their rewards whose giver's place is known, and all pieces each has */
function questStarts(
  all: Find[]
): { quest: string; at: Vec3; layer: Find['layer']; pieces: string[] }[] {
  const pieces = new Map<string, string[]>()
  for (const { how, quest, item } of all) {
    if (how === 'chest' && quest) {
      pieces.set(quest, [...(pieces.get(quest) ?? []), item])
    }
  }
  return [...pieces].flatMap(([quest, items]) => {
    const giver = game.quest.start(quest)
    return giver ? [{ quest, at: giver.at, layer: layerOf(giver.layer), pieces: items }] : []
  })
}

let places: Find[] = []
let read = false
let starts: ReturnType<typeof questStarts> = []

/** one marker a quest, however many pieces it has, saying nothing of them (it goes, too, once all are had) */
const startMarker = ({ at, layer, pieces }: (typeof starts)[number]): MapOverlayMarker => ({
  at,
  layer,
  color: COLOR.start,
  label: 'Quest start',
  armor: pieces.map(item => ({ ids: idsOf(item) })),
})

/** what is to be on the map while the switch is on, as one word: another one, and the map is set again */
function wish(free: boolean): string {
  if (!read && !game.player.pos()) {
    // (the names are there once a save is in)
    return 'off'
  }
  if (!free) {
    return 'all'
  }
  readPlaces()
  return `free ${starts
    .filter(s => accepted(s.quest) === false)
    .map(s => s.quest)
    .join(' ')}`
}

function readPlaces(): void {
  if (read) {
    return
  }
  read = true
  places = finds()
  starts = questStarts(places)
  if (!places.length) {
    game.note('Missing armor: no map data: close the game, run tools/zn.py install', true)
  }
}

function show(what: string): void {
  if (what === 'off') {
    overlay.clear()
    return
  }
  readPlaces()
  const free = what !== 'all'
  const open = new Set(what.split(' ').slice(1))
  const markers = [
    ...places.filter(f => !free || f.access === 'free').map(marker),
    ...starts.filter(s => free && open.has(s.quest)).map(startMarker),
  ]
  const drawn = overlay.set({ markers })
  const { state } = overlay
  const which = `${markers.length} of ${places.length} places of armor${free ? ', spoiler-free' : ''}`
  const now = drawn && state ? `${state.hidden} had already` : 'drawn once bulk_markers is in'
  console.log(`${which}: ${now}`)
}

let shown = 'off'
let again = 0 // the timer of the next look: there only while the switch is on and something has no event

function put(what: string): void {
  if (what !== shown) {
    shown = what
    show(what)
  }
}

/** while the switch is on: the map as it is to be now, and a next look only where no event will say. (That one asks no
 * switch: a change is told, and it is another look's then) */
function look(free: boolean): void {
  game.cancel(again)
  const what = wish(free)
  if (what === 'off' || (what !== 'all' && starts.length > 0)) {
    again = game.after(LOOK_AGAIN, () => look(free))
  }
  put(what)
}
const update = (): void => look(spoilerFree() >= 0.5)

wanted.onChange(on => {
  if (on) {
    shown = 'off' // (told anew after an install that was refused: "stop" had cleared the map)
    update()
  } else {
    game.cancel(again)
    put('off')
  }
})
const updateIfOn = (): void => {
  if (wanted()) {
    update()
  }
}
spoilerFree.onChange(updateIfOn)
game.on('game_loaded', updateIfOn) // a save is in, or another one: the player there, its own quests
