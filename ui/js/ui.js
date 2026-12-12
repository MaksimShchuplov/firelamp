function describeSlider(id, value) {
  const table = SLIDER_DESC[id];
  if (!table) return;
  const rows = table[lang];
  const row = rows.find(([lo, hi]) => value >= lo && value <= hi) || rows[0];
  $(id.replace('s', 'd')).textContent = row[2];
}
function describeAllSliders() {
  for (const id of ['sb', 'sc', 'sco', 'ssp', 'sbl']) describeSlider(id, +$(id).value);
}
// The banner is hidden by sliding it off-screen (CSS transform), not display:none,
// so it stays in the accessibility tree; aria-hidden keeps a screen reader from
// announcing a stale "Lamp not responding" once the lamp is back. Clearing the
// text instead would show an empty red strip during the slide-out transition.
function showOffline() {
  const banner = $('offb');
  banner.textContent = tr(...PHRASES.lampOffline);
  banner.setAttribute('aria-hidden', 'false');
  banner.classList.add('show');
}
function hideOffline() {
  const banner = $('offb');
  banner.classList.remove('show');
  banner.setAttribute('aria-hidden', 'true');
}
function showSheet(title, msg, buttons) {
  $('shtit').textContent = title;
  $('shmsg').textContent = msg;
  const box = $('shbtns');
  box.innerHTML = '';
  for (const {label, cls, fn} of buttons) {
    const btn = document.createElement('button');
    btn.className = cls ? `shbtn ${cls}` : 'shbtn';
    btn.textContent = label;
    btn.onclick = () => {
      hideSheet();
      fn();
    };
    box.appendChild(btn);
  }
  const cancel = document.createElement('button');
  cancel.className = 'shbtn';
  cancel.textContent = tr('Cancel', 'Отмена');
  cancel.onclick = hideSheet;
  box.appendChild(cancel);
  $('shdim').classList.add('show');
  $('sheet').classList.add('show');
}
function hideSheet() {
  $('shdim').classList.remove('show');
  $('sheet').classList.remove('show');
}
function buzz(ms) {
  if (navigator.vibrate) navigator.vibrate(ms);
}
function colorButton(btn, border, color) {
  btn.style.borderColor = border;
  btn.style.color = color;
}
function markChoice(btn, on) {
  btn.classList.toggle('act', on);
  btn.setAttribute('aria-pressed', on);
}
$('shdim').onclick = hideSheet;
document.addEventListener('keydown', e => {
  if (e.key === 'Escape' && $('mod').classList.contains('show')) $('mcls').click();
});
$('ibtn').onclick = () => {
  $('mod').classList.add('show');
  $('mcls').focus();
  loadMqtt();
};
$('mcls').onclick = () => {
  $('mod').classList.remove('show');
};
