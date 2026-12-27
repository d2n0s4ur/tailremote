import test from 'node:test';
import assert from 'node:assert/strict';
import { connectTarget, hasMode, resolutionChoices } from '../web/display-mode.js';

function viewer(width, height, dpr) {
  globalThis.window = { devicePixelRatio: dpr };
  globalThis.screen = { width, height };
}
const win = { id: 'a', pixelWidth: 1920, pixelHeight: 1080, width: 1920, height: 1080 };
const modes = (...sizes) => sizes.map(([width, height]) => ({ width, height }));
const size = (t) => t && [t.width, t.height, t.exact];

test('the default leaves a physical display alone', () => {
  viewer(2560, 1440, 1);
  assert.equal(connectTarget('host', 'windows', win, modes([2560, 1440])), null);
  assert.equal(connectTarget(undefined, 'windows', win, modes([2560, 1440])), null);
});

test('match prefers pixels, then points, then the same shape', () => {
  viewer(2560, 1440, 2);
  assert.deepEqual(size(connectTarget('match', 'windows', win, modes([5120, 2880], [2560, 1440]))), [5120, 2880, true]);
  assert.deepEqual(size(connectTarget('match', 'windows', win, modes([2560, 1440], [1920, 1080]))), [2560, 1440, true]);
  assert.deepEqual(size(connectTarget('match', 'windows', win, modes([1920, 1080], [1680, 1050]))), [1920, 1080, false]);
  viewer(1440, 900, 2);
  assert.deepEqual(size(connectTarget('match', 'windows', win, modes([1920, 1080], [1680, 1050], [1280, 800]))), [1680, 1050, false]);
  assert.equal(connectTarget('match', 'windows', win, modes([1920, 1080], [800, 500])), null); // far too small
});

test('a fixed size is used only if the monitor has it', () => {
  viewer(2560, 1440, 1);
  assert.deepEqual(size(connectTarget('1600x900', 'windows', win, modes([1600, 900]))), [1600, 900, true]);
  assert.equal(connectTarget('2560x1440', 'windows', win, modes([1920, 1080])), null);
});

test('macOS modes carry a scale', () => {
  viewer(1512, 982, 2);
  const mac = { width: 1920, height: 1080, pixelWidth: 1920, pixelHeight: 1080 };
  const list = [[1920, 1080, 1], [1920, 1080, 2], [1280, 720, 1]];
  const target = connectTarget('1920x1080', 'macos', mac, list);
  assert.equal(target.hiDPI, true);
  assert.equal(hasMode('macos', mac, target), false);
  assert.equal(connectTarget('1280x720', 'macos', mac, list).hiDPI, false);
});

test('a virtual display takes any size and matches unless one is fixed', () => {
  viewer(2560, 1440, 2);
  const virtual = { ...win, isVirtual: true };
  assert.deepEqual(size(connectTarget('host', 'windows', virtual)), [5120, 2880, true]);
  assert.deepEqual(size(connectTarget('2560x1440', 'windows', virtual)), [2560, 1440, true]);
  const choices = resolutionChoices('windows', virtual, []);
  assert.equal(choices[0], '5120x2880');
  assert.ok(choices.includes('2560x1440'));
  assert.deepEqual(resolutionChoices('windows', win, modes([1280, 720], [1920, 1080])), ['1920x1080', '1280x720']);
});
