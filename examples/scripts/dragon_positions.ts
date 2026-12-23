// The three elemental dragons on the map where they are now, moving with them, near or far: a labelled marker each, at
// the place the game itself keeps (lib/dragons.ts). A dragon whose place cannot be read or believed has none.
// Off until asked for: the value "Dragon positions" in the panel at 1 (dragon_positions.show). A script's switch cannot
// start off, so the value is what asks; the switch (dragon_positions.on) takes the markers off when Scripts goes off too.
import { DRAGONS, watchDragons } from './lib/dragons'
import { DEPTHS_BELOW } from './lib/rails'

const EVERY = 1000 // milliseconds between two looks: about 5 metres of a dragon's way
const allowed = game.switch('Dragon positions on the map (its value at 1)')
const asked = game.value('show', 'Dragon positions on the map (0 off, 1 on)', 0, 1, 0)
const overlay = game.map.overlay()
const watch = watchDragons()
let timer: number | undefined
let shown = false

function look(): void {
  const markers: MapOverlayMarker[] = watch.now().map(({ dragon, at }) => ({
    at,
    layer: at[1] < DEPTHS_BELOW ? 2 : 1,
    color: dragon.color,
    label: dragon.name,
  }))
  if (markers.length > 0) {
    overlay.set({ markers })
  } else if (shown) {
    overlay.clear()
  }
  shown = markers.length > 0
}

function again(): void {
  timer = game.after(EVERY, again) // (first: a look that throws does not end it)
  look()
}

/** as the switch and the value stand: a look a second, or nothing on the map and nothing running */
function stand(): void {
  if (timer !== undefined) {
    game.cancel(timer)
    timer = undefined
  }
  watch.forget()
  if (allowed() && asked() >= 0.5) {
    again()
  } else if (shown) {
    overlay.clear()
    shown = false
  }
}

allowed.onChange(stand)
asked.onChange(stand)
game.on('game_loaded', () => watch.forget())

// dragons: what the game data has for each, also while they are not on the map
game.on('command', line => {
  if (line === 'dragons') {
    for (const { name, path } of DRAGONS) {
      console.log(
        name,
        path,
        game.gd
          .get_vec3(path)
          ?.map(v => v.toFixed(1))
          .join(' ') ?? 'not there'
      )
    }
  }
})
