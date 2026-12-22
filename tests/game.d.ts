// What the example modules under test take from the game: the tests hand them a stand-in instead.
import type { InventoryApi } from '../examples/scripts/lib/inventory.ts'

declare global {
  const game: InventoryApi
}
