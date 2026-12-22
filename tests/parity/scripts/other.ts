// Another script's markers beside the examples': they must stay whatever happens to those.
const mine = game.map.overlay('camp')
game.on('ready', () => {
  mine.set({ markers: [{ at: [10, 20, 30], label: 'Camp' }, { at: [40, 50] }] })
})
