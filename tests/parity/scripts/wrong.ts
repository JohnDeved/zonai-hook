// The calls of game.map.overlay that must be refused, each with its reason, and what stays then.
type All = Parameters<MapOverlay['set']>[0]

const overlay = game.map.overlay()
const messageOf = (run: () => unknown): string => {
  try {
    run()
    return ''
  } catch (error) {
    return (error as Error).message
  }
}
const at: Vec3 = [1, 2, 3]
const wrong: unknown[] = [
  { markers: [{ at, layer: 7 }] },
  { markers: [{ at: ['x', 2, 3] }] },
  { routes: [{ points: [[1, 2]] }] },
  {
    routes: [
      {
        points: [
          [1, 2],
          [3, 4],
        ],
        width: 99,
      },
    ],
  },
  { markers: [{ at, label: 'two\nlines' }] },
  { markers: 5 },
  { markers: [{ at, armor: [{ ids: ['Weapon_Sword_001'] }] }] },
]

game.on('ready', () => {
  overlay.set({ markers: [{ at, label: 'Stays' }] })
  const said = wrong.map(all => messageOf(() => overlay.set(all as All)))
  const name = messageOf(() => game.map.overlay('a name that is far too long for an owner'))
  const same = game.map.overlay() === overlay
  game.emit('test_wrong', { said, name, same, state: overlay.state, owner: overlay.owner })
})
