#!/usr/bin/env node
/* just a... GRAPHICartist — one banner, the same bytes everywhere.
 *
 *   node tools/check-brand.mjs
 *
 * Jan asked for *one* piece of artwork on both the launcher row and the
 * welcome popup, so the Startup Assistant's header is not ours to redraw: it
 * is a copy of `apps/draw/banner.png` on main of `just-a-collection-of-apps`,
 * which is also what the website hero and the User Guide cover use.
 *
 * That copy has already drifted once. The blue artwork was correct when it was
 * taken; Jan recoloured the banner amber on 2026-12-02 and ours stayed blue,
 * which nobody could see from a diff, because a PNG in a `git status` is one
 * line either way and the Assistant is a dialog you have to open. So the bytes
 * are pinned here instead of remembered. It happened again on 2026-12-03 when
 * he asked for yellow — and this time the digest caught it. The name check next door guards the
 * spelling; this guards the picture the spelling is drawn in.
 *
 * Updating the artwork means replacing the file *and* the digest below, in one
 * commit, with the upstream commit that the new bytes came from — the digest
 * is not a lock on the current file, it is the record of which upstream
 * revision we are a copy of.
 */
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');

/** The gold banner, byte-identical to `apps/draw/banner.png` at `4fa2771` in
 *  `just-a-collection-of-apps`, and to `assets/banner-draw.png` as the live
 *  site serves it. */
const BANNER = {
  path: 'assets/brand/banner.png',
  md5: '86e87afb7cabf8202d85dbaa33a8c20f',
  width: 1200,
  height: 320,
  source: 'just-a-collection-of-apps apps/draw/banner.png @ 4fa2771 (gold)',
};

/** Superseded artwork, named so the failure says *which* old one came back
 *  rather than only that the digest is wrong. */
const SUPERSEDED = new Map([
  ['9fa763911aef0bc530672011e6176416', 'the blue banner from before Jan recoloured it on 2026-12-02'],
  ['2df8a2b1443f3f30db9cb64a17d7cc0b', 'the amber banner from before Jan asked for yellow on 2026-12-03'],
]);

const file = resolve(ROOT, BANNER.path);
const bytes = readFileSync(file);
const md5 = createHash('md5').update(bytes).digest('hex');

const problems = [];

if (md5 !== BANNER.md5) {
  const known = SUPERSEDED.get(md5);
  problems.push(
    `${BANNER.path} is md5 ${md5}, wanted ${BANNER.md5}` +
      (known ? ` — this is ${known}.` : '.') +
      `\n    The banner is a copy of ${BANNER.source}; the launcher, the website\n` +
      '    hero and the User Guide cover all use those bytes, and the Startup\n' +
      '    Assistant has to match them. If the artwork changed upstream, copy the\n' +
      '    new file in and update BANNER in this script in the same commit.',
  );
}

/* The dialog is a fixed width and scales the artwork to it, so the header
 * letterboxes on anything but 1200 × 320 (app/src/StartScreen.cpp). Read from
 * the IHDR rather than trusted from the digest, so a replacement of the right
 * shape and the wrong size says so in those terms. */
if (bytes.length < 24 || bytes.toString('latin1', 12, 16) !== 'IHDR') {
  problems.push(`${BANNER.path} is not a PNG.`);
} else {
  const width = bytes.readUInt32BE(16);
  const height = bytes.readUInt32BE(20);
  if (width !== BANNER.width || height !== BANNER.height)
    problems.push(
      `${BANNER.path} is ${width} × ${height}, wanted ${BANNER.width} × ${BANNER.height}.\n` +
        "    The Assistant's header scales the artwork to the dialog width, so a\n" +
        '    different aspect ratio letterboxes rather than fails.',
    );
}

if (problems.length) {
  console.error(`check-brand: ${problems.length} problem(s)\n`);
  for (const p of problems) console.error(`  ${p}\n`);
  process.exit(1);
}

console.log(`check-brand: OK — ${BANNER.path} is ${BANNER.source}, ${BANNER.width} × ${BANNER.height}, md5 ${md5}`);
