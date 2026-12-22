const PRESET_COUNT = 8;
const PRESET_NAME_MAX = 15;
const PRESET_KEYS = ['b', 'c', 'co', 'sp', 'bl', 'th', 'fx'];
const PRESETS_TIMEOUT_MS = 8000;
let presets = Array.from({length: PRESET_COUNT}, () => ({}));
let presetsLoaded = false;
let presetsInFlight = 0;
let activePreset = -1;
let editingSlot = -1;
let editSeq = 0;
// Clamp by codepoint. A maxlength attribute counts UTF-16 units, so it capped at 7 emoji
// while the firmware stores 15 codepoints, and once editPreset() prefilled an over-length
// value the field became uneditable. substring() can split an emoji surrogate pair, and
// encodeURIComponent throws URIError on a lone surrogate, which killed the whole import
// of a legitimately exported file.
function clampName(name) {
  return Array.from(name).slice(0, PRESET_NAME_MAX).join('');
}
function renderPresets() {
  presets.forEach((preset, i) => {
    const btn = $(`pr${i}`);
    if (preset.name) {
      btn.textContent = preset.name;
      btn.classList.add('filled');
    } else {
      btn.textContent = '+';
      btn.classList.remove('filled');
    }
    btn.classList.toggle('act', i === activePreset);
  });
}
function clearActivePreset() {
  activePreset = -1;
  renderPresets();
}
// Bounded so a hung request cannot hold off retryPresets() for good. Resolves true
// only when a fresh list was applied.
function loadPresets() {
  presetsInFlight++;
  const ctrl = new AbortController();
  const timeout = setTimeout(() => ctrl.abort(), PRESETS_TIMEOUT_MS);
  return fetch('/getpresets', {signal: ctrl.signal}).then(r => {
    if (!r.ok) throw new Error(`http_${r.status}`);
    return r.json();
  }).then(data => {
    presetsLoaded = true;
    presets = data;
    renderPresets();
    return true;
  }).catch(() => false).finally(() => {
    clearTimeout(timeout);
    presetsInFlight--;
  });
}
// Until the list has loaded once every slot shows '+'. poll() calls this after every
// answered /state, so the page does not stay on that placeholder list.
function retryPresets() {
  if (!presetsLoaded && !presetsInFlight) loadPresets();
}
function deletePreset(slot) {
  csrfFetch(`/deletepreset?slot=${slot}`).then(() => {
    if (activePreset === slot) activePreset = -1;
    loadPresets();
  }).catch(() => {});
}
function editPreset(slot) {
  editingSlot = slot;
  editSeq++;
  const input = $('prename');
  input.value = presets[slot]?.name || `${tr('Preset ', 'Пресет ')}${slot + 1}`;
  input.placeholder = tr('Name...', 'Название...');
  $('prein').classList.add('show');
  setTimeout(() => {
    input.focus();
    input.select();
  }, 200);
}
function savePreset() {
  if (editingSlot < 0) return;
  const name = clampName($('prename').value.trim());
  if (!name) {
    $('prename').focus();
    return;
  }
  $('prein').classList.remove('show');
  const slot = editingSlot;
  // editingSlot is shared by every save: release it only if it is still ours, or a
  // slow answer for slot 1 would cancel slot 2's edit. editSeq tells apart two edits
  // of the SAME slot (an aborted save, then the user reopens the slot). Every end
  // state refetches the list, since an aborted request may still have been applied.
  const seq = editSeq;
  const release = () => {
    if (editingSlot === slot && editSeq === seq) editingSlot = -1;
  };
  const ctrl = new AbortController();
  const timeout = setTimeout(() => {
    ctrl.abort();
    release();
  }, 8000);
  csrfFetch(`/savepreset?slot=${slot}&name=${encodeURIComponent(name)}`, {signal: ctrl.signal}).then(() => {
    clearTimeout(timeout);
    activePreset = slot;
    release();
    loadPresets();
  }).catch(() => {
    clearTimeout(timeout);
    release();
    loadPresets();
  });
}
// A '+' may be stale: the list may never have loaded, or another phone may have
// saved into the slot since, and the lamp's /savepreset overwrites without asking.
// So the name box opens only on a fresh list that still shows the slot empty; a
// filled answer just shows the new list.
async function editEmptySlot(slot) {
  if (!await loadPresets() || presets[slot]?.name) return;
  editPreset(slot);
}
function cancelEdit() {
  editingSlot = -1;
  $('prein').classList.remove('show');
}
function bindPresetButton(slot) {
  const btn = $(`pr${slot}`);
  let pressTimer = null;
  let skipClick = false;
  // No preventDefault here: cancelling the first touchstart of a touch point
  // suppresses panning for the whole gesture, so a swipe starting on the
  // preset grid froze the page. touch-action:manipulation does not affect
  // cancelability. The callout/selection this used to suppress is handled in
  // CSS instead. Dropping it also restores focus-on-mousedown for the keyboard
  // path below.
  function startPress() {
    pressTimer = setTimeout(() => {
      pressTimer = null;
      buzz(40);
      btn.classList.add('shk');
      setTimeout(() => btn.classList.remove('shk'), 250);
      if (!presets[slot]?.name) {
        editEmptySlot(slot);
        return;
      }
      showSheet(presets[slot].name, tr('Choose an action:', 'Выберите действие:'), [
        {label: tr('Save to this slot', 'Сохранить в этот слот'), fn: () => editPreset(slot)},
        {label: tr('Delete preset', 'Удалить пресет'), cls: 'danger', fn: () => deletePreset(slot)},
      ]);
    }, 600);
  }
  function cancelPress() {
    if (!pressTimer) return false;
    clearTimeout(pressTimer);
    pressTimer = null;
    return true;
  }
  async function loadOrEdit() {
    if (!presets[slot]?.name) {
      editEmptySlot(slot);
      return;
    }
    invalidatePolls();
    try {
      const res = await csrfFetch(`/loadpreset?slot=${slot}`);
      if (!res.ok) throw new Error(`http_${res.status}`);
      applyState(await res.json());
      activePreset = slot;
      renderPresets();
    } catch {
      loadPresets();
    }
  }
  // skipClick covers the long-press release too, so the sheet is not shadowed
  // by a load. Keyboard activation dispatches click with no pointer events, so
  // it falls through and is the only path that reaches loadOrEdit() directly.
  function endPress(e) {
    if (e.cancelable) e.preventDefault();
    skipClick = true;
    setTimeout(() => { skipClick = false; }, 400);
    if (cancelPress()) loadOrEdit();
  }
  btn.addEventListener('click', () => {
    if (!skipClick) loadOrEdit();
  });
  btn.addEventListener('touchstart', startPress, {passive: true});
  btn.addEventListener('touchend', endPress, {passive: false});
  btn.addEventListener('touchmove', cancelPress, {passive: true});
  // touchstart is passive now, so the browser may take the gesture over (scroll,
  // system gesture) and end it with touchcancel instead of touchend.
  btn.addEventListener('touchcancel', cancelPress, {passive: true});
  btn.addEventListener('mousedown', startPress);
  btn.addEventListener('mouseup', endPress);
  btn.addEventListener('mouseleave', cancelPress);
}
$('presave').onclick = savePreset;
$('precancel').onclick = cancelEdit;
$('prename').addEventListener('keydown', e => {
  if (e.key === 'Enter') {
    e.preventDefault();
    savePreset();
  }
  if (e.key === 'Escape') cancelEdit();
});
for (let slot = 0; slot < PRESET_COUNT; slot++) bindPresetButton(slot);
$('prexp').onclick = () => {
  fetch('/getpresets').then(r => r.json()).then(data => {
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob([JSON.stringify(data, null, 1)], {type: 'application/json'}));
    link.download = 'firelamp-presets.json';
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 2000);
  }).catch(() => {});
};
$('primp').onclick = () => {
  $('prfile').click();
};
$('prfile').addEventListener('change', async () => {
  const input = $('prfile');
  const file = input.files[0];
  input.value = '';
  if (!file) return;
  try {
    const list = JSON.parse(await file.text());
    if (!Array.isArray(list)) throw new Error('not a list');
    let queue = Promise.resolve();
    for (const pr of list) {
      if (!pr || typeof pr.slot !== 'number' || pr.slot < 0 || pr.slot > PRESET_COUNT - 1 || !pr.name) continue;
      // Same rule as savePreset(): a blank name is no name (it would show as a filled
      // slot with an empty label).
      const name = String(pr.name).trim();
      if (!name) continue;
      let url = `/savepreset?slot=${pr.slot}&name=${encodeURIComponent(clampName(name))}`;
      for (const key of PRESET_KEYS) if (typeof pr[key] === 'number') url += `&${key}=${pr[key]}`;
      url += '&imp=1';   // keys missing from the file mean "default", not "whatever is live now"
      queue = queue.then(() => csrfFetch(url).catch(() => {}));
    }
    queue.then(loadPresets, loadPresets);
  } catch {
    alert(tr('Invalid presets file', 'Неверный файл пресетов'));
  }
});
loadPresets();
