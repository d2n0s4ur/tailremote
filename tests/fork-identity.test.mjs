// Guards against upstream TailRemote identifiers and update sources returning with a merge.
import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const read = (file) => fs.readFileSync(path.join(root, file), 'utf8');
const shipped = execFileSync('git', ['ls-files', 'windows', 'macos', 'linux', 'web', 'shared', 'scripts', '.github'], { cwd: root, encoding: 'utf8' })
  .split('\n')
  .filter((file) => file && fs.existsSync(path.join(root, file)))
  .filter((file) => !/\.(png|ico|icns|jpg|md)$|(^|\/)[Tt]ests\//.test(file));

const RELEASES = 'https://github.com/d2n0s4ur/tailremote/releases/latest';

test('shipped sources never use upstream servers, bundle IDs, or signers', () => {
  const forbidden = /(updates|dl)\.tailremote\.com|https:\/\/tailremote\.com|com\.reddawn\.|Red Dawn Digital|SignPath Foundation|LewisOrton\/tailremote\/releases/;
  const hits = shipped.filter((file) => forbidden.test(read(file)));
  assert.deepEqual(hits, []);
});

test('every platform checks this fork for updates', () => {
  assert.ok(read('windows/host/updater/Updater.h').includes(`L"${RELEASES}/download/latest.json"`));
  assert.ok(read('macos/Sources/TailRemote/Updater.swift').includes(`"${RELEASES}/download/latest.json"`));
  assert.ok(read('linux/src/host/tr_update.h').includes(`"${RELEASES}"`));
  assert.ok(read('web/panels.js').includes(`'${RELEASES}'`));
});

test('nothing installs an update from inside the app', () => {
  const callers = (pattern, except) => shipped.filter((file) => !except.test(file) && pattern.test(read(file)));
  assert.deepEqual(callers(/installAvailable\(|downloadAndApplyUpdate\(/, /^windows\/host\/updater\//), []);
  assert.deepEqual(callers(/tr_update_launch_terminal|tr_update_format_command/, /^linux\/src\/host\/tr_update\.[ch]$/), []);
  assert.deepEqual(callers(/api\/update\/install/, /HostRoutes\.cpp$|HostControllerRoutes\.swift$|tr_host_http\.c$/), []);
  assert.match(read('macos/Sources/TailRemote/Updater.swift'), /installsInApp: Bool = false/);
  assert.doesNotMatch(read('macos/Sources/TailRemote/Updater.swift'), /static let shared = AppUpdater\([^)]/);
});

test('discovery stays compatible with TailRemote hosts', () => {
  for (const file of ['windows/host/HostRoutes.cpp', 'windows/host/Peer.cpp', 'linux/src/host/tr_host_status.c',
    'linux/src/host/tr_host_peers.c', 'macos/Sources/TailRemote/HostControllerRoutes.swift', 'macos/Sources/TailRemote/PeerDiscovery.swift']) {
    assert.match(read(file), /"service"[^\n]*"tailremote"|"tailremote"\) != 0|"tailremote"/, file);
  }
});
