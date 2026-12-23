// What is made from the repository's TypeScript (npm run build):
//   src/scripts/prelude.inc        the scripts' prelude as C strings, its types taken out by the Sucrase the runtime embeds
//                                  (kept in git: make needs no node)
//   build/scripts/                 the example scripts as plain JavaScript, for who wants no TypeScript in the game's folder
// node tools/build.ts [--check]    --check: only whether prelude.inc is current
import { cpSync, globSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { runInNewContext } from 'node:vm'

interface Sucrase {
  transform(
    code: string,
    options: {
      transforms: string[]
      disableESTransforms: boolean
      preserveDynamicImport?: boolean
      filePath: string
    }
  ): { code: string }
}

const root = path.resolve(import.meta.dirname, '..')
const from = (file: string) => readFileSync(path.join(root, file), 'utf8')
const bundle = from('third_party/sucrase/sucrase.min.js')
/** the runtime's own compiler (typescript.m embeds the same file) */
export const sucrase = runInNewContext(`${bundle};Sucrase`) as Sucrase

/** TypeScript as JavaScript, its imports kept, every line where it was */
const plain = (file: string) =>
  sucrase.transform(from(file), {
    transforms: ['typescript'],
    disableESTransforms: true,
    filePath: file,
  }).code

/** the prelude as the runtime evaluates it */
export const prelude = (): string => plain('src/scripts/prelude.ts').trim()

/** a line as a C string: JSON's escapes are C's, but for ?? (a trigraph's start) */
const quoted = (line: string) =>
  `    ${JSON.stringify(`${line}\n`).replaceAll('??', String.raw`?\?`)}`

const INC = 'src/scripts/prelude.inc'
const inc = (): string => {
  const lines = prelude()
    .split('\n')
    .map(line => line.trimEnd())
    .filter(line => line !== '' && !line.trimStart().startsWith('//'))
  return [
    '/* Made by tools/build.ts from prelude.ts (npm run build): the scripts’ prelude. Not edited by hand. */',
    ...lines.map(quoted),
    '',
  ].join('\n')
}

/** the example scripts as plain JavaScript, into the folder out (made anew) */
export function examples(out: string): number {
  rmSync(out, { recursive: true, force: true })
  const files = globSync('examples/scripts/{*,lib/*}.ts', { cwd: root })
  for (const file of files.filter(f => !f.endsWith('.d.ts'))) {
    const to = path.join(out, path.relative('examples/scripts', file)).replace(/\.ts$/, '.js')
    mkdirSync(path.dirname(to), { recursive: true })
    writeFileSync(to, plain(file).replaceAll(/(from\s+['"]\.[^'"]*)\.ts(['"])/g, '$1.js$2'))
  }
  for (const data of globSync('examples/scripts/lib/*-data.js', { cwd: root })) {
    cpSync(path.join(root, data), path.join(out, 'lib', path.basename(data)))
  }
  return files.length
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const current = inc()
  if (process.argv.includes('--check')) {
    if (from(INC) !== current) {
      console.error(`${INC} is not current: npm run build`)
      process.exit(1)
    }
  } else {
    writeFileSync(path.join(root, INC), current)
    console.log(INC)
    console.log(`${examples(path.join(root, 'build/scripts'))} example files -> build/scripts`)
  }
}
