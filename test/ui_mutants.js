'use strict';
/**
 * Mutation check for the behavioural UI suites in test/ui/*.test.js.
 *
 * MUTANTS below re-introduces a bug that was actually fixed in these UI paths;
 * ui_mutants_hunt.json holds plausible regressions found by an adversarial
 * mutation hunt (entries marked equivalent carry a proof and are skipped).
 * The behavioural suite must FAIL against every non-equivalent mutant; a mutant
 * that survives means a regression of that bug would ship green.
 *
 * Mutants are applied in memory by ui_harness.js (UI_MUTATION env) — source
 * files are never touched. A find-string that no longer matches the source is
 * reported as STALE, never counted as killed: after a refactor, update the
 * mutant to describe the same bug against the new code.
 *
 * Equivalent mutants are not in the MUTANTS list below (the hunt file keeps its own,
 * marked and skipped). Example: dropping a pause check inside the
 * poll interval's callback — pollTimer is assigned only by resumePoll(), so the
 * interval cannot exist while paused and that check was removed as dead code.
 * A skipped equivalent is still checked for staleness: its proof is about the
 * code its find-string names, so a refactor that removes that code must update it.
 *
 * Run with:  node test/ui_mutants.js [--only <area|id-substring>] [--suite <glob>] [--full] [--verbose]
 *            (area test files first, whole suite only if the mutant survives them; --full skips the first pass)
 *            (exit 1 if any mutant survives or is stale)
 */
const { spawn } = require('node:child_process');
const os = require('node:os');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '..');

const MUTANTS = [
  { id: 'slider-reads-live-value',
    why: "the brightness debounce sent slider.value at fire time, so a poll landing mid-debounce replaced the user's value",
    file: 'js/sliders.js', find: '`${path}?v=${value}`', replace: "`${path}?v=${id === 'sb' ? slider.value : value}`" },
  { id: 'poll-no-timeout',
    why: 'bare fetch: a stalled connection never failed, so the offline banner could never fire',
    file: 'js/poll.js', find: "fetch('/state', {signal: ctrl.signal})", replace: "fetch('/state', {})" },
  { id: 'poll-timeout-exceeds-interval',
    why: 'timeout >= poll interval: the rejection lands after the next tick and the seq guard swallows it',
    file: 'js/poll.js', find: 'POLL_TIMEOUT_MS = 4000', replace: 'POLL_TIMEOUT_MS = 6000' },
  { id: 'gate-no-lastIn-snapshot',
    why: 'only the 1 s window guarded the slider: a poll in flight during a move landed >1 s later and overwrote it',
    file: 'js/poll.js', find: 'lastSliderInput !== inputAtStart || ', replace: '' },
  { id: 'gate-skips-banner-reset',
    why: 'pollFails/hideOffline only ran in applyState, so a gated response never cleared the banner',
    file: 'js/poll.js', find: "    pollFails = 0;\n    hideOffline();\n    retryPresets();", replace: '    retryPresets();' },
  { id: 'gate-removed-entirely',
    why: "no slider gate at all: any poll response rewrote the value under the user's finger",
    file: 'js/poll.js', find: 'if (seq < pollSeq || sliderMoved) return;', replace: 'if (seq < pollSeq) return;' },
  { id: 'seq-guard-removed',
    why: 'without the sequence check an older poll answering late overwrote newer state',
    file: 'js/poll.js', find: 'if (seq < pollSeq || sliderMoved) return;', replace: 'if (sliderMoved) return;' },
  { id: 'visibility-ignores-pause',
    why: 'visibilitychange polled during an OTA install and could raise a false offline banner',
    file: 'js/poll.js', find: 'if (!document.hidden && !pollPaused) poll();', replace: 'if (!document.hidden) poll();' },
  { id: 'resume-double-interval',
    why: 'resumePoll without clearInterval stacked intervals — two polls per tick, racing seq numbers',
    file: 'js/poll.js', find: "function resumePoll() {\n  clearInterval(pollTimer);\n", replace: "function resumePoll() {\n" },
  { id: 'tap-keeps-inflight-poll',
    why: 'a poll answered before an effect or theme tap but delivered after the tap restored the old state for up to 5 s',
    file: 'js/sliders.js', find: 'function tapChoice(kind, n) {\n  invalidatePolls();\n', replace: 'function tapChoice(kind, n) {\n' },
  { id: 'reset-keeps-inflight-poll',
    why: 'a poll in flight when Reset was tapped could put the pre-reset state back',
    file: 'js/sliders.js', find: 'function sendAndApply(url) {\n  invalidatePolls();\n', replace: 'function sendAndApply(url) {\n' },
  { id: 'preset-load-keeps-inflight-poll',
    why: 'a poll in flight when a preset was loaded could put the old state back over it',
    file: 'js/presets.js', find: '    invalidatePolls();\n    try {\n      const res = await csrfFetch(`/loadpreset', replace: '    try {\n      const res = await csrfFetch(`/loadpreset' },
  { id: 'choice-not-optimistic',
    why: 'effect and theme taps waited for the lamp before highlighting',
    file: 'js/sliders.js', find: "  if (kind === 'fx') paintEffect(n);\n  else paintTheme(n);\n", replace: '' },
  { id: 'choice-failure-stays',
    why: 'a failed or refused tap left the unconfirmed choice highlighted',
    file: 'js/sliders.js', find: "    if (kind === 'fx') paintEffect(confirmedFx);\n    else paintTheme(confirmedTh);\n", replace: '' },
  { id: 'choice-refusal-applied',
    why: 'an HTTP error answer was not treated as a failure',
    file: 'js/sliders.js', find: 'if (!r.ok) throw new Error(`http_${r.status}`);', replace: '' },
  { id: 'choice-old-failure-undoes-newer',
    why: 'a late failure of the first of two quick taps reverted the second',
    file: 'js/sliders.js', find: 'if (lastTap[kind] !== mine) return;', replace: '' },
  { id: 'choice-old-answer-repaints',
    why: 'a late success of the first of two quick taps flashed it over the second',
    file: 'js/sliders.js', find: 'applyState(s, false, {fx: lastTap.fx > mine, th: lastTap.th > mine});', replace: 'applyState(s, false);' },
  { id: 'choice-poll-overrides-pending',
    why: 'a poll answered while a tap was unanswered put the old choice back',
    file: 'js/state.js', find: 'const choiceHeld = fromPoll && choicePending > 0;', replace: 'const choiceHeld = false;' },
  { id: 'choice-confirmed-not-tracked',
    why: 'a refused tap went back to the screen before the tap, not to what the lamp last confirmed',
    file: 'js/state.js', find: 'function applyEffect(n) {\n  confirmedFx = n;\n', replace: 'function applyEffect(n) {\n' },
  { id: 'choice-old-answer-not-confirmed',
    why: 'the answer to an older tap did not count as confirmed, so a failure of the newer tap went back too far',
    file: 'js/state.js', find: 'if (skip && skip.fx) confirmedFx = s.fx;\n    else ', replace: 'if (skip && skip.fx) {}\n    else ' },
  { id: 'theme-via-gated-pull',
    why: 'theme tap scheduled poll(), which the slider gate could drop, instead of applying its own response',
    file: 'js/sliders.js', find: "    choicePending--;\n    applyState(s, false, {", replace: "    choicePending--;\n    poll(); void ({" },
  { id: 'choice-tap-never-times-out',
    why: 'a tap on a dead connection kept its highlight and held polls off effect and theme for the browser timeout',
    file: 'js/sliders.js', find: 'setTimeout(() => ctrl.abort(), TAP_TIMEOUT_MS)', replace: '0' },
  { id: 'reset-via-gated-pull',
    why: 'Reset scheduled poll(), which the slider gate could drop',
    file: 'js/sliders.js', find: "sendAndApply('/reset');", replace: "csrfFetch('/reset').then(poll).catch(() => {});" },
  { id: 'rolled-back-build-reads-as-up-to-date',
    why: 'the latest build crashed here and was rolled back, and the page called the lamp up to date',
    file: 'js/ota.js', find: 'x.latest_rolled_back', replace: 'false' },
  { id: 'ota-success-on-uptime-only',
    why: 'a lamp booted < 120 s ago answering with the OLD firmware after a failed flash read as success',
    file: 'js/ota.js', find: '|| (otaStartVersion && data.version === otaStartVersion)', replace: '|| false' },
  { id: 'ota-loops-forever',
    why: 'no terminal state: old firmware answering with high uptime looped "Rebooting…" forever',
    file: 'js/ota.js', find: 'if (++backOnline >= 5) failOta(tr(...UPDATE_FAILED));', replace: '' },
  { id: 'ota-refused-update-polls',
    why: 'a 503 from /update went to reboot polling for 30 s instead of failing immediately',
    file: 'js/ota.js', find: "if (res.ok) onUpdateAccepted();\n    else failOta(tr('Could not start the update. Try again.', 'Не удалось начать обновление. Попробуйте ещё раз.'));", replace: 'onUpdateAccepted();' },
  { id: 'ota-error-no-resume',
    why: 'failOta left polling paused forever',
    file: 'js/ota.js', find: "    resumePoll();\n", replace: '' },
  { id: 'lang-resets-install-label',
    why: 'language switch relabelled Install/Refresh back to "Check for Update" while the handler stayed install/reload',
    file: 'js/lang.js', find: "if (chk.dataset.mode === 'install')", replace: 'if (false)' },
  { id: 'lang-freezes-install-label',
    why: 'the first fix skipped labelled modes entirely, freezing them in the old language',
    file: 'js/lang.js', find: "if (chk.dataset.mode === 'install') chk.textContent = tr(...PHRASES.installUpdate);\n    else if (chk.dataset.mode === 'reload') chk.textContent = tr(...PHRASES.refreshPage);\n    else {", replace: "if (chk.dataset.mode) {}\n    else {" },
  { id: 'preset-double-fire',
    why: 'touchend + the synthetic click both loaded the preset',
    file: 'js/presets.js', find: 'if (!skipClick) loadOrEdit();', replace: 'loadOrEdit();' },
  { id: 'preset-no-click-handler',
    why: 'only pointer events were bound: keyboard activation did nothing',
    file: 'js/presets.js', find: "  btn.addEventListener('click', () => {\n    if (!skipClick) loadOrEdit();\n  });\n", replace: '' },
  { id: 'preset-no-touchcancel',
    why: 'with a passive touchstart the browser may end the gesture with touchcancel; the long-press timer kept running',
    file: 'js/presets.js', find: "  btn.addEventListener('touchcancel', cancelPress, {passive: true});\n", replace: '' },
  { id: 'preset-blocks-scroll',
    why: 'preventDefault on touchstart cancelled panning for the whole gesture',
    file: 'js/presets.js', find: "function startPress() {\n", replace: "function startPress(e) {\n    if (e.cancelable) e.preventDefault();\n" },
  { id: 'mqtt-hint-erased',
    why: "with no stored password the field placeholder was set to '', wiping the \"Password (optional)\" hint",
    file: 'js/lang.js', find: ": tr('Password (optional)', 'Пароль (необязательно)')", replace: ": ''" },
  { id: 'offline-banner-stays-exposed',
    why: 'the banner hides by transform, so without aria-hidden a screen reader kept reading "Lamp not responding" after recovery',
    file: 'js/ui.js', find: "  banner.setAttribute('aria-hidden', 'true');\n", replace: '' },
  { id: 'storage-unguarded',
    why: 'a throwing localStorage (Safari with cookies blocked) aborted the whole bundle at the first read, leaving a dead page',
    file: 'js/globals.js', find: "  try {\n    return localStorage.getItem(key);\n  } catch {\n    return null;\n  }\n", replace: "  return localStorage.getItem(key);\n" },
  { id: 'focus-guard-on-direct-responses',
    why: 'a slider that kept focus (desktop Safari) ignored the answer to Reset, a preset load or an effect change',
    file: 'js/state.js', find: 'const focused = holding ? document.activeElement : null;', replace: 'const focused = document.activeElement;' },
  { id: 'mqtt-save-unlocked',
    why: 'Save worked before the stored settings loaded, so a failed load plus Save overwrote the broker, user and port with blanks',
    file: 'js/mqtt.js', find: "$('mqsave').disabled = true;\n", replace: '' },
  { id: 'mqtt-help-does-not-retry',
    why: 'a failed first /getmqtt was never retried, leaving an empty form and (before the lock) a destructive Save',
    file: 'js/ui.js', find: 'loadMqtt();', replace: "  $('mcls').focus();\n" },
  { id: 'mqtt-labels-not-translated',
    why: 'MQTT placeholders, aria-labels and the help/close names stayed English for Russian users',
    file: 'js/lang.js', find: "  labelMqttFields();\n", replace: '' },
  { id: 'aria-pressed-missing',
    why: 'screen readers could not tell which theme was selected',
    file: 'js/state.js', find: 'markChoice($(`tb${i}`), i === n);', replace: "$(`tb${i}`).classList.toggle('act', i === n);" },
  { id: 'preset-save-releases-other-slot',
    why: "a slow answer for one slot cleared editingSlot, so the next slot's Save silently did nothing",
    file: 'js/presets.js', find: 'if (editingSlot === slot && editSeq === seq) editingSlot = -1;', replace: 'editingSlot = -1;' },
  { id: 'preset-save-no-refetch-on-failure',
    why: 'after an aborted or failed save the list kept showing "+" for a slot the lamp had actually saved',
    file: 'js/presets.js', find: "}).catch(() => {\n    clearTimeout(timeout);\n    release();\n    loadPresets();", replace: "}).catch(() => {\n    clearTimeout(timeout);\n    release();" },
  { id: 'preset-import-live-fallback',
    why: "imported presets missing a key took the LIVE value (an old export got today's effect) instead of the default",
    file: 'js/presets.js', find: "url += '&imp=1';", replace: '' },
  { id: 'preset-import-blank-name',
    why: 'a whitespace-only name imported as a filled slot with an empty label',
    file: 'js/presets.js', find: 'const name = String(pr.name).trim();', replace: 'const name = String(pr.name);' },
  { id: 'mqtt-load-no-timeout',
    why: 'a hung /getmqtt left mqttLoading set forever: Help could not retry and Save stayed locked until a reload',
    file: 'js/mqtt.js', find: "fetch('/getmqtt', {signal: ctrl.signal})", replace: "fetch('/getmqtt')" },
  { id: 'preset-save-ignores-edit-token',
    why: 'an aborted save for slot N cleared the pending state of a newer edit of the same slot N',
    file: 'js/presets.js', find: 'if (editingSlot === slot && editSeq === seq)', replace: 'if (editingSlot === slot)' },
  { id: 'focus-guard-holds-direct-responses',
    why: 'with the time bound but not fromPoll, Reset or a preset load right after a slider move skipped the focused slider',
    file: 'js/state.js', find: 'const holding = fromPoll && ', replace: 'const holding = ' },
  { id: 'focus-guard-unbounded',
    why: 'a slider left focused (Chrome, Firefox) ignored every poll, hiding MQTT OFF or another phone until a click elsewhere',
    file: 'js/state.js', find: ' && Date.now() - lastSliderInput < FOCUS_HOLD_MS', replace: '' },
  { id: 'ota-success-needs-offline',
    why: 'success needed a failed probe and uptime < 120 s: a page iOS suspended through the reboot reported a good update as failed',
    file: 'js/ota.js', find: 'if (!isNewImage(data)) {', replace: 'if (true) {' },
  { id: 'ota-same-sha-rebuild-failed',
    why: 'a dispatched rebuild of the running commit keeps the SHA; without build_n its successful flash read as "Update failed"',
    file: 'js/ota.js', find: 'return otaStartBuildN > 0 && data.build_n > 0 && data.build_n !== otaStartBuildN;', replace: 'return false;' },
  { id: 'ota-check-keeps-polling',
    why: 'polls kept running while the lamp was blocked fetching from GitHub, raising a false "Lamp not responding" banner',
    file: 'js/ota.js', find: '  pausePoll();\n  const ctrl', replace: '  const ctrl' },
  { id: 'ota-check-no-resume',
    why: 'polling paused for the check never resumed',
    file: 'js/ota.js', find: '    if (!otaActive) resumePoll();\n', replace: '' },
  { id: 'ota-check-no-timeout',
    why: 'a check that never answered left polling paused for good, with no offline banner',
    file: 'js/ota.js', find: "csrfFetch('/checkupdate', {signal: ctrl.signal})", replace: "csrfFetch('/checkupdate')" },
  { id: 'ota-check-timeout-below-firmware-chain',
    why: 'a 60 s bound aborted checks the firmware was still answering: its lookup, asset GET and direct fallback chain runs past 75 s',
    file: 'js/ota.js', find: 'const CHECK_TIMEOUT_MS = 120000;', replace: 'const CHECK_TIMEOUT_MS = 60000;' },
  { id: 'preset-list-never-retried',
    why: 'a failed first /getpresets was never retried: every slot showed "+" and a tap opened Save over a stored preset',
    file: 'js/poll.js', find: '    retryPresets();\n    const sliderMoved', replace: '    const sliderMoved' },
  { id: 'preset-edit-before-list-loaded',
    why: 'with the list never loaded, tapping a filled slot opened Save prefilled "Preset N" and overwrote it',
    file: 'js/presets.js', find: 'if (!await loadPresets() || presets[slot]?.name) return;', replace: 'if (presetsLoaded && (!await loadPresets() || presets[slot]?.name)) return;' },
  { id: 'preset-stale-empty-no-refetch',
    why: 'a loaded list was trusted: a slot another phone had filled since still showed "+", and Save overwrote it',
    file: 'js/presets.js', find: 'if (!await loadPresets() || presets[slot]?.name) return;', replace: 'if (!presetsLoaded) { retryPresets(); return; }' },
  { id: 'preset-edit-on-failed-refetch',
    why: 'a failed refetch still opened Save on the stale "+"',
    file: 'js/presets.js', find: 'if (!await loadPresets() || presets[slot]?.name) return;', replace: 'await loadPresets();\n  if (presets[slot]?.name) return;' },
  { id: 'preset-edit-on-filled-refetch',
    why: 'the refetch ran but its answer was ignored: Save opened over the slot it showed filled',
    file: 'js/presets.js', find: 'if (!await loadPresets() || presets[slot]?.name) return;', replace: 'if (!await loadPresets()) return;' },
  { id: 'preset-load-error-status-counts',
    why: 'an error status from /getpresets counted as a fresh list, so Save opened on a stale "+"',
    file: 'js/presets.js', find: "    if (!r.ok) throw new Error(`http_${r.status}`);\n    return r.json();", replace: '    return r.json();' },
  { id: 'preset-retry-duplicates',
    why: 'the retry ignored a request in flight, so a slow first load was fetched twice at boot',
    file: 'js/presets.js', find: '!presetsLoaded && !presetsInFlight', replace: '!presetsLoaded' },
  { id: 'preset-load-no-timeout',
    why: 'a hung /getpresets stayed in flight forever and blocked every retry',
    file: 'js/presets.js', find: "fetch('/getpresets', {signal: ctrl.signal})", replace: "fetch('/getpresets')" },
  { id: 'mqtt-password-trimmed',
    why: 'a broker password with a leading or trailing space was saved without it',
    file: 'js/mqtt.js', find: "p: $('mqp').value,", replace: "p: $('mqp').value.trim()," },
  { id: 'mqtt-new-broker-hint-missing',
    why: 'the lamp drops the saved password when the broker address or port changes; the field went on saying "Saved"',
    file: 'js/lang.js', find: 'const savedHint = mqttBrokerEdited\n', replace: 'const savedHint = false\n' },
  { id: 'mqtt-broker-edit-not-watched',
    why: 'the new-broker password hint appeared only after a language switch, not while the address was being typed',
    file: 'js/mqtt.js', find: "$('mqip').addEventListener('input', noteMqttBrokerEdit);\n", replace: '' },
  { id: 'mqtt-port-edit-not-watched',
    why: 'a changed port drops the saved password just as a changed address does, but did not change the hint',
    file: 'js/mqtt.js', find: " || mqttPortOf($('mqpt').value) !== mqttStoredBroker.pt", replace: '' },
  { id: 'mqtt-hint-baseline-not-reloaded',
    why: 'after a save the hint kept comparing with the broker loaded at page start, so the stored broker read as new',
    file: 'js/mqtt.js', find: "    mqttStoredBroker = {ip: x.ip || '', pt: mqttPortOf(x.pt)};\n", replace: "    mqttStoredBroker = mqttStoredBroker || {ip: x.ip || '', pt: mqttPortOf(x.pt)};\n" },
  { id: 'mqtt-save-no-reload',
    why: 'after Save the form kept the typed topic/port, not what the lamp stored after rewriting them',
    file: 'js/mqtt.js', find: '      mqttLoaded = false;\n      await loadMqtt();\n', replace: '' },
];

// Optional second list: plausible regressions found by an adversarial mutation hunt.
const HUNT_FILE = path.join(__dirname, 'ui_mutants_hunt.json');
const HUNT = (fs.existsSync(HUNT_FILE) ? require(HUNT_FILE) : []).map(m => Object.assign({ hunted: true }, m));

function sourceHas(m) {
  return fs.readFileSync(path.join(ROOT, 'ui', m.file), 'utf-8').includes(m.find);
}

let SUITE = 'test/ui/*.test.js';

// Cheap first pass: the test files of the area a mutant belongs to. A mutant that
// survives them is rerun against the whole suite, so verdicts do not change.
const FILE_AREA = {
  'js/poll.js': ['state', 'core'], 'js/state.js': ['state', 'sliders-globals'],
  'js/sliders.js': ['sliders-globals', 'state'], 'js/ota.js': ['ota'],
  'js/presets.js': ['presets'], 'js/lang.js': ['lang-mqtt', 'sheet-desc'],
  'js/mqtt.js': ['lang-mqtt'], 'js/ui.js': ['core', 'sheet-desc'], 'js/globals.js': ['core'],
};

function areaFiles(m) {
  const names = m.area && fs.existsSync(path.join(ROOT, 'test/ui', `${m.area}.test.js`)) ? [m.area] : (FILE_AREA[m.file] || []);
  return names.map(n => `test/ui/${n}.test.js`).filter(f => {
    if (fs.existsSync(path.join(ROOT, f))) return true;
    throw new Error(`FILE_AREA names a missing test file: ${f}`);
  });
}

function runSuite(m, suite = SUITE) {
  return new Promise(resolve => {
    const env = Object.assign({}, process.env);
    if (m) env.UI_MUTATION = JSON.stringify(m); else delete env.UI_MUTATION;
    // A reporter set through NODE_OPTIONS would clash with the explicit one below.
    if (env.NODE_OPTIONS) env.NODE_OPTIONS = env.NODE_OPTIONS.split(/\s+/).filter(o => !/^--test-reporter/.test(o)).join(' ');
    // The verdicts below parse TAP ('# pass N', '# fail N', 'not ok'). Ask for it
    // explicitly: the default reporter for a non-TTY changed to 'spec' on the CI
    // runner's newer Node, the baseline then looked red, and a missing '# fail'
    // line would have counted every mutant as survived.
    const child = spawn(process.execPath, ['--test', '--test-reporter=tap', ...[].concat(suite)], { cwd: ROOT, env });
    let out = '';
    child.stdout.on('data', d => { out += d; });
    child.stderr.on('data', d => { out += d; });
    child.on('close', () => resolve(out));
  });
}

async function main() {
  const args = process.argv.slice(2);
  const only = args.includes('--only') ? args[args.indexOf('--only') + 1] : null;
  const verbose = args.includes('--verbose');
  const fullOnly = args.includes('--full');
  if (args.includes('--suite')) SUITE = args[args.indexOf('--suite') + 1];

  // Baseline: the suite must be green on unmutated code, or every "kill" below
  // would just be the pre-existing failure.
  const base = await runSuite(null);
  const baseFail = ((base.match(/^# fail (\d+)/m) || [0, '1'])[1]) | 0;
  if (baseFail > 0 || !/^# pass \d+/m.test(base)) {
    console.log(`BASELINE RED — ${SUITE} fails on unmutated code; fix that first:\n` +
      [...base.matchAll(/^\s*not ok \d+ - (.+)$/gm)].map(x => '  ' + x[1]).join('\n'));
    process.exit(2);
  }
  const all = MUTANTS.concat(HUNT).filter(m => !only || m.id.includes(only) || (m.area || '') === only);
  const equivalent = all.filter(m => m.equivalent);
  const live = all.filter(m => !m.equivalent);
  // Equivalents are not run, so nothing else would notice their find-string going
  // stale; one did, unnoticed, until the ui/js rewrite re-targeted every mutant.
  const staleEquivalent = equivalent.filter(m => !sourceHas(m));

  const results = new Array(live.length);
  let next = 0;
  const workers = Math.max(2, Math.min(8, os.cpus().length - 1));
  await Promise.all(Array.from({ length: workers }, async () => {
    for (;;) {
      const i = next++;
      if (i >= live.length) return;
      const m = live[i];
      if (!sourceHas(m)) { results[i] = { m, status: 'STALE', note: `find-string no longer in ui/${m.file}` }; continue; }
      // Killed if either run fails; STALE and a missing summary are judged on the run that produced them.
      const judge = o => {
        if (/UI_MUTATION #\d+/.test(o)) return { stale: 'harness rejected the mutation' };
        const tally = o.match(/^# fail (\d+)/m);
        if (!tally) return { stale: 'no TAP summary in the test output — runner/reporter mismatch' };
        return { failed: tally[1] | 0 };
      };
      const first = areaFiles(m);
      let out = first.length && !fullOnly ? await runSuite(m, first) : null;
      let v = out && judge(out);
      if (!v || (!v.stale && v.failed === 0)) { out = await runSuite(m); v = judge(out); }
      if (v.stale) { results[i] = { m, status: 'STALE', note: v.stale }; continue; }
      const failed = v.failed;
      const names = [...out.matchAll(/^\s*not ok \d+ - (.+)$/gm)].map(x => x[1])
        .filter(n => !/\.test\.js$/.test(n) && !/^(poll lifecycle|sliders|OTA|preset|shipped)/.test(n));
      results[i] = failed > 0 ? { m, status: 'killed', note: names.slice(0, 2).join('; ') } : { m, status: 'SURVIVED', note: m.why };
    }
  }));

  let survived = 0, stale = staleEquivalent.length;
  for (const m of staleEquivalent) console.log(`STALE     ${m.id} — equivalent, but its find-string is no longer in ui/${m.file}`);
  for (const r of results) {
    if (r.status === 'SURVIVED') survived++;
    if (r.status === 'STALE') stale++;
    if (r.status !== 'killed' || verbose)
      console.log(`${r.status.padEnd(9)} ${r.m.id}${r.status === 'killed' ? '  (' + r.note + ')' : ' — ' + String(r.note).slice(0, 160)}`);
  }
  const hist = results.filter(r => !r.m.hunted), hunt = results.filter(r => r.m.hunted);
  const k = rs => rs.filter(r => r.status === 'killed').length;
  console.log(`\nhistorical ${k(hist)}/${hist.length} killed · hunted ${k(hunt)}/${hunt.length} killed · ` +
              `${survived} survived · ${stale} stale · ${equivalent.length} documented-equivalent skipped`);
  process.exit(survived || stale ? 1 : 0);
}
main();
