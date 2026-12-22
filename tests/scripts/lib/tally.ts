// A module the check's scripts import: lib/ holds no scripts, so this runs only when imported (once per script).
export class Tally<T> {
  private readonly items = new Set<T>()

  add(item: T): void {
    this.items.add(item)
  }

  get size(): number {
    return this.items.size
  }
}

export function label(name: string): string {
  return `${name} ok`
}
