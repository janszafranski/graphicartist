#!/usr/bin/env node
// just a... GRAPHICSartist — the undo census has to cover every mutator.
//
// docs/FEATURE-PARITY.md §K's first box is "undo/redo across **every**
// operation". `EngineTest::everyOperationIsEitherUndoableOrSaysWhyNot` proves
// that for each operation in its table; this proves the table is the whole
// list.
//
// Every public, non-const member function of Editor either appears in the
// census or is named below with a reason. A panel added next month that needs
// a new Editor method therefore cannot leak undo coverage by omission: the
// build stops until the census has an opinion about it.
//
//   node tools/check-undo-coverage.mjs

import { readFileSync } from 'node:fs'
import { dirname, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..')
const header = resolve(root, 'app/src/doc/Editor.h')
const suite = resolve(root, 'app/tests/tst_engine.cpp')

/** Not operations on the document, so the census has nothing to say about
 *  them. Each one needs a reason, not just a name. */
const exempt = {
  Editor: 'the constructor',
  reset: 'replaces the whole document — New and Open, which clear the history by design',
  touch: 'the dirty flag itself; the census is what checks its callers',
  markSaved: 'clears the dirty flag after a save',
  setPath: 'the path the document came from, not the document',
  setUndoLimit: 'how much history to keep — a property of the stack, not of the document',
  undoStack: 'hands out the stack the census measures',
  changed: 'a signal',
  selectionChanged: 'a signal',
}

const strip = (s) => s.replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/[^\n]*/g, '')

function publicMutators() {
  const text = strip(readFileSync(header, 'utf8'))
  // Only the public interface: everything from the class's own `private:` on is
  // the Editor's own business and is reached through the methods above it. The
  // class's own `private:` sits at column 0, unlike the one inside the nested
  // EditRun, which is indented.
  const body = text.split(/^private:/m)[0]
  // Declarations wrap across lines; fold them so one signature is one line.
  const folded = body.replace(/\n\s+/g, ' ')
  const classBrace = folded.indexOf('{', folded.indexOf('class Editor'))
  const out = new Set()
  // A regex cannot find the end of a parameter list on its own: a parameter can
  // be a `std::function<void(Doc::Node &)>`, whose own brackets would end the
  // match early. So find the name and scan the parens balanced. Brace depth is
  // tracked alongside, because only declarations directly inside `class Editor`
  // are the Editor's interface — the nested State, Contour, Placement and
  // EditRun are not.
  const opening = /(^|[\s;{}:*&>])([a-zA-Z_]\w*)\s*\(/g
  let depth = 0
  let scanned = 0
  const depthAt = (upto) => {
    for (; scanned < upto; ++scanned) {
      if (folded[scanned] === '{') depth++
      else if (folded[scanned] === '}') depth--
    }
    return depth
  }
  for (const m of folded.matchAll(opening)) {
    const name = m[2]
    if (['if', 'for', 'while', 'return', 'switch', 'sizeof'].includes(name)) continue
    const nameAt = m.index + m[0].length - name.length - 1
    if (nameAt < classBrace) continue
    if (depthAt(nameAt) !== 1) continue
    let i = m.index + m[0].length
    for (let d = 1; d > 0 && i < folded.length; ++i) {
      if (folded[i] === '(') d++
      else if (folded[i] === ')') d--
    }
    // A declaration ends in `;`; a method defined inline in the header — the
    // one-line accessors — ends in `{`. Anything else is a call, not a
    // declaration, and is not ours.
    const close = /^\s*(const\s*)?(noexcept\s*)?([;{])/.exec(folded.slice(i, i + 40))
    if (!close) continue
    if (close[1]) continue // const: an accessor cannot mutate anything
    const lead = folded.slice(0, nameAt).split(/[;{}]/).pop().replace(/^[\s\S]*\bpublic\s*:/, '')
    if (/\b(enum|struct|class|typedef|using|friend|static_cast)\b/.test(lead)) continue
    out.add(name)
  }
  return out
}

function censusRows() {
  const text = readFileSync(suite, 'utf8')
  const start = text.indexOf('void EngineTest::everyOperationIsEitherUndoableOrSaysWhyNot()')
  if (start < 0) {
    console.error('check-undo-coverage: the census test is gone from app/tests/tst_engine.cpp')
    process.exit(1)
  }
  const block = text.slice(start)
  const rows = new Map()
  for (const m of block.matchAll(/\{"(\w+)",\s*(Undoable|DirtyOnly|Neither)\b/g))
    rows.set(m[1], m[2])
  return rows
}

const mutators = publicMutators()
const rows = censusRows()
const problems = []

for (const name of [...mutators].sort()) {
  if (rows.has(name) || name in exempt) continue
  problems.push(`Editor::${name}() mutates the document and is not in the undo census`)
}
for (const name of [...rows.keys()].sort()) {
  if (mutators.has(name)) continue
  problems.push(`the census has a row for Editor::${name}(), which no longer exists`)
}
for (const name of Object.keys(exempt)) {
  if (!mutators.has(name))
    problems.push(`check-undo-coverage exempts Editor::${name}(), which no longer exists`)
}

if (problems.length) {
  for (const p of problems) console.error(`check-undo-coverage: ${p}`)
  console.error(
    '\nAdd a row to the table in EngineTest::everyOperationIsEitherUndoableOrSaysWhyNot,'
  )
  console.error('or name the method in tools/check-undo-coverage.mjs with a reason.')
  process.exit(1)
}

const counted = { Undoable: 0, DirtyOnly: 0, Neither: 0 }
for (const verdict of rows.values()) counted[verdict]++
console.log(
  `undo census: ${rows.size}/${mutators.size - Object.keys(exempt).length} mutators covered ` +
    `(${counted.Undoable} undoable, ${counted.DirtyOnly} dirty-only, ${counted.Neither} neither), ` +
    `${Object.keys(exempt).length} exempt: OK`
)
