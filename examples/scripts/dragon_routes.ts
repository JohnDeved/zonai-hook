// The three elemental dragons' ways on the map: a line for each on the surface and one in the Depths, and a labelled
// marker at each chasm they go down or come up through. Everything is read from the game's own map files through the
// SDK (game.rail, game.place) and drawn with the map by the bulk_markers library (game.map.overlay). Its own only:
// other scripts' and mods' markers stay as they are, and these go with the script or its switch.
import { cut, follow, railOf } from './lib/rails'

const DRAGONS = [
  { actor: 'Enemy_Dragon_Fire', name: 'Dinraal', color: 0xff5a36ff },
  { actor: 'Enemy_Dragon_Ice', name: 'Naydra', color: 0x5ac8ffff },
  { actor: 'Enemy_Dragon_Electric', name: 'Farosh', color: 0xffd23cff },
]
const CHASM = 'CaveEntranceSpecial' // the chasms' category (data/game/locations.txt)
const STEP = 60 // metres between a line's places

const wanted = game.switch('Dragon routes on the map')
const overlay = game.map.overlay()
let shown = false

function show(): void {
  const markers: MapOverlayMarker[] = []
  const routes: MapOverlayRoute[] = []
  for (const { actor, name, color } of DRAGONS) {
    const rail = railOf(actor)
    if (!rail) {
      game.note("Dragon routes: no rails.txt beside the SDK's data (tools/gen/world.py)", true)
      return
    }
    const { pieces, crossings } = cut(follow(rail, STEP))
    routes.push(...pieces.map(({ layer, points }) => ({ points, layer, color, width: 4 })))
    for (const { at, down } of crossings) {
      const chasm = game.place.near(CHASM, at, 100)
      const label = `${name} - ${down ? 'Enter' : 'Exit'} Depths`
      markers.push({ at: chasm?.at ?? at, color, label: chasm ? `${label}: ${chasm.name}` : label })
    }
  }
  const drawn = overlay.set({ markers, routes })
  console.log(
    `${routes.length} lines, ${markers.length} chasms${drawn ? '' : ': drawn once bulk_markers is in'}`
  )
}

game.on('frame', () => {
  if (wanted() !== shown) {
    shown = !shown
    if (shown) {
      show()
    } else {
      overlay.clear()
    }
  }
})
