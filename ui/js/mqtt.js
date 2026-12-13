let mqttLoaded = false;
let mqttLoading = false;
// The broker the lamp has stored, as last loaded. A save that changes its address
// or port makes the lamp drop the saved password (it would otherwise be sent to
// the new host), so the password hint has to say so while the user is typing.
let mqttStoredBroker = null;
function mqttPortOf(text) {
  const n = parseInt(text, 10);
  return n > 0 && n <= 65535 ? n : 1883;
}
function noteMqttBrokerEdit() {
  const edited = mqttStoredBroker !== null
    && ($('mqip').value.trim() !== mqttStoredBroker.ip || mqttPortOf($('mqpt').value) !== mqttStoredBroker.pt);
  if (edited === mqttBrokerEdited) return;
  mqttBrokerEdited = edited;
  labelMqttFields();
}
async function saveMqtt() {
  const field = key => $(`mq${key}`).value.trim();
  // Not trimmed: a broker password may start or end with a space.
  const values = {ip: field('ip'), pt: field('pt'), u: field('u'), p: $('mqp').value, t: field('t') || 'firelamp'};
  const btn = $('mqsave');
  const note = $('mqst');
  const report = (text, color) => {
    note.textContent = text;
    note.style.color = color;
    setTimeout(() => {
      note.textContent = '';
      btn.disabled = false;
    }, 1500);
  };
  btn.disabled = true;
  // encodeURIComponent, not URLSearchParams: that one turns spaces into '+'.
  const body = Object.entries(values).map(([key, value]) => `${key}=${encodeURIComponent(value)}`).join('&');
  try {
    const headers = {'Content-Type': 'application/x-www-form-urlencoded'};
    const res = await csrfFetch('/setmqtt', {method: 'POST', headers, body});
    const x = await res.json();
    if (x.ok) {
      // The lamp silently rewrites what it cannot use (spaces, '+' or non-ASCII in the
      // topic, a port out of range) and answers only ok, so show what it stored.
      mqttLoaded = false;
      await loadMqtt();
      btn.disabled = true;   // loadMqtt() unlocks Save; the lock against a double tap stays 1.5 s
      report(tr('Saved ✓', 'Сохранено ✓'), '#4ade80');
    } else {
      report(tr('Error', 'Ошибка'), '#f87171');
    }
  } catch {
    report(tr('Network Error', 'Ошибка сети'), '#f87171');
  }
}
async function loadMqtt() {
  if (mqttLoaded || mqttLoading) return;
  mqttLoading = true;
  const note = $('mqst');
  // Bounded like every other request: a hung one must not leave mqttLoading set,
  // or opening Help could never retry and Save would stay locked until a reload.
  const ctrl = new AbortController();
  const timeout = setTimeout(() => ctrl.abort(), 8000);
  try {
    const res = await fetch('/getmqtt', {signal: ctrl.signal});
    const x = await res.json();
    clearTimeout(timeout);
    if (x.ip) $('mqip').value = x.ip;
    if (x.pt) $('mqpt').value = x.pt;
    if (x.u) $('mqu').value = x.u;
    // Password is write-only on the server; show a placeholder when one is saved.
    mqttPwSaved = !!x.p_set;
    mqttStoredBroker = {ip: x.ip || '', pt: mqttPortOf(x.pt)};
    mqttBrokerEdited = false;
    labelMqttFields();
    if (x.t) $('mqt').value = x.t;
    mqttLoaded = true;
    mqttLoading = false;
    $('mqsave').disabled = false;
    note.textContent = '';
  } catch {
    clearTimeout(timeout);
    mqttLoading = false;
    note.textContent = tr('Could not load settings — reopen help to retry',
      'Не удалось загрузить настройки — откройте справку ещё раз');
    note.style.color = '#f87171';
  }
}
$('mqsave').onclick = saveMqtt;
$('mqip').addEventListener('input', noteMqttBrokerEdit);
$('mqpt').addEventListener('input', noteMqttBrokerEdit);
// Save stays locked until the stored settings have loaded once: saving from an
// empty form would overwrite the broker, user and port with blanks.
$('mqsave').disabled = true;
// First attempt shortly after boot; the help button retries until one succeeds.
setTimeout(loadMqtt, 500);
