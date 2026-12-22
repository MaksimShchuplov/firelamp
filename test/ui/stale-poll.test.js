'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { boot, FILLED, offline } = require('../ui_helpers.js');

const act = (ui, id) => ui.el(id).classList.contains('act');

// A /state request the lamp answered before the tap can be delivered after the
// tap's own answer; it must not put the old state back.
test('a poll in flight when an effect is tapped cannot undo the tap', async () => {
  const ui = await boot();
  await ui.advance(5000);
  const poll = ui.last('/state');
  ui.el('fx4').click();
  await ui.respond(ui.last('/setfx'), ui.state({ fx: 4 }));
  await ui.respond(poll, ui.state({ fx: 0 }));
  assert.equal(act(ui, 'fx4'), true);
  assert.equal(act(ui, 'fx0'), false);
});

test('a poll in flight when a theme is tapped cannot undo the tap', async () => {
  const ui = await boot();
  await ui.advance(5000);
  const poll = ui.last('/state');
  ui.el('tb2').click();
  await ui.respond(ui.last('/settheme'), ui.state({ th: 2 }));
  await ui.respond(poll, ui.state({ th: 0 }));
  assert.equal(act(ui, 'tb2'), true);
  assert.equal(act(ui, 'tb0'), false);
});

test('a poll in flight when a preset is loaded cannot undo the load', async () => {
  const ui = await boot({ presets: FILLED });
  await ui.advance(5000);
  const poll = ui.last('/state');
  ui.el('pr0').dispatch('click');
  await ui.flush();
  await ui.respond(ui.last('/loadpreset'), ui.state({ fx: 1, th: 2 }));
  await ui.respond(poll, ui.state({ fx: 0, th: 0 }));
  assert.equal(act(ui, 'fx1'), true);
  assert.equal(act(ui, 'tb2'), true);
  assert.equal(act(ui, 'pr0'), true);
});

test('a discarded poll still shows the lamp answered, and polling carries on', async () => {
  const ui = await boot();
  await ui.advance(5000);
  const poll = ui.last('/state');
  ui.el('fx4').click();
  await ui.respond(ui.last('/setfx'), ui.state({ fx: 4 }));
  await ui.respond(poll, ui.state({ fx: 0 }));
  assert.equal(offline(ui), false);
  const before = ui.callsTo('/state').length;
  await ui.advance(5000);
  assert.equal(ui.callsTo('/state').length, before + 1);
});

test('a poll in flight when Reset is tapped cannot undo the reset', async () => {
  const ui = await boot();
  await ui.advance(5000);
  const poll = ui.last('/state');
  ui.el('rst').click();
  await ui.respond(ui.last('/reset'), ui.state({ fx: 0, th: 0, b: 100 }));
  await ui.respond(poll, ui.state({ fx: 2, th: 3, b: 10 }));
  assert.equal(act(ui, 'fx0'), true);
  assert.equal(act(ui, 'tb0'), true);
});
