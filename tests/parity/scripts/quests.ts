// The journal's marker as a script moves it: what it sees, whether game.quest.track took it, and what is tracked then.
// runtime_test.m has the marker; the types are the public ones (types/game.d.ts), a wrong argument's refused by tsc.
const said: { asked: string; took: number; now: string }[] = []

const trackedNow = (): string => game.quest.tracked()?.id ?? 'none'

function track(id: string, expected: string): void {
  const took: number = game.quest.track(id, expected)
  said.push({ asked: `${id} for ${expected}`, took, now: trackedNow() })
}

const early = ((): string => {
  try {
    game.quest.track('MinusYiga', 'none')
    return ''
  } catch (error) {
    return (error as Error).message
  }
})()

game.on('ready', () => {
  track('MinusYiga', trackedNow()) // from none
  track('HotSpringEgg', trackedNow()) // from another
  track('MinusYiga', 'none') // out of date
  track('Nobody', trackedNow()) // no such quest
  const cleared = game.quest.clear(trackedNow())
  // @ts-expect-error both are asked for: the marker the caller saw is never guessed
  const without: number = game.quest.track('MinusYiga')
  game.emit('test_quests', { said, cleared, without, now: trackedNow(), early })
})
