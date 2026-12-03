#!/usr/bin/env node
/* just a... GRAPHICartist — one banner, the same bytes everywhere.
 *
 *   node tools/check-brand.mjs               pinned bytes + the installed copy
 *   node tools/check-brand.mjs --upstream     ...and the published site hero
 *
 * Jan asked for *one* piece of artwork on both the launcher row and the
 * welcome popup, so the Startup Assistant's header is not ours to redraw: it
 * is a copy of `apps/draw/banner.png` on main of `just-a-collection-of-apps`,
 * which is also what the website hero and the User Guide cover use.
 *
 * That copy has drifted three times: blue when Jan recoloured amber on
 * 2026-12-02, amber when he asked for yellow on 2026-12-03, gold when he
 * recoloured orange sixteen minutes later the same morning. The pinned digest
 * below caught the second one and reported OK through the first and the third,
 * and that is not a bug in the digest — a literal is the record of *which
 * revision we took a copy of*, and it cannot notice that the thing it was
 * copied from moved. Both questions get asked here now: the digest answers
 * "has anyone edited our file", the upstream comparison answers "is this still
 * what the rest of the suite is drawing".
 *
 * Updating the artwork means replacing the file *and* the digest below, in one
 * commit, with the upstream commit that the new bytes came from, and moving the
 * digest it replaces into SUPERSEDED with the date. The name check next door
 * guards the spelling; this guards the picture the spelling is drawn in.
 */
import { readFileSync, existsSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const md5of = (bytes) => createHash('md5').update(bytes).digest('hex');

/** The orange banner, byte-identical to `apps/draw/banner.png` at `9e20670` in
 *  `just-a-collection-of-apps`, and to `assets/banner-draw.png` as the live
 *  site serves it. */
const BANNER = {
  path: 'assets/brand/banner.png',
  md5: '5203045bfab90d0b3804d19c7e8fab3c',
  width: 1200,
  height: 320,
  source: 'just-a-collection-of-apps apps/draw/banner.png @ 9e20670 (orange)',
};

/** Where to ask what upstream looks like *now*, rather than what it looked like
 *  when somebody wrote a digest down.
 *
 *  `installed` is the suite's own copy of the same artwork, which its
 *  install.sh writes next to the launcher row that reads it. It costs nothing
 *  and needs no network, which is why the ordinary run uses it. It is only as
 *  fresh as the last suite install, so it can lag a recolour — but it cannot be
 *  wrong about *us*: if it disagrees with our file then the launcher is drawing
 *  two pictures, and that is the failure itself rather than a false alarm.
 *
 *  `url` is the published hero, authoritative and always current, behind
 *  --upstream so that an ordinary build on a machine with no network and no
 *  suite installed is not a build that fails. */
const UPSTREAM = {
  installed: 'draw/banner.png',
  url: 'https://janszafranski.github.io/just-a-collection-of-apps/assets/banner-draw.png',
};

/** Superseded artwork, named so the failure says *which* old one came back
 *  rather than only that the digest is wrong. */
const SUPERSEDED = new Map([
  ['9fa763911aef0bc530672011e6176416', 'the blue banner from before Jan recoloured it on 2026-12-02'],
  ['2df8a2b1443f3f30db9cb64a17d7cc0b', 'the amber banner from before Jan asked for yellow on 2026-12-03'],
  ['86e87afb7cabf8202d85dbaa33a8c20f', 'the gold banner from before Jan recoloured it orange on 2026-12-03'],
]);

const file = resolve(ROOT, BANNER.path);
const bytes = readFileSync(file);
const md5 = md5of(bytes);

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

/* The second question. Not "are these the bytes we wrote down" but "are these
 * the bytes the rest of the suite is drawing today". */
const asked = [];
const unavailable = [];

const xdgData =
  process.env.XDG_DATA_HOME || (process.env.HOME ? resolve(process.env.HOME, '.local/share') : null);
const installed = xdgData ? resolve(xdgData, UPSTREAM.installed) : null;
if (installed && existsSync(installed)) {
  asked.push({ what: `the installed suite copy ${installed}`, md5: md5of(readFileSync(installed)) });
} else if (installed) {
  unavailable.push(`${installed} is not there — the suite is not installed on this machine`);
} else {
  unavailable.push('neither XDG_DATA_HOME nor HOME is set, so the installed copy cannot be found');
}

if (process.argv.includes('--upstream')) {
  try {
    const res = await fetch(UPSTREAM.url);
    if (!res.ok) throw new Error(`HTTP ${res.status} ${res.statusText}`);
    asked.push({
      what: `the published hero ${UPSTREAM.url}`,
      md5: md5of(Buffer.from(await res.arrayBuffer())),
    });
  } catch (err) {
    /* --upstream is opt-in, so somebody asked this question deliberately and is
     * waiting on the answer. Reporting OK because the fetch fell over is the
     * silence this mode exists to remove. */
    problems.push(
      `--upstream could not read ${UPSTREAM.url}: ${err.message}\n` +
        '    The check did not run, so nothing here says whether the artwork moved.\n' +
        '    Re-run with network, or drop --upstream to check the pinned bytes and\n' +
        '    the installed suite copy only.',
    );
  }
}

for (const source of asked) {
  if (source.md5 === md5) continue;
  problems.push(
    `${BANNER.path} is md5 ${md5}, but ${source.what}\n` +
      `    is md5 ${source.md5} — upstream has moved and our copy has not.\n` +
      '    This is the failure a pinned digest cannot see: BANNER above may well\n' +
      '    match, because it records a revision rather than checking the current\n' +
      '    one. Copy the new artwork in, update BANNER.md5 and BANNER.source, and\n' +
      '    move the digest it replaces into SUPERSEDED with the date, in one\n' +
      '    commit. Then rebuild — the header is compiled into the binary, so a\n' +
      '    file swap on its own does not change what Jan opens.',
  );
}

if (problems.length) {
  console.error(`check-brand: ${problems.length} problem(s)\n`);
  for (const p of problems) console.error(`  ${p}\n`);
  process.exit(1);
}

const pinned = `${BANNER.path} is ${BANNER.source}, ${BANNER.width} × ${BANNER.height}, md5 ${md5}`;
if (asked.length) {
  console.log(`check-brand: OK — ${pinned}; same bytes as ${asked.map((s) => s.what).join(' and ')}`);
} else {
  /* On stderr, because every caller sends this script's stdout to /dev/null,
   * and a skipped check nobody is told about is the same thing as one that was
   * never written. */
  console.error(
    `check-brand: upstream not checked — ${unavailable.join('; ')}.\n` +
      '    The pinned bytes are OK, but that only says which revision we copied,\n' +
      '    not whether upstream still looks like it. Run with --upstream to ask\n' +
      `    ${UPSTREAM.url}.`,
  );
  console.log(`check-brand: pinned bytes OK, upstream not checked — ${pinned}`);
}
