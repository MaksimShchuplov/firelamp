const SLIDER_DEBOUNCE_MS = 120;
function vibrateAtEnd(v, min, max) {
  if (v === min || v === max) buzz(15);
}
function bindSlider(id, apply, path, min, max) {
  const slider = $(id);
  let timer;
  slider.addEventListener('input', () => {
    apply(+slider.value);
    vibrateAtEnd(+slider.value, min, max);
    // Snapshot now: a /state poll landing inside the debounce rewrites slider.value,
    // and the request would then carry the polled value instead of the user's.
    const value = slider.value;
    lastSliderInput = Date.now();
    clearTimeout(timer);
    timer = setTimeout(() => csrfFetch(`${path}?v=${value}`), SLIDER_DEBOUNCE_MS);
    clearActivePreset();
  });
}
function sendAndApply(url) {
  invalidatePolls();
  csrfFetch(url).then(r => r.json()).then(applyState).catch(() => {});
}
// Effect and theme taps highlight at once. lastTap[kind] is the newest tap of that
// kind: only its answer repaints that kind, and only its failure goes back to the
// confirmed value, so two quick taps settle on the second whatever order the
// answers arrive in.
// Bounded: a request hanging on a dead connection would keep the highlight wrong and
// hold every poll off the two rows for the browser's own timeout, a minute or more.
const TAP_TIMEOUT_MS = 10000;
const lastTap = {fx: 0, th: 0};
let tapSeq = 0;
function tapChoice(kind, n) {
  invalidatePolls();
  const mine = ++tapSeq;
  lastTap[kind] = mine;
  choicePending++;
  if (kind === 'fx') paintEffect(n);
  else paintTheme(n);
  const ctrl = new AbortController();
  const timeout = setTimeout(() => ctrl.abort(), TAP_TIMEOUT_MS);
  csrfFetch(`/set${kind === 'fx' ? 'fx' : 'theme'}?v=${n}`, {signal: ctrl.signal}).then(r => {
    if (!r.ok) throw new Error(`http_${r.status}`);
    return r.json();
  }).then(s => {
    clearTimeout(timeout);
    choicePending--;
    applyState(s, false, {fx: lastTap.fx > mine, th: lastTap.th > mine});
  }, () => {
    clearTimeout(timeout);
    choicePending--;
    if (lastTap[kind] !== mine) return;
    if (kind === 'fx') paintEffect(confirmedFx);
    else paintTheme(confirmedTh);
  });
}
bindSlider('sb', applyBright, '/setb', 0, 100);
bindSlider('sc', applyContrast, '/setc', 0, 100);
bindSlider('sco', applyCooling, '/setco', 20, 150);
bindSlider('ssp', applySparking, '/setsp', 0, 255);
bindSlider('sbl', applyBlend, '/setbl', 0, 255);
for (let fx = 0; fx < EFFECT_COUNT; fx++) {
  $(`fx${fx}`).onclick = () => {
    buzz(10);
    tapChoice('fx', fx);
    clearActivePreset();
  };
}
for (let t = 0; t < THEME_COUNT; t++) {
  $(`tb${t}`).onclick = () => {
    buzz(10);
    tapChoice('th', t);
    clearActivePreset();
  };
}
$('rst').onclick = () => {
  sendAndApply('/reset');
  clearActivePreset();
};
