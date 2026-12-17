#!/usr/bin/env node
/**
 * Packs the integration-test game into the dev distribution repository and
 * repoints the catalog entry at the new build.
 *
 *   npm run pack-game
 *
 * NOTE: `npm run vectors` wipes this repo (fixtures regeneration); run
 * pack-game afterwards to restore the real build.
 */
import { readFileSync, writeFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

import { packBuild } from '../packages/cas-core/src/repo.js';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const REPO = join(ROOT, 'packages', 'cas-core-rs', 'tests', 'fixtures', 'repo');
const SRC = join(ROOT, 'games', 'star-echo', 'client');
const CATALOG = join(ROOT, 'server', 'catalog.json');
const KEY = join(ROOT, '.keys', 'private.pem');

async function main() {
  if (!existsSync(SRC)) throw new Error(`game source not found: ${SRC}`);
  if (!existsSync(KEY)) throw new Error('signing keys missing: run `npm run vectors` first');
  if (!existsSync(REPO)) throw new Error('repo missing: run `npm run vectors` first');

  const buildId = process.argv[2] ?? 'v1.0.0-b2';
  const { manifest, stats, manifestSha } = await packBuild({
    dir: SRC,
    repoDir: REPO,
    appId: '1001',
    buildId,
    version: '1.0.0',
    platform: 'windows-x86_64',
    privateKeyPem: readFileSync(KEY, 'utf8'),
    entrypoint: 'bin/game.exe',
    onProgress({ file, index, total }) {
      console.log(`  packed ${file} (${index}/${total})`);
    },
  });

  // Keep the catalog honest: point 1001 at the new build and reset the size.
  if (existsSync(CATALOG)) {
    const catalog = JSON.parse(readFileSync(CATALOG, 'utf8'));
    const entry = catalog.games.find((g) => g.appId === '1001');
    if (entry) {
      entry.buildId = buildId;
      entry.fullSizeBytes = manifest.totalSize;
      entry.deltaBytes = 0;
    }
    catalog.generatedAt = new Date().toISOString();
    writeFileSync(CATALOG, JSON.stringify(catalog, null, 2));
  }

  console.log('');
  console.log(`packed    : ${stats.files} files, ${stats.chunks} chunks`);
  console.log(`build     : ${buildId} (manifest ${manifestSha.slice(0, 16)}…, signed)`);
  console.log(`size      : ${(manifest.totalSize / 1024).toFixed(1)} KB total, wire ${(stats.wireSize / 1024).toFixed(1)} KB`);
  console.log(`repo      : ${REPO}`);
  console.log(`catalog   : ${CATALOG} (1001 -> ${buildId})`);
  console.log(`launch    : 开始游戏 in the desktop client runs bin/game.exe`);
}

main().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
