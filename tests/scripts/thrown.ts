// The check's throwing TypeScript: its error is noted at its own line (12), the types above it taken out.
type Point = [number, number, number]
interface Far {
  at: Point
}
const far: Far = { at: [0, 0, 0] }
declare const elsewhere: Point
function where(f: Far | { at: typeof elsewhere }): string {
  return f.at.join(',')
}
console.log(where(far))
throw new Error('thrown on line 12')
