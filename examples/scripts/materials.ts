// The pouch's materials on the command line: inventory list, inventory search <words>.
import { inventory, list, search } from './lib/inventory.ts'

const log = (x: unknown) => console.log(`inventory ${JSON.stringify(x)}`)
game.on('command', line => {
  const [command, op, ...args] = line.trim().split(/\s+/)
  if (command !== 'inventory') {
    return
  }
  if (op !== 'list' && op !== 'search') {
    log({ commands: ['list', 'search'] })
    return
  }
  const snapshot = inventory()
  const all = list(snapshot)
  if (all.status !== 'ok') {
    log(all)
    return
  }
  const found = search(snapshot, op === 'search' ? args.join(' ') : '')
  const items = found.status === 'ok' ? found.matches : []
  log({ matches: items.length })
  items.forEach(log)
})
