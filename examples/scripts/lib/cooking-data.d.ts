// cooking-data.js is made from the installed game (tools/gen/cooking.py) and not kept in git: its shape.
export interface Material {
  label: string
  tags: string[]
  hp: number
  effect: string
  power: number
  extra: number
  time: number
  critical: number
}
/** the dish, its name, its extra quarter hearts, and for each slot the materials or tags that fit it */
export type Recipe = [actor: string, dish: string, bonus: number, slots: string[][]]
export const materials: Record<string, Material>
export const single: Recipe[]
export const mixed: Recipe[]
/** level a power unit, least and highest level, seconds at the start */
export const effects: Record<string, [rate: number, min: number, max: number, start: number]>
export const recovery: number
export const extract: string
export const failure: string
export const fairy: string
