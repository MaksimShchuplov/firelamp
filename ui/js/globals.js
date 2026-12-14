const EFFECT_COUNT = 5;
// The effects the flame sliders (contrast, cooling, sparking, blend) shape.
const FIRE_EFFECTS = [0, 4];
const THEME_COUNT = 4;
let pollFails = 0;
let lastSliderInput = 0;
let mqttPwSaved = false;
let mqttBrokerEdited = false;
function $(id) { return document.getElementById(id); }
function csrfFetch(url, opts) {
  return fetch(url, {...opts, headers: {'X-Requested-With': 'firelamp', ...opts?.headers}});
}
// Storage can throw (Safari with all cookies blocked, locked-down WebViews). All the
// scripts are one bundle, so an uncaught throw here would silently kill the whole UI.
function readStorage(key) {
  try {
    return localStorage.getItem(key);
  } catch {
    return null;
  }
}
function writeStorage(key, value) {
  try {
    localStorage.setItem(key, value);
  } catch {}
}
function tr(en, ru) { return lang === 'ru' ? ru : en; }
let lang = readStorage('lang') === 'ru' || (!readStorage('lang') && navigator.language.startsWith('ru'))
  ? 'ru' : 'en';
