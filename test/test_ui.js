'use strict';
/**
 * Table and helper tests against the REAL ui/js scripts (loaded through
 * test/ui_harness.js): the SLIDER_DESC descriptor table (lang.js) and
 * describeSlider() (ui.js), csrfFetch() (globals.js), applySlider() (state.js) and
 * the THEME_COLORS theme table.
 *
 * Run with:  node test/test_ui.js
 */
const { test, describe } = require('node:test');
const assert = require('node:assert/strict');

// The real scripts, loaded by the same harness the behavioural suites use, so
// every table below is the object the page runs with, not a text extract of it.
const { loadUI } = require('./ui_harness.js');
const UI_EN = loadUI({ lang: 'en' });
const UI_RU = loadUI({ lang: 'ru' });
const SLIDER_DESC = UI_EN.scope.SLIDER_DESC;
if (!SLIDER_DESC) throw new Error('SLIDER_DESC table not found in the loaded UI scripts');

// Expected slider id → [min, max]
const SLIDER_RANGES = {
  sb:  [0,   100],
  sc:  [0,   100],
  sco: [20,  150],
  ssp: [0,   255],
  sbl: [0,   255],
};

// ---------------------------------------------------------------------------
// The real describeSlider(): it writes the label into the slider's description
// element (sb -> db, sco -> dco, ...), so read it back from there. Each
// language gets its own page load, the way a browser with that language
// stored would run the scripts. Returns undefined for an unknown sid (describeSlider
// writes nothing then) and null if describeSlider left a known slider's label unset.
// ---------------------------------------------------------------------------
const UNSET = '\u0000unset';
const uiByLang = new Map([['en', UI_EN], ['ru', UI_RU]]);
function lookup(sid, val, lang) {
  const key = String(lang);
  if (!uiByLang.has(key)) uiByLang.set(key, loadUI({ lang }));
  const ui = uiByLang.get(key);
  if (!SLIDER_DESC[sid]) return ui.scope.describeSlider(sid, val);
  const el = ui.el(sid.replace('s', 'd'));
  el.textContent = UNSET;
  ui.scope.describeSlider(sid, val);
  return el.textContent === UNSET ? null : el.textContent;
}

// ===========================================================================
// SLIDER_DESC table structure
// ===========================================================================

describe('SLIDER_DESC table structure', () => {
  test('all expected sliders are present', () => {
    for (const sid of Object.keys(SLIDER_RANGES)) {
      assert.ok(sid in SLIDER_DESC, `SLIDER_DESC missing entry for "${sid}"`);
    }
  });

  test('each slider entry has en and ru arrays', () => {
    for (const sid of Object.keys(SLIDER_RANGES)) {
      const e = SLIDER_DESC[sid];
      assert.ok(Array.isArray(e.en), `${sid}.en should be an array`);
      assert.ok(Array.isArray(e.ru), `${sid}.ru should be an array`);
    }
  });

  test('en and ru have the same bucket count', () => {
    for (const sid of Object.keys(SLIDER_RANGES)) {
      const { en, ru } = SLIDER_DESC[sid];
      assert.equal(en.length, ru.length,
        `${sid}: en has ${en.length} buckets, ru has ${ru.length}`);
    }
  });

  test('first bucket starts at the slider minimum', () => {
    for (const [sid, [lo]] of Object.entries(SLIDER_RANGES)) {
      assert.equal(SLIDER_DESC[sid].en[0][0], lo,
        `${sid}: first bucket lo should be ${lo}`);
    }
  });

  test('last bucket ends at the slider maximum', () => {
    for (const [sid, [, hi]] of Object.entries(SLIDER_RANGES)) {
      const buckets = SLIDER_DESC[sid].en;
      assert.equal(buckets[buckets.length - 1][1], hi,
        `${sid}: last bucket hi should be ${hi}`);
    }
  });

  test('consecutive buckets are contiguous — no gaps', () => {
    for (const sid of Object.keys(SLIDER_RANGES)) {
      const buckets = SLIDER_DESC[sid].en;
      for (let i = 1; i < buckets.length; i++) {
        assert.equal(
          buckets[i][0], buckets[i - 1][1] + 1,
          `${sid}: gap between bucket ${i - 1} (hi=${buckets[i-1][1]}) ` +
          `and bucket ${i} (lo=${buckets[i][0]})`
        );
      }
    }
  });

  test('no bucket has an inverted range', () => {
    for (const sid of Object.keys(SLIDER_RANGES)) {
      for (const lang of ['en', 'ru']) {
        SLIDER_DESC[sid][lang].forEach((b, i) => {
          assert.ok(b[0] <= b[1],
            `${sid}.${lang}[${i}]: lo(${b[0]}) > hi(${b[1]})`);
        });
      }
    }
  });

  test('en and ru bucket boundaries match', () => {
    for (const sid of Object.keys(SLIDER_RANGES)) {
      const { en, ru } = SLIDER_DESC[sid];
      for (let i = 0; i < en.length; i++) {
        assert.equal(en[i][0], ru[i][0],
          `${sid}[${i}]: lo mismatch en=${en[i][0]} ru=${ru[i][0]}`);
        assert.equal(en[i][1], ru[i][1],
          `${sid}[${i}]: hi mismatch en=${en[i][1]} ru=${ru[i][1]}`);
      }
    }
  });
});

// ===========================================================================
// describeSlider lookup logic
// ===========================================================================

describe('describeSlider lookup logic', () => {
  test('exact lower boundary returns correct label', () => {
    assert.equal(lookup('sb',  0,  'en'), 'Off');
    assert.equal(lookup('sco', 20, 'en'), 'Very tall flames');
    assert.equal(lookup('ssp', 0,  'en'), 'Calm smoldering');
    assert.equal(lookup('sbl', 0,  'en'), 'Frozen glow');
  });

  test('exact upper boundary returns correct label', () => {
    assert.equal(lookup('sb',  100, 'en'), 'Full brightness');
    assert.equal(lookup('sco', 150, 'en'), 'Quick embers');
    assert.equal(lookup('ssp', 255, 'en'), 'Raging maximum');
    assert.equal(lookup('sbl', 255, 'en'), 'Sharp flicker');
  });

  test('mid-bucket values return correct labels', () => {
    assert.equal(lookup('sb',  13,  'en'), 'Very dim');     // [1,25]
    assert.equal(lookup('sb',  38,  'en'), 'Dim');          // [26,50]
    assert.equal(lookup('ssp', 130, 'en'), 'Active fire');  // [91,160]
    assert.equal(lookup('sco', 90,  'en'), 'Medium flames');// [71,105]
  });

  test('adjacent bucket boundary is handled correctly', () => {
    assert.equal(lookup('sb', 25, 'en'), 'Very dim');  // [1,25] hi
    assert.equal(lookup('sb', 26, 'en'), 'Dim');       // [26,50] lo
    assert.equal(lookup('sc', 80, 'en'), 'Saturated oranges'); // [56,80] hi
    assert.equal(lookup('sc', 81, 'en'), 'Deep reds only');    // [81,100] lo
  });

  test('returns Russian label when lang=ru', () => {
    assert.equal(lookup('sb',  0,   'ru'), 'Выключено');
    assert.equal(lookup('sb',  100, 'ru'), 'Максимум яркости');
    assert.equal(lookup('sco', 20,  'ru'), 'Очень высокое пламя');
    assert.equal(lookup('ssp', 255, 'ru'), 'Бушующий максимум');
  });

  test('non-ru lang falls back to English', () => {
    assert.equal(lookup('sb', 0, 'de'),        'Off');
    assert.equal(lookup('sb', 0, 'fr'),        'Off');
    assert.equal(lookup('sb', 0, undefined),   'Off');
    assert.equal(lookup('sb', 0, null),        'Off');
  });

  test('unknown sid returns undefined', () => {
    assert.equal(lookup('sx',  50, 'en'), undefined);
    assert.equal(lookup('',    0,  'en'), undefined);
    assert.equal(lookup('sXX', 0,  'en'), undefined);
  });

  test('value below slider range falls back to first-bucket label', () => {
    // sco minimum is 20; values below it have no matching bucket
    assert.equal(lookup('sco', 0,  'en'), 'Very tall flames');
    assert.equal(lookup('sco', 19, 'en'), 'Very tall flames');
  });

  test('value above slider range falls back to first-bucket label', () => {
    // sb maximum is 100; values above it have no matching bucket
    assert.equal(lookup('sb', 101, 'en'), 'Off');
    assert.equal(lookup('sb', 255, 'en'), 'Off');
  });

  test('all integer values in ssp [0,255] map to some label', () => {
    for (let v = 0; v <= 255; v++) {
      const label = lookup('ssp', v, 'en');
      assert.ok(label, `ssp: no label for value ${v}`);
    }
  });

  test('all integer values in sbl [0,255] map to some label', () => {
    for (let v = 0; v <= 255; v++) {
      const label = lookup('sbl', v, 'en');
      assert.ok(label, `sbl: no label for value ${v}`);
    }
  });
});

// ===========================================================================
// csrfFetch() — the real wrapper from globals.js; the harness fetch stub records
// the options it was called with.
// ===========================================================================

function xfHeaders(o) {
  UI_EN.scope.csrfFetch('/xf-probe', o).catch(() => {});
  return UI_EN.last('/xf-probe').opts.headers;
}

describe('csrfFetch() header merging', () => {
  test('CSRF header is present when called with no options', () => {
    const h = xfHeaders(undefined);
    assert.equal(h['X-Requested-With'], 'firelamp');
  });

  test('CSRF header is present when options has no headers key', () => {
    const h = xfHeaders({ method: 'POST' });
    assert.equal(h['X-Requested-With'], 'firelamp');
    assert.equal(UI_EN.last('/xf-probe').opts.method, 'POST', 'other options pass through');
  });

  test('caller headers are merged and preserved alongside CSRF', () => {
    const h = xfHeaders({ headers: { 'Content-Type': 'application/json' } });
    assert.equal(h['X-Requested-With'], 'firelamp');
    assert.equal(h['Content-Type'], 'application/json');
  });

  test('caller cannot accidentally drop CSRF by passing empty headers', () => {
    const h = xfHeaders({ headers: {} });
    assert.equal(h['X-Requested-With'], 'firelamp');
  });

  test('options object is not mutated', () => {
    const opts = { headers: { 'Content-Type': 'text/plain' } };
    xfHeaders(opts);
    assert.deepEqual(Object.keys(opts.headers), ['Content-Type'],
      'original options.headers should not gain X-Requested-With');
    assert.deepEqual(Object.keys(opts), ['headers'], 'original options should not be replaced');
  });
});

// ===========================================================================
// applySlider() — the real clamp from state.js, applied to the Cooling slider (sco/vco)
// for the lo > 0 cases and to Sparking (ssp/vsp) for the rest. It returns the
// clamped value and writes it to both the number label and the slider.
// ===========================================================================

function psClamp(lo, hi, n) {
  const pair = lo > 0 ? ['vco', 'sco'] : ['vsp', 'ssp'];
  const ve = UI_EN.el(pair[0]), se = UI_EN.el(pair[1]);
  const r = UI_EN.scope.applySlider(lo, hi, ve, se, n);
  assert.equal(String(ve.textContent), String(r), 'label shows the clamped value');
  assert.equal(String(se.value), String(r), 'slider holds the clamped value');
  return r;
}

describe('applySlider() slider clamping', () => {
  test('value within range is returned unchanged', () => {
    assert.equal(psClamp(0,   100, 50),  50);
    assert.equal(psClamp(20,  150, 85),  85);
    assert.equal(psClamp(0,   255, 0),    0);
    assert.equal(psClamp(0,   255, 255), 255);
  });

  test('value below lo is clamped to lo', () => {
    assert.equal(psClamp(0,   100, -1),   0);
    assert.equal(psClamp(20,  150, 0),   20);
    assert.equal(psClamp(20,  150, 19),  20);
  });

  test('value above hi is clamped to hi', () => {
    assert.equal(psClamp(0,   100, 101), 100);
    assert.equal(psClamp(0,   255, 300), 255);
    assert.equal(psClamp(20,  150, 151), 150);
  });

  test('float is truncated toward zero via |0', () => {
    assert.equal(psClamp(0, 100, 50.9), 50);
    assert.equal(psClamp(0, 100, 50.1), 50);
    assert.equal(psClamp(0, 100,  0.9),  0);
  });

  test('undefined/null become 0 via |0', () => {
    assert.equal(psClamp(0, 100, undefined), 0);
    assert.equal(psClamp(0, 100, null),      0);
  });

  test('undefined/null clamped to lo when lo > 0', () => {
    assert.equal(psClamp(20, 150, undefined), 20);
    assert.equal(psClamp(20, 150, null),      20);
  });
});

// ===========================================================================
// THEME_COLORS theme color table — the real one from state.js
// ===========================================================================

const THEME_COLORS = UI_EN.scope.THEME_COLORS;
if (!THEME_COLORS) throw new Error('THEME_COLORS not found in the loaded UI scripts');

describe('THEME_COLORS theme color table', () => {
  test('exactly 4 themes are defined', () => {
    assert.equal(THEME_COLORS.length, 4);
  });

  test('each theme entry has 14 values', () => {
    THEME_COLORS.forEach((theme, i) => {
      assert.equal(theme.length, 14, `theme ${i} should have 14 entries`);
    });
  });

  test('first 6 values per theme are non-negative integers (RGB components)', () => {
    THEME_COLORS.forEach((theme, i) => {
      for (let j = 0; j < 6; j++) {
        assert.ok(Number.isInteger(theme[j]) && theme[j] >= 0 && theme[j] <= 255,
          `theme ${i}[${j}] = ${theme[j]} is not a valid 0-255 integer`);
      }
    });
  });

  test('last 8 values per theme are CSS hex color strings', () => {
    THEME_COLORS.forEach((theme, i) => {
      for (let j = 6; j < 14; j++) {
        assert.match(String(theme[j]), /^#[0-9a-f]{6}$/i,
          `theme ${i}[${j}] = "${theme[j]}" is not a #rrggbb color`);
      }
    });
  });
});
