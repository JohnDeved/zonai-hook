// Counts what goes into the pouch (a prefix on the game's pouch_add, a named place in data/names.txt) and keeps the
// count per save slot in the SDK's per-save store (written when the game writes the slot): a note with it each time a
// slot loads. Copy into <data>/zonai/scripts/ while the game runs.
const mod = 'pickups'
let total = 0

game.patch.prefix('pouch_add', () => {
  total++
  game.store.set(mod, 'total', String(total)) // the store works on any thread; natives only on the main one
})

game.on('store_loaded', (slot: number) => {
  total = Number(game.store.get(mod, 'total') || 0)
  game.note(`Slot ${slot}: ${total} things picked up so far`)
})
