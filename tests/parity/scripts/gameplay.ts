// The loader's gameplay functions as scripts have them: another mod's switch, who has the input, the button prompts, marks
// over the picture. runtime_test.m is the loader: it flips the switches, draws the prompts and looks at the marks; the
// command "gameplay <step>" says what to do next.
const flying = game.modSwitch('freecam')

const messageOf = (run: () => unknown): string => {
  try {
    run()
    return ''
  } catch (error) {
    return (error as Error).message
  }
}
const switches = {
  again: messageOf(() => game.modSwitch('freecam')), // (one already asked for: no new place)
  bad: ['', 'a key', 'k'.repeat(40), '../x'].map(key => messageOf(() => game.modSwitch(key))),
  many: Array.from({ length: 16 }, (_, i) => messageOf(() => game.modSwitch(`mod_${i}`))),
}

const drawn: ButtonPrompt[] = []
game.prompts.onDraw(prompt => {
  drawn.push(prompt)
  return prompt.playstation && !prompt.moved
})

const square: [number, number][] = [
  [-10, -10],
  [10, -10],
  [10, 10],
  [-10, 10],
]
const wrong: unknown[] = [
  5,
  [{}],
  [{ at: [1] }],
  [{ at: [Number.NaN, 1] }],
  [{ at: [Infinity, 1] }],
  [
    {
      points: [
        [1, 2],
        [3, 4],
      ],
    },
  ],
  [{ at: [1, 2], size: -1 }],
  Array.from({ length: 257 }, () => ({ at: [0, 0] })),
]

const steps: Record<string, () => unknown> = {
  marks: () => {
    game.marks.set('b', [{ at: [100, -50], size: 20, color: 0x11223380, line: 0x445566ff }], 0.5)
    game.marks.set('a', [{ points: square }, { at: [0, 0] }])
  },
  wrong: () => ({
    said: wrong.map(marks => messageOf(() => game.marks.set('b', marks as PictureMark[]))),
    alpha: messageOf(() => game.marks.set('b', [], 2)),
    full: messageOf(() =>
      game.marks.set(
        'c',
        Array.from({ length: 254 }, () => ({ at: [0, 0] }))
      )
    ),
  }),
  replace: () => game.marks.set('b', [{ at: [7, 8] }]),
  key: () => game.marks.clear('b'),
  empty: () => game.marks.set('a', []),
  clear: () => game.marks.clear(),
  say: () => ({ flying: flying(), active: game.input.active(), drawn, switches }),
  late: () => ({
    modSwitch: messageOf(() => game.modSwitch('late')),
    onDraw: messageOf(() => game.prompts.onDraw(() => true)),
  }),
}

game.on('command', line => {
  const [word, step = ''] = line.split(' ')
  if (word === 'gameplay') {
    game.emit('test_gameplay', { step, said: steps[step]?.() ?? null })
  }
})
