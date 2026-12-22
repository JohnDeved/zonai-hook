// inventory-data.js is made from the installed game (tools/gen/cooking.py) and not kept in git: its shape.
export interface PouchMeta {
  label: string
  uses: string[]
  fuseTags: string[]
  fuseDamage: number | null
}
export const pouch: Record<string, PouchMeta>
