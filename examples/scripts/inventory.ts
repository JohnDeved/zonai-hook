// The pouch in a script: the bows once a save is applied (game_loaded, game.enum, game.pouch.items), a note with the
// item's own name (game.msg.text) when a count changes (pouch_changed), and a bow's life as it is used (pouch_item).
// Copy into <data>/zonai/scripts/ while the game runs.
game.on('game_loaded', () => {
  const bows = game.pouch.items(game.enum.PouchCategory.Bow)
  const equipped = game.pouch.equipped('Bow')
  console.log(
    `${bows.length} bows:`,
    bows
      .map((b: PouchItem) => `${b.name} (${b.count})${b.index === equipped ? ' equipped' : ''}`)
      .join(', ')
  )
})

game.on('pouch_item', e => {
  if (e.category === 'Bow' && e.field === 'Life') {
    console.log(`bow ${e.index}: life ${e.old} -> ${e.new}`)
  }
})

game.on('pouch_changed', e => {
  const name = game.msg.text('ActorMsg/PouchContent', `${e.item}_Name`) || e.item
  game.note(`${name}: ${e.old} -> ${e.new}`)
})
