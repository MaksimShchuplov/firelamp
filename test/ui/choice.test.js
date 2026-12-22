'use strict';
// Effect and theme taps highlight at once and settle on the lamp's answer.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { boot, offline } = require('../ui_helpers.js');

const act = (ui, id) => ui.el(id).classList.contains('act');
const fxRow = ui => [0, 1, 2, 3, 4].map(i => act(ui, 'fx' + i));
const thRow = ui => [0, 1, 2, 3].map(i => act(ui, 'tb' + i));
const nofire = ui => ui.ctx.document.body.classList.contains('nofire');

test('an effect tap highlights and hides the flame sliders before the lamp answers', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
  assert.equal(nofire(ui), true);
  await ui.respond(ui.last('/setfx'), ui.state({ fx: 2 }));
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
  assert.equal(nofire(ui), true);
});

test('a theme tap highlights before the lamp answers', async () => {
  const ui = await boot();
  ui.el('tb3').click();
  assert.deepEqual(thRow(ui), [false, false, false, true]);
  await ui.respond(ui.last('/settheme'), ui.state({ th: 3 }));
  assert.deepEqual(thRow(ui), [false, false, false, true]);
});

test('a failed effect tap goes back to the confirmed effect', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  await ui.fail(ui.last('/setfx'));
  assert.deepEqual(fxRow(ui), [true, false, false, false, false]);
  assert.equal(nofire(ui), false);
});

test('a refused effect tap (HTTP 403) goes back too', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  await ui.respond(ui.last('/setfx'), 'forbidden', 403);
  assert.deepEqual(fxRow(ui), [true, false, false, false, false]);
});

test('a failed theme tap goes back to the confirmed theme', async () => {
  const ui = await boot();
  ui.el('tb2').click();
  await ui.fail(ui.last('/settheme'));
  assert.deepEqual(thRow(ui), [true, false, false, false]);
});

test('a failed tap does not touch the offline banner', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  await ui.fail(ui.last('/setfx'));
  assert.equal(offline(ui), false);
});

test('a poll answering while a tap is unanswered leaves the choice alone', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  const early = ui.last('/setfx');
  await ui.advance(5000);
  await ui.respond(ui.last('/state'), ui.state({ fx: 0 }));
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
  await ui.respond(early, ui.state({ fx: 2 }));
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
});

test('a failure after a poll goes back to what the poll confirmed, not to the screen before the tap', async () => {
  const ui = await boot();
  await ui.advance(5000);
  await ui.respond(ui.last('/state'), ui.state({ fx: 1 }));
  ui.el('fx3').click();
  await ui.fail(ui.last('/setfx'));
  assert.deepEqual(fxRow(ui), [false, true, false, false, false]);
});

test('two quick effect taps, answers in order: the second stays', async () => {
  const ui = await boot();
  ui.el('fx1').click();
  const a = ui.last('/setfx');
  ui.el('fx2').click();
  const b = ui.last('/setfx');
  await ui.respond(a, ui.state({ fx: 1 }));
  assert.deepEqual(fxRow(ui), [false, false, true, false, false], 'the late answer to A must not flash A');
  await ui.respond(b, ui.state({ fx: 2 }));
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
});

test('two quick effect taps, answers reversed: the second stays', async () => {
  const ui = await boot();
  ui.el('fx1').click();
  const a = ui.last('/setfx');
  ui.el('fx2').click();
  const b = ui.last('/setfx');
  await ui.respond(b, ui.state({ fx: 2 }));
  await ui.respond(a, ui.state({ fx: 1 }));
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
});

test('quick taps: a late failure of the first does not undo the second', async () => {
  const ui = await boot();
  ui.el('fx1').click();
  const a = ui.last('/setfx');
  ui.el('fx2').click();
  const b = ui.last('/setfx');
  await ui.respond(b, ui.state({ fx: 2 }));
  await ui.fail(a);
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
});

test('quick taps: the second fails after the first succeeded, back to the first', async () => {
  const ui = await boot();
  ui.el('fx1').click();
  const a = ui.last('/setfx');
  ui.el('fx2').click();
  const b = ui.last('/setfx');
  await ui.respond(a, ui.state({ fx: 1 }));
  await ui.fail(b);
  assert.deepEqual(fxRow(ui), [false, true, false, false, false]);
});

test('quick theme taps: a late answer to the first does not flash it', async () => {
  const ui = await boot();
  ui.el('tb1').click();
  const a = ui.last('/settheme');
  ui.el('tb2').click();
  const b = ui.last('/settheme');
  await ui.respond(a, ui.state({ th: 1 }));
  assert.deepEqual(thRow(ui), [false, false, true, false]);
  await ui.respond(b, ui.state({ th: 2 }));
  assert.deepEqual(thRow(ui), [false, false, true, false]);
});

test('quick theme taps: a late failure of the first does not undo the second', async () => {
  const ui = await boot();
  ui.el('tb1').click();
  const a = ui.last('/settheme');
  ui.el('tb2').click();
  await ui.respond(ui.last('/settheme'), ui.state({ th: 2 }));
  await ui.fail(a);
  assert.deepEqual(thRow(ui), [false, false, true, false]);
});

test('an effect answer for an older tap does not repaint the effect after a newer theme-only change', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  const a = ui.last('/setfx');
  ui.el('tb1').click();
  await ui.respond(ui.last('/settheme'), ui.state({ fx: 2, th: 1 }));
  await ui.respond(a, ui.state({ fx: 2, th: 0 }));
  assert.deepEqual(thRow(ui), [false, true, false, false], 'the theme tap is newer than the effect answer');
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
});

test('a refused effect tap whose body is valid JSON still goes back', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  await ui.respond(ui.last('/setfx'), { error: 'invalid' }, 400);
  assert.deepEqual(fxRow(ui), [true, false, false, false, false]);
});

test('quick taps: a late failure of the first, while the second is unanswered, leaves the second', async () => {
  const ui = await boot();
  ui.el('fx1').click();
  const a = ui.last('/setfx');
  ui.el('fx2').click();
  await ui.fail(a);
  assert.deepEqual(fxRow(ui), [false, false, true, false, false]);
});

test('quick theme taps: a late failure of the first, while the second is unanswered, leaves the second', async () => {
  const ui = await boot();
  ui.el('tb1').click();
  const a = ui.last('/settheme');
  ui.el('tb2').click();
  await ui.fail(a);
  assert.deepEqual(thRow(ui), [false, false, true, false]);
});

test('a tap the lamp never answers gives up, goes back and lets polls through again', async () => {
  const ui = await boot();
  ui.el('fx2').click();
  await ui.advance(10000);
  assert.deepEqual(fxRow(ui), [true, false, false, false, false]);
  await ui.advance(5000);
  await ui.respond(ui.last('/state'), ui.state({ fx: 3 }));
  assert.deepEqual(fxRow(ui), [false, false, false, true, false]);
});
