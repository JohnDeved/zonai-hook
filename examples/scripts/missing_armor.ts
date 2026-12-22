// The armor you do not have yet, on the map: a marker at each chest that holds a piece and each stand that sells one,
// with its name (and price) under the cursor and an arrow while it is above or below you. A marker goes by itself as
// soon as its piece is in the inventory, upgraded or not, and comes back when it is sold. The places are read from the
// game's own map files through the SDK (game.item); pieces that people hand over or that shops keep behind the counter
// are not in those, so not here. Nothing in the game is changed, and only the script's own markers go with it.
//
// "Spoiler-free" in the panel (off at first) leaves only what is proven to need no solving: everything that belongs to a
// quest or a puzzle goes, and everything it is not known of. For a quest not yet accepted, where the one who gives it is
// known, a marker "Quest start" stands there instead; it goes once the quest is accepted, and the reward stays hidden.
import { ACCESS } from './lib/armor_access'

const COLOR = { chest: 0x28e5deff, sale: 0xffa44aff, start: 0xffffffff }
const LOOK_AGAIN = 1000 // ms between two looks at the quests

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

/** what is to be on the map now, as one word: another one, and the map is set again */
function wish(): string {
  if (!wanted() || (!read && !game.player.pos())) {
    // (the names are there once a save is in)
    return 'off'
  }
  if (spoilerFree() < 0.5) {
    return 'all'
  }
  look()
  return `free ${starts
    .filter(s => accepted(s.quest) === false)
    .map(s => s.quest)
    .join(' ')}`
}

function look(): void {
  if (read) {
    return
  }
  read = true
  places = finds()
  starts = questStarts(places)
  if (!places.length) {
    game.note("Missing armor: no finds.txt beside the SDK's data (tools/gen/world.py)", true)
  }
}

function show(what: string): void {
  if (what === 'off') {
    overlay.clear()
    return
  }
  look()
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
let looked = 0

game.on('frame', () => {
  const now = Date.now()
  if (shown.startsWith('free') && wanted() && spoilerFree() >= 0.5 && now - looked < LOOK_AGAIN) {
    return // (the quests, once a second)
  }
  looked = now
  const what = wish()
  if (what !== shown) {
    shown = what
    show(what)
  }
})
