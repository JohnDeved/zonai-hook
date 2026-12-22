// Optional command adapter. The library itself registers no handlers.
import { preview } from './lib/cooking.ts'
import { inventory } from './lib/inventory.ts'

const log = (x: unknown) => console.log(`cooking ${JSON.stringify(x)}`)
game.on('command', line => {
  const [command, op, ...args] = line.trim().split(/\s+/)
  if (command !== 'cooking') {
    return
  }
  if (op !== 'preview') {
    log({ commands: ['preview'] })
    return
  }
  const request = args.map(token => {
    const [, name, count] = /^([A-Za-z0-9_]+)(?:\*([1-5]))?$/.exec(token) ?? []
    return name === undefined ? null : { name, count: Number(count || 1) }
  })
  log(preview(request, inventory()))
})
