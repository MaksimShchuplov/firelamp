// Per theme: ambient r, g, b, ambient2 r, g, b, track tc1..tc5, thumb th2..th4.
const THEME_COLORS = [
  [255, 120, 20, 180, 40, 8, '#2a0d04', '#7a1f06', '#d6510c', '#ff8a1f', '#ffe7b8', '#ffae45', '#ff5e10', '#7a1f00'],
  [180, 30, 10, 80, 10, 3, '#1a0402', '#4a0d04', '#8a2010', '#c04030', '#e8a090', '#e08060', '#c03020', '#5a1008'],
  [160, 20, 240, 80, 8, 140, '#180220', '#4a0870', '#8a20c0', '#c040e0', '#e8b0ff', '#d080ff', '#9020d0', '#3a0860'],
  [20, 100, 230, 8, 50, 170, '#020810', '#083060', '#1060b0', '#20a0e0', '#b0e0ff', '#80c8ff', '#1080d0', '#043060'],
];
// How long a focused slider stays shielded from polls after its last input: two poll
// intervals, so a slider held still outlasts at least one poll whatever its phase.
// Bounded because Chrome and Firefox keep a range input focused after release, and an
// unbounded guard hid changes made elsewhere (MQTT, another phone) until a click elsewhere.
const FOCUS_HOLD_MS = 10000;
const THEME_VARS = [
  '--ar', '--ag', '--ab', '--ar2', '--ag2', '--ab2',
  '--tc1', '--tc2', '--tc3', '--tc4', '--tc5', '--th2', '--th3', '--th4',
];
function applySlider(min, max, valueEl, slider, n) {
  n = Math.max(min, Math.min(max, n | 0));
  valueEl.textContent = n;
  slider.value = n;
  describeSlider(slider.id, n);
  return n;
}
function applyBright(n) {
  n = applySlider(0, 100, $('vb'), $('sb'), n);
  document.documentElement.style.setProperty('--b', n);
  document.body.classList.toggle('off', n === 0);
}
function applyContrast(n) { applySlider(0, 100, $('vc'), $('sc'), n); }
function applyCooling(n) { applySlider(20, 150, $('vco'), $('sco'), n); }
function applySparking(n) { applySlider(0, 255, $('vsp'), $('ssp'), n); }
function applyBlend(n) { applySlider(0, 255, $('vbl'), $('sbl'), n); }
// The last effect and theme the lamp itself reported (a /state answer, a tap's
// answer, the init script). A refused tap goes back to these, not to what the
// screen showed before the tap: an older tap's late failure must not undo a newer one.
let choicePending = 0;
let confirmedFx = 0;
let confirmedTh = 0;
function paintEffect(n) {
  if (!(Number.isInteger(n) && n > 0 && n < EFFECT_COUNT)) n = 0;
  for (let i = 0; i < EFFECT_COUNT; i++) markChoice($(`fx${i}`), i === n);
  document.body.classList.toggle('nofire', !FIRE_EFFECTS.includes(n));
}
function applyEffect(n) {
  confirmedFx = n;
  paintEffect(n);
}
function paintTheme(n) {
  for (let i = 0; i < THEME_COUNT; i++) markChoice($(`tb${i}`), i === n);
  const colors = THEME_COLORS[n] || THEME_COLORS[0];
  const style = document.documentElement.style;
  THEME_VARS.forEach((name, i) => style.setProperty(name, colors[i]));
}
function applyTheme(n) {
  confirmedTh = n;
  paintTheme(n);
}
// fromPoll: the periodic /state poll must not rewrite a slider the user may be
// holding. Direct responses (/loadpreset, /reset, /settheme, /setfx) are the answer
// to the user's own action and always apply, even if a slider still has focus.
// skip: {fx, th} flags for an answer to an older tap than the newest of that kind:
// it still tells what the lamp confirmed but must not repaint the choice.
// A poll that lands while a tap is unanswered is older than the tap's answer in
// every way that matters, so it leaves effect and theme alone.
function applyState(s, fromPoll, skip) {
  pollFails = 0;
  hideOffline();
  const holding = fromPoll && Date.now() - lastSliderInput < FOCUS_HOLD_MS;
  const focused = holding ? document.activeElement : null;
  if (s.b !== undefined && focused !== $('sb')) applyBright(s.b);
  if (s.c !== undefined && focused !== $('sc')) applyContrast(s.c);
  if (s.co !== undefined && focused !== $('sco')) applyCooling(s.co);
  if (s.sp !== undefined && focused !== $('ssp')) applySparking(s.sp);
  if (s.bl !== undefined && focused !== $('sbl')) applyBlend(s.bl);
  const choiceHeld = fromPoll && choicePending > 0;
  if (s.th !== undefined && !choiceHeld) {
    if (skip && skip.th) confirmedTh = s.th;
    else applyTheme(s.th);
  }
  if (s.fx !== undefined && !choiceHeld) {
    if (skip && skip.fx) confirmedFx = s.fx;
    else applyEffect(s.fx);
  }
  if (s.w != null) $('vw').textContent = s.w.toFixed(1);
  if (s.upd && !$('chk').disabled) {
    const info = $('vinfo');
    if (!info.textContent) {
      info.style.color = '#fbbf24';
      info.textContent = tr(...PHRASES.updateAvailable);
    }
  }
}
