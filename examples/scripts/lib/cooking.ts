// Recipe layer over a supplied inventory snapshot. No game calls.
import {
  effects,
  extract,
  failure,
  fairy,
  type Material,
  materials,
  mixed,
  recovery,
  single,
} from './cooking-data.js'
import { batch, check, type Ingredient, type Snapshot, type Unit } from './inventory.ts'

export interface Base {
  hearts: number | null
  fullHeal: boolean
  bonusHearts: number
  repairedHearts: number
  effect: string | null
  cancelled: boolean
  level: number | null
  durationSeconds: number | null
}

export interface Preview {
  status: 'ok' | 'invalid' | 'unavailable' | 'unknown' | 'shortage' | 'failure' | 'random'
  ingredients: Ingredient[] | undefined
  actor?: string
  dish?: string
  base?: Base
  critical?: 'guaranteed' | 'possible'
  timingEstimate?: boolean
  levelEstimate?: boolean
}

const known = (name: string): boolean => typeof name === 'string' && Object.hasOwn(materials, name)
const material = (name: string): Material => materials[name] as Material
const effectOf = (name: string) => effects[name] as (typeof effects)[string]

// Slots require distinct material types. Backtrack for overlapping alternatives (e.g. fruitcake). A repeated unit
// contributes stats, never a new type.
function fits(slots: string[][], names: string[], i = 0, used = 0): boolean {
  const slot = slots[i]
  if (!slot) {
    return true
  }
  if (slots.length > names.length) {
    return false
  }
  return names.some(
    (name, j) =>
      !(used & (1 << j)) &&
      slot.some(k => k === name || material(name).tags.includes(k)) &&
      fits(slots, names, i + 1, used | (1 << j))
  )
}

/** what the ingredients add up to: hearts, the one effect they agree on, its level and time */
function sum(ingredients: Ingredient[], bonus: number, effect: string | null, cancelled: boolean) {
  let hp = 0
  let power = 0
  let seconds = 0
  for (const { name, count } of ingredients) {
    const m = material(name)
    hp += m.hp * count
    seconds += m.time + 30 * count
    if (m.effect !== 'None') {
      power += m.power * count
    }
  }
  const fullHeal = effect === 'LifeMaxUp'
  const hearts = Math.max(0, Math.min(effectOf('LifeRecover')[2], hp * recovery + bonus)) / 4
  const repaired = effect === 'LifeRepair' ? Math.min(effectOf('LifeRepair')[2], power) / 4 : 0
  const base: Base = {
    hearts: fullHeal ? null : hearts,
    fullHeal,
    bonusHearts: fullHeal ? Math.min(effectOf('LifeMaxUp')[2], power) / 4 : 0,
    repairedHearts: repaired,
    effect,
    cancelled,
    level: null,
    durationSeconds: null,
  }
  const timed = effect !== null && effectOf(effect)[3] > 0
  if (timed) {
    const [rate, min, max, start] = effectOf(effect)
    base.level = Math.max(min, Math.min(max, Math.floor(power * rate)))
    base.durationSeconds = Math.min(1800, start + seconds)
  }
  return { base, timed }
}

export function preview(
  request: readonly (Unit | null | undefined)[],
  snapshot?: Snapshot
): Preview {
  const raw = batch(request, known)
  const { items, status } = snapshot === undefined ? raw : check(raw, snapshot)
  const plan: Preview = { ingredients: items, status }
  if (status !== 'ok' || !items) {
    return plan
  }
  const names = items.map(x => x.name)
  const rule = (names.length === 1 ? single : mixed).find(r => fits(r[3], names))
  if (!rule) {
    return { ...plan, status: 'unknown' }
  }
  const [actor, dish, bonus] = rule
  const result: Preview = { ...plan, actor, dish }
  if (actor === failure || actor === 'Item_Cook_O_02') {
    return { ...result, status: 'failure' }
  }
  if (names.includes(extract)) {
    return { ...result, status: 'random' }
  }
  if (actor === fairy || actor === 'Item_Cook_C_17' || names.some(n => material(n).extra)) {
    return { ...result, status: 'unknown' }
  }
  const active = new Set(names.map(n => material(n).effect).filter(e => e !== 'None'))
  const [effect = null] = active.size === 1 ? active : []
  if (effect && !effects[effect]) {
    return { ...result, status: 'unknown' }
  }
  const { base, timed } = sum(items, bonus, effect, active.size > 1)
  const critical = names.some(n => material(n).critical >= 100) ? 'guaranteed' : 'possible'
  return { ...result, base, critical, timingEstimate: timed, levelEstimate: timed }
}
