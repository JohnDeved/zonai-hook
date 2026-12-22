// Where Link is: a note every so many seconds (a value in the Zonai Hook panel), and one when he goes below the
// surface (y under 0: the Depths). Copy it and lib/ into <data>/zonai/scripts/ while the game runs.
import { onceEvery } from './lib/every'

const seconds = game.value('seconds', 'Where: a note every (s)', 5, 600, 60)
const due = onceEvery(seconds)
let below = false

game.on('frame', () => {
  const pos: Vec3 | undefined = game.player.pos()
  if (!pos) {
    return
  }
  if (due()) {
    game.note(`Link at ${pos.map(v => v.toFixed(0)).join(', ')}`)
  }
  if (pos[1] < 0 !== below) {
    below = pos[1] < 0
    game.note(below ? 'Below the surface' : 'Back on the surface')
  }
})
