const OTA_LOCKED_IDS = [
  'sb', 'sc', 'sco', 'ssp', 'sbl', 'tb0', 'tb1', 'tb2', 'tb3', 'fx0', 'fx1', 'fx2', 'fx3', 'fx4',
  'rst', 'chk', 'rwifi', 'ibtn', 'len', 'lru',
];
const UPDATE_FAILED = ['Update failed. Refresh the page to try again.', 'Обновление не удалось. Обновите страницу.'];
// Bounds the wait on /checkupdate, which pauses polling: a lamp unplugged mid-check
// would otherwise leave the page paused with no offline banner. It must outlast the
// firmware's slowest chain: the API release lookup, the API version.json GET and its
// redirect, then the direct version.json fallback, whose redirect alone took ~11 s.
// That is up to five TLS connections, each with its own connect timeout and a 15 s
// HTTP_TIMEOUT_MS that restarts per hop: 75 s and more in the tail.
const CHECK_TIMEOUT_MS = 120000;
let otaActive = false;
let otaStartVersion = '';
let otaStartBuildN = 0;
// An answer from a different image is success by itself, whatever wentOffline and
// uptime say: iOS suspends a locked or backgrounded page, so it can miss the whole
// reboot and come back minutes later. build_n tells a rebuild of the same commit
// (same SHA) from the old image; older firmware does not send it.
function isNewImage(data) {
  if (!otaStartVersion || !data.version) return false;
  if (data.version !== otaStartVersion) return true;
  return otaStartBuildN > 0 && data.build_n > 0 && data.build_n !== otaStartBuildN;
}
function lockControls(locked) {
  for (const id of OTA_LOCKED_IDS) {
    const el = $(id);
    if (el) el.disabled = locked;
  }
}
function confirmWifiReset() {
  showSheet(tr(...TEXT.rwifi),
    tr('Lamp will reboot into setup mode. Connect to "FireLamp-Setup" and open 192.168.4.1',
      'Лампа перезагрузится в режим настройки. Подключитесь к "FireLamp-Setup" и откройте 192.168.4.1'),
    [{label: tr('Reset and Reboot', 'Сбросить и перезагрузить'), cls: 'danger', fn: () => {
      const btn = $('rwifi');
      btn.textContent = tr('Rebooting...', 'Перезагрузка...');
      btn.disabled = true;
      csrfFetch('/resetwifi').catch(() => {});
    }}]);
}
function startOta() {
  otaActive = true;
  pausePoll();
  lockControls(true);
  const btn = $('chk');
  const info = $('vinfo');
  btn.textContent = tr('Flashing...', 'Прошивка...');
  colorButton(btn, '#f59e0b', '#fbbf24');
  const bar = document.createElement('div');
  bar.style.cssText = 'margin-top:8px;height:4px;border-radius:2px;background:#1a1a1a;overflow:hidden';
  const fill = document.createElement('div');
  fill.style.cssText = 'height:100%;width:0%;background:#fbbf24;border-radius:2px;transition:width 35s linear';
  bar.appendChild(fill);
  info.insertAdjacentElement('afterend', bar);
  info.textContent = tr('Downloading... Do not close this page.', 'Скачивание... Не закрывайте страницу.');
  setTimeout(() => { fill.style.width = '88%'; }, 50);
  let rebootTimer;
  // dataset.mode tells applyLanguage() which label the button currently carries, so a
  // language switch translates it instead of resetting it to "Check for Update".
  function failOta(msg) {
    if (rebootTimer) clearInterval(rebootTimer);
    fill.style.background = '#ef4444';
    info.textContent = msg;
    lockControls(false);
    otaActive = false;
    resumePoll();
    btn.textContent = tr(...PHRASES.refreshPage);
    colorButton(btn, '#ef4444', '#ef4444');
    btn.dataset.mode = 'reload';
    btn.onclick = () => location.reload();
  }
  function watchReboot() {
    let n = 0;
    let wentOffline = false;
    let backOnline = 0;
    rebootTimer = setInterval(async () => {
      n++;
      const ctrl = new AbortController();
      const timeout = setTimeout(() => ctrl.abort(), 2000);
      try {
        const res = await csrfFetch('/info', {cache: 'no-store', signal: ctrl.signal});
        clearTimeout(timeout);
        const data = await res.json();
        if (!isNewImage(data)) {
          if (!wentOffline) {
            if (n > 10) failOta(tr(...UPDATE_FAILED));
            return;
          }
          // Back after going offline on what looks like the old image. Only with
          // no start version recorded can a fresh boot (uptime_s < 120) still be
          // the new one; the same version, or high uptime, means the ESP-side flash
          // failed, so bail after a few confirmations instead of looping the
          // "Rebooting…" bar forever. Comparing against the pre-update version
          // (not x.latest) is immune to a release published between check and install.
          const oldFirmware = (data.uptime_s !== undefined && data.uptime_s >= 120)
            || (otaStartVersion && data.version === otaStartVersion);
          if (oldFirmware) {
            if (++backOnline >= 5) failOta(tr(...UPDATE_FAILED));
            return;
          }
        }
        clearInterval(rebootTimer);
        fill.style.transition = 'width .4s';
        fill.style.width = '100%';
        fill.style.background = '#4ade80';
        btn.textContent = tr('Done! ✓', 'Готово! ✓');
        colorButton(btn, '#4ade80', '#4ade80');
        info.textContent = `${tr('Updated to ', 'Обновлено до ')}${data.version}`;
        setTimeout(() => location.reload(), 2000);
      } catch {
        clearTimeout(timeout);
        wentOffline = true;
        if (n > 20) failOta(tr('Lamp not responding. Refresh manually.', 'Лампа не отвечает. Обновите страницу вручную.'));
      }
    }, 3000);
  }
  function onUpdateAccepted() {
    fill.style.transition = 'width 2s';
    fill.style.width = '95%';
    btn.textContent = tr('Rebooting...', 'Перезагрузка...');
    info.textContent = tr('Lamp rebooting...', 'Лампа перезагружается...');
    setTimeout(watchReboot, 5000);
  }
  // A non-OK /update response (503 busy / fetch_failed) means the OTA never
  // started — fail immediately instead of 30 s of futile reboot polling.
  // Rejection still falls through to onUpdateAccepted: the ESP closes the connection
  // right after responding, and some browsers surface that as a network error.
  csrfFetch('/update').then(res => {
    if (res.ok) onUpdateAccepted();
    else failOta(tr('Could not start the update. Try again.', 'Не удалось начать обновление. Попробуйте ещё раз.'));
  }, onUpdateAccepted);
}
function confirmInstall() {
  showSheet(tr('Install Update?', 'Установить обновление?'),
    tr('The lamp will reboot automatically after flashing.', 'Лампа перезагрузится автоматически после прошивки.'),
    [{label: tr('Install', 'Установить'), cls: 'primary', fn: startOta}]);
}
async function checkForUpdate() {
  const btn = $('chk');
  btn.textContent = tr('Checking...', 'Проверка...');
  btn.disabled = true;
  // The firmware fetches from GitHub inside this request and serves nothing else
  // meanwhile (15 s or more), so polls would fail 3x and raise a false offline banner.
  pausePoll();
  const ctrl = new AbortController();
  const timeout = setTimeout(() => ctrl.abort(), CHECK_TIMEOUT_MS);
  try {
    const res = await csrfFetch('/checkupdate', {signal: ctrl.signal});
    const x = await res.json();
    if (x.error) {
      btn.textContent = tr('Check failed', 'Ошибка проверки');
      btn.disabled = false;
      return;
    }
    otaStartVersion = x.current;
    otaStartBuildN = x.current_build_n | 0;
    $('vinfo').textContent = `${tr('Current: ', 'Текущая: ')}${x.current} → GitHub: ${x.latest}`;
    if (x.update_available) {
      btn.textContent = tr(...PHRASES.installUpdate);
      colorButton(btn, '#16a34a', '#4ade80');
      btn.disabled = false;
      btn.dataset.mode = 'install';
      btn.onclick = confirmInstall;
    } else if (x.latest_rolled_back) {
      $('vinfo').textContent = `${tr('Current: ', 'Текущая: ')}${x.current}. ${tr('The latest build crashed on this lamp and was rolled back, waiting for a newer one', 'Последняя сборка сбоила на этой лампе и откатана, ждём следующую')}`;
      btn.textContent = tr(...PHRASES.checkUpdate);
      btn.disabled = false;
    } else {
      btn.textContent = tr('Up to date ✓', 'Версия актуальна ✓');
      btn.style.color = '#4ade80';
      setTimeout(() => {
        btn.textContent = tr(...PHRASES.checkUpdate);
        btn.style.color = '#60a5fa';
        btn.disabled = false;
        btn.dataset.mode = '';
      }, 3000);
    }
  } catch {
    btn.textContent = tr('Network error', 'Ошибка сети');
    btn.disabled = false;
  } finally {
    clearTimeout(timeout);
    if (!otaActive) resumePoll();
  }
}
$('rwifi').onclick = confirmWifiReset;
$('chk').onclick = checkForUpdate;
