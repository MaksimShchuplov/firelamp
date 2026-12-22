const POLL_MS = 5000;
// MUST stay below POLL_MS: a rejection that settles after the next tick is swallowed
// by the seq < pollSeq guard, and pollFails would never reach 3. Without it a stalled
// TCP connection (lamp unplugged while the AP still holds the station entry) leaves
// fetch hanging for the kernel retransmit window and the offline banner never appears.
const POLL_TIMEOUT_MS = 4000;
const SLIDER_QUIET_MS = 1000;
let pollSeq = 0;
let pollTimer;
let pollPaused = false;
// The one pause/resume path for polling. OTA blocks the lamp for tens of
// seconds; a poll in that window would fail 3x and raise a false offline
// banner. pollSeq++ in pausePoll() also discards any poll already in flight.
// pollTimer is assigned ONLY here, so the interval exists exactly while polling
// is not paused — its callback needs no pause check. visibilitychange is not
// an interval and does need one (see below).
// A tap's own answer is newer than any poll still in flight: the lamp may have
// answered that poll before the tap and the reply can land after the tap's. The
// discarded poll still clears the banner on success; on failure it is ignored
// (the interval keeps ticking, so the chain is not stopped).
function invalidatePolls() {
  pollSeq++;
}
function pausePoll() {
  pollPaused = true;
  invalidatePolls();
  clearInterval(pollTimer);
}
function resumePoll() {
  clearInterval(pollTimer);
  pollPaused = false;
  pollTimer = setInterval(() => {
    if (!document.hidden) poll();
  }, POLL_MS);
}
// A response is discarded if a slider moved while the request was in flight
// (lastSliderInput changed) or within SLIDER_QUIET_MS (a poll sent inside the
// debounce): applying it would rewrite the value under the user's finger, and
// activeElement is no guard — WebKit does not focus range inputs. Gated here,
// not in applyState: /loadpreset, /reset and /settheme apply their own responses
// and must never be suppressed. A discarded response still counts as the lamp
// answering, so the offline banner logic runs first.
async function poll() {
  const seq = ++pollSeq;
  const inputAtStart = lastSliderInput;
  const ctrl = new AbortController();
  const timeout = setTimeout(() => ctrl.abort(), POLL_TIMEOUT_MS);
  try {
    const res = await fetch('/state', {signal: ctrl.signal});
    const s = await res.json();
    clearTimeout(timeout);
    pollFails = 0;
    hideOffline();
    retryPresets();
    const sliderMoved = lastSliderInput !== inputAtStart || Date.now() - lastSliderInput < SLIDER_QUIET_MS;
    if (seq < pollSeq || sliderMoved) return;
    applyState(s, true);
  } catch {
    clearTimeout(timeout);
    if (seq < pollSeq) return;
    if (++pollFails >= 3) showOffline();
  }
}
document.addEventListener('visibilitychange', () => {
  if (!document.hidden && !pollPaused) poll();
});
poll();
resumePoll();
