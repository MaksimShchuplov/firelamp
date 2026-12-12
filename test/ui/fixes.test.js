'use strict';
/**
 * Regression tests for the UI bugs found by the December bug hunt: storage that
 * throws, the focus guard on direct responses, MQTT form loading, preset save and
 * import edge cases, and the language/aria coverage of the MQTT form.
 * Run with:  node --test test/ui/fixes.test.js
 */
const { test, describe } = require('node:test');
const assert = require('node:assert/strict');
const { boot, val, moveSlider, loadUI, EMPTY_SLOTS } = require('../ui_helpers.js');

const attr = (ui, id, k) => ui.el(id).getAttribute(k);

// ===========================================================================
describe('storage that throws (globals.js, lang.js)', () => {
  test('the UI still boots and polls when localStorage throws on every access', async () => {
    const ui = await boot({ storageThrows: true });
    assert.equal(val(ui, 'sb'), '100', 'state was applied, so every script ran');
    assert.ok(ui.callsTo('/state').length >= 1);
  });

  test('switching language works without storage and does not throw', async () => {
    const ui = await boot({ storageThrows: true });
    ui.el('lru').click();
    assert.equal(ui.el('lb').textContent, 'Яркость');
    ui.el('len').click();
    assert.equal(ui.el('lb').textContent, 'Brightness');
  });

  test('without a stored choice the browser language decides', async () => {
    const ui = await boot({ storageThrows: true, lang: 'ru' });
    assert.equal(ui.el('lb').textContent, 'Яркость');
  });
});

// ===========================================================================
describe('focus guard (state.js)', () => {
  // The guard lasts FOCUS_HOLD_MS after the last input: a slider focused long ago
  // follows the lamp again (see 'focused sliders' in state.test.js).
  test('the periodic poll does not rewrite a slider that has focus', async () => {
    const ui = await boot();
    ui.el('sb').focus();
    await moveSlider(ui, 'sb', 90);
    await ui.advance(5000);
    await ui.respond(ui.last('/state'), ui.state({ b: 7 }));
    assert.equal(val(ui, 'sb'), '90');
  });

  test('a direct response (/reset) applies even though a slider still has focus', async () => {
    const ui = await boot();
    ui.scope.applyBright(30);                                     // the slider shows 30; the lamp will answer 100
    ui.el('sb').focus();
    ui.el('rst').click();
    await ui.respond(ui.last('/reset'), ui.state());
    assert.equal(val(ui, 'sb'), '100');
  });

  test('a direct response right after a move of the focused slider still applies to it', async () => {
    const ui = await boot();
    ui.el('sb').focus();
    await moveSlider(ui, 'sb', 30);
    await ui.advance(200);
    ui.el('rst').click();
    await ui.respond(ui.last('/reset'), ui.state());
    assert.equal(val(ui, 'sb'), '100');
  });

  test('a loaded preset updates the focused slider', async () => {
    const ui = await boot({ presets: [{ slot: 0, name: 'Cozy', b: 40 }].concat(EMPTY_SLOTS.slice(1)) });
    ui.el('sb').focus();
    ui.el('pr0').dispatch('click');
    await ui.flush();
    await ui.respond(ui.last('/loadpreset'), ui.state({ b: 40 }));
    assert.equal(val(ui, 'sb'), '40');
  });
});

// ===========================================================================
describe('MQTT form loading (mqtt.js, lang.js)', () => {
  test('Save is locked until the stored settings have loaded', async () => {
    const ui = await boot();
    assert.equal(ui.el('mqsave').disabled, true);
    await ui.advance(500);
    assert.equal(ui.el('mqsave').disabled, true, 'still locked while /getmqtt is in flight');
    await ui.respond(ui.last('/getmqtt'), { ip: '10.0.0.7', pt: 1883, u: '', p_set: false, t: 'firelamp' });
    assert.equal(ui.el('mqsave').disabled, false);
  });

  test('a failed first load keeps Save locked, says so, and opening help retries', async () => {
    const ui = await boot();
    await ui.advance(500);
    await ui.fail(ui.last('/getmqtt'));
    assert.equal(ui.el('mqsave').disabled, true);
    assert.match(ui.el('mqst').textContent, /Could not load settings/);
    ui.el('ibtn').click();
    await ui.flush();
    assert.equal(ui.callsTo('/getmqtt').length, 2, 'help re-requests the settings');
    await ui.respond(ui.last('/getmqtt'), { ip: '10.0.0.7', pt: 1883, u: '', p_set: false, t: 'firelamp' });
    assert.equal(ui.el('mqsave').disabled, false);
    assert.equal(ui.el('mqst').textContent, '');
    assert.equal(ui.el('mqip').value, '10.0.0.7');
  });

  test('a hung first load is aborted after 8 s, so opening help can retry', async () => {
    const ui = await boot();
    await ui.advance(500);
    const hung = ui.last('/getmqtt');
    await ui.advance(8000);
    assert.equal(hung.aborted, true, 'the request does not hang forever');
    assert.match(ui.el('mqst').textContent, /Could not load settings/);
    ui.el('ibtn').click();
    await ui.flush();
    assert.equal(ui.callsTo('/getmqtt').length, 2, 'a retry is possible once the hung one is gone');
  });

  test('opening help after a successful load does not fetch again', async () => {
    const ui = await boot();
    await ui.advance(500);
    await ui.respond(ui.last('/getmqtt'), { ip: '', pt: 1883, u: '', p_set: false, t: 'firelamp' });
    ui.el('ibtn').click();
    await ui.flush();
    assert.equal(ui.callsTo('/getmqtt').length, 1);
  });

  test('opening help while a load is in flight does not start a second one', async () => {
    const ui = await boot();
    await ui.advance(500);
    ui.el('ibtn').click();
    await ui.flush();
    assert.equal(ui.callsTo('/getmqtt').length, 1);
  });
});

// ===========================================================================
describe('translated labels (lang.js)', () => {
  test('MQTT placeholders and aria-labels follow the language, including the password hint', async () => {
    const ui = await boot();
    assert.equal(ui.el('mqip').placeholder, 'Broker IP (e.g. 192.168.1.10)');
    assert.equal(attr(ui, 'mqip', 'aria-label'), 'Broker IP (e.g. 192.168.1.10)');
    ui.el('lru').click();
    assert.equal(ui.el('mqip').placeholder, 'IP брокера (например, 192.168.1.10)');
    assert.equal(ui.el('mqu').placeholder, 'Имя пользователя (необязательно)');
    assert.equal(ui.el('mqp').placeholder, 'Пароль (необязательно)');
    assert.equal(attr(ui, 'mqt', 'aria-label'), 'Базовый топик (например, firelamp)');
  });

  test('the saved-password hint is translated and survives a language switch', async () => {
    const ui = await boot();
    await ui.advance(500);
    await ui.respond(ui.last('/getmqtt'), { ip: '1.2.3.4', pt: 1883, u: 'u', p_set: true, t: 'firelamp' });
    assert.equal(ui.el('mqp').placeholder, 'Saved (enter to replace, - to clear)');
    ui.el('lru').click();
    assert.equal(ui.el('mqp').placeholder, 'Сохранён (введите для замены, - для удаления)');
    ui.el('len').click();
    assert.equal(ui.el('mqp').placeholder, 'Saved (enter to replace, - to clear)');
  });

  test('the help and close buttons get Russian accessible names', async () => {
    const ui = await boot();
    assert.equal(attr(ui, 'ibtn', 'aria-label'), 'Help');
    ui.el('lru').click();
    assert.equal(attr(ui, 'ibtn', 'aria-label'), 'Справка');
    assert.equal(attr(ui, 'mod', 'aria-label'), 'Справка');
    assert.equal(attr(ui, 'mcls', 'aria-label'), 'Закрыть');
  });

  test('theme and effect buttons expose which one is selected', async () => {
    const ui = await boot();
    ui.scope.applyTheme(2);
    assert.deepEqual([0, 1, 2, 3].map(i => attr(ui, 'tb' + i, 'aria-pressed')), ['false', 'false', 'true', 'false']);
    ui.scope.applyEffect(3);
    assert.deepEqual([0, 1, 2, 3].map(i => attr(ui, 'fx' + i, 'aria-pressed')), ['false', 'false', 'false', 'true']);
  });
});

// ===========================================================================
describe('preset save and import (presets.js)', () => {
  async function importFile(ui, content) {
    const inp = ui.el('prfile');
    const text = JSON.stringify(content);
    inp.files = [{ name: 'firelamp-presets.json', text: () => Promise.resolve(text) }];
    inp.value = 'C:\\fakepath\\firelamp-presets.json';
    inp.dispatch('change');
    await ui.flush();
  }

  test('import skips whitespace-only names and trims the rest', async () => {
    const ui = await boot();
    await importFile(ui, [{ slot: 0, name: '   ' }, { slot: 1, name: '  Dawn  ', b: 30 }]);
    assert.deepEqual(ui.pending('/savepreset').map(c => c.url), ['/savepreset?slot=1&name=Dawn&b=30&imp=1']);
  });

  test('every imported slot carries imp=1 so missing keys mean "default"', async () => {
    const ui = await boot();
    await importFile(ui, [{ slot: 4, name: 'Old export' }]);
    assert.match(ui.last('/savepreset').url, /&imp=1$/);
  });

  test('a plain save from the UI does not send imp', async () => {
    const ui = await boot();
    ui.el('pr2').dispatch('click');                    // empty slot -> name prompt
    ui.el('prename').value = 'Mine';
    ui.el('presave').click();
    assert.equal(ui.last('/savepreset').url, '/savepreset?slot=2&name=Mine');
  });

  test('a slow answer for one slot does not cancel the edit of another', async () => {
    const ui = await boot();
    ui.el('pr1').dispatch('click');
    ui.el('prename').value = 'One';
    ui.el('presave').click();
    const first = ui.last('/savepreset');
    ui.el('pr2').dispatch('click');                    // second edit starts while the first is in flight
    ui.el('prename').value = 'Two';
    await ui.respond(first, { ok: true });
    ui.el('presave').click();
    assert.equal(ui.last('/savepreset').url, '/savepreset?slot=2&name=Two', 'slot 2 can still be saved');
  });

  test('an aborted save does not cancel a later edit of the SAME slot', async () => {
    const ui = await boot();
    ui.el('pr1').dispatch('click');
    ui.el('prename').value = 'First';
    ui.el('presave').click();                          // save for slot 1 in flight
    ui.el('pr1').dispatch('click');                    // user reopens slot 1 for a new edit
    ui.el('prename').value = 'Second';
    await ui.advance(8000);                            // the first request is aborted
    await ui.flush();
    ui.el('presave').click();
    assert.equal(ui.last('/savepreset').url, '/savepreset?slot=1&name=Second', 'the new edit still saves');
  });

  test('a failed or aborted save refreshes the list, since the lamp may have applied it', async () => {
    const ui = await boot();
    ui.el('pr1').dispatch('click');
    ui.el('prename').value = 'Slow';
    ui.el('presave').click();
    const before = ui.callsTo('/getpresets').length;
    await ui.advance(8000);                            // abort timer
    await ui.flush();
    assert.equal(ui.callsTo('/getpresets').length, before + 1);
  });
});
