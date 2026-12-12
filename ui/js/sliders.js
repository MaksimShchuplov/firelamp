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
  csrfFetch(url).then(r => r.json()).then(applyState).catch(() => {});
}
bindSlider('sb', applyBright, '/setb', 0, 100);
bindSlider('sc', applyContrast, '/setc', 0, 100);
bindSlider('sco', applyCooling, '/setco', 20, 150);
bindSlider('ssp', applySparking, '/setsp', 0, 255);
bindSlider('sbl', applyBlend, '/setbl', 0, 255);
for (let fx = 0; fx < EFFECT_COUNT; fx++) {
  $(`fx${fx}`).onclick = () => {
    buzz(10);
    sendAndApply(`/setfx?v=${fx}`);
    clearActivePreset();
  };
}
for (let t = 0; t < THEME_COUNT; t++) {
  $(`tb${t}`).onclick = () => {
    buzz(10);
    sendAndApply(`/settheme?v=${t}`);
    clearActivePreset();
  };
}
$('rst').onclick = () => {
  sendAndApply('/reset');
  clearActivePreset();
};
