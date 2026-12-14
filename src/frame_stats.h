#pragma once
#include <stdint.h>
#include "config.h"

// Frame-timing statistics behind /debug, and the order in which a rendered frame
// goes to the strip (header-only, unit-tested). The state belongs to LEDTask
// alone; main.cpp publishes the results to Core 1. ShowTask only hands its two
// timestamps back.

constexpr uint32_t US_PER_SECOND = 1000000;
constexpr uint32_t US_EMA_MAX    = UINT32_MAX >> FRAME_EMA_SHIFT;
constexpr uint8_t  FRAME_FX_NONE = FX_COUNT;

// The accumulator holds the average << FRAME_EMA_SHIFT. The usual integer form
// `ema += (x - ema) >> shift` stalls up to 2^shift - 1 short of a steady input;
// this one settles on it exactly. An accumulator of 0 means "no sample yet", so
// the first sample becomes the average instead of being approached from zero.
inline uint32_t usEmaAdd(uint32_t acc, uint32_t us) {
    if (us > US_EMA_MAX) us = US_EMA_MAX;
    if (acc == 0) return us << FRAME_EMA_SHIFT;
    return acc - (acc >> FRAME_EMA_SHIFT) + us;
}

inline uint32_t usEmaValue(uint32_t acc) { return acc >> FRAME_EMA_SHIFT; }

inline uint32_t fpsTenths(uint32_t frameUs) {
    return frameUs ? (10 * US_PER_SECOND + frameUs / 2) / frameUs : 0;
}

// Which per-effect average a frame counts toward. The boot bar, the OTA bar and
// the pre-restart blank are not effects: they cost a few microseconds and would
// drag down the average of whichever effect happens to be selected under them.
inline uint8_t frameFxSlot(bool overlay, uint8_t fx) {
    return (overlay || fx >= FX_COUNT) ? FRAME_FX_NONE : fx;
}

// Whether LEDTask may go on to render the next frame while this one is still
// being sent. Only for the effects that move by elapsed time: either fire
// advances one step per frame, so its period has to stay render + show, and a
// bar or the pre-restart blank must be on the strip before anything else happens.
inline bool frameOverlapsShow(uint8_t fxSlot) {
    return fxSlot < FX_COUNT && fxSlot != FX_FIRE && fxSlot != FX_FIRE_TONGUES;
}

// How many black frames in a row have been sent completely: what LEDTask's answer
// to blankStripForRestart() rests on (BLANK_ACK_FRAMES, config.h).
inline uint8_t blackFrameRun(uint8_t run, bool sentBlack) {
    if (!sentBlack) return 0;
    return run < BLANK_ACK_FRAMES ? (uint8_t)(run + 1) : run;
}

// A rendered frame's way to the strip. LEDTask calls send() once per frame;
// `Port` is the hardware side (StripPort in main.cpp), a recording one in the
// native tests.
//
// After setup() exactly one task at a time calls into FastLED: ShowTask for a
// frame that overlaps (LEDTask renders the next one during its show), LEDTask
// itself for every other one, a serial frame, and only when no ShowTask frame is
// outstanding: it has awaited it first. ledsOut[] follows the same rule.
//
// A serial frame is shown the way it was before there was a ShowTask: no
// notification, no task switch, no semaphore; it costs the copy into ledsOut[]
// and the timing of the show, ~10 µs together (estimated). The fire's period is render + show rounded up to the 1 ms tick, so
// whatever is added between the two can push a frame past a tick: 1 ms more in
// 25, a slower fire.
struct FrameHandOff {
    template <typename Port>
    void send(Port &port, uint8_t fxSlot) {
        const bool afterOverlap = inFlight;
        if (inFlight) port.awaitShowTask();
        inFlight = false;
        port.copyFrame();
        bool sentBlack = false;
        if (frameOverlapsShow(fxSlot)) {
            port.showInShowTask(afterOverlap);
            inFlight = true;
        } else {
            // The frame before this one was ready the moment its show ended,
            // and so can this one be: the strip still needs its quiet line.
            // After a serial frame there is the tick delay and a render.
            if (afterOverlap) port.keepLatchGap();
            port.showHere();
            // Only a frame sent to the end counts toward the restart blank, so
            // an overlapped one, still in flight when send() returns, breaks
            // the run.
            sentBlack = port.sentBlack();
        }
        blackRun = blackFrameRun(blackRun, sentBlack);
        if (blackRun >= BLANK_ACK_FRAMES) port.acknowledgeBlank();
    }

private:
    bool    inFlight = false;   // ShowTask has a frame that has not been awaited yet
    uint8_t blackRun = 0;       // blackFrameRun()
};

struct FrameStats {
    // Render and show are fed separately because they overlap for the effects
    // above: a frame's show is still running while the next frame renders. All
    // arguments are micros() readings. Only their unsigned differences are
    // used, which stay right across the 71.6-minute wrap of micros().
    void addRender(uint8_t fxSlot, uint32_t start, uint32_t rendered) {
        const uint32_t render = rendered - start;
        renderAcc = usEmaAdd(renderAcc, render);
        if (fxSlot < FX_COUNT) fxAcc[fxSlot] = usEmaAdd(fxAcc[fxSlot], render);

        // Two buckets rather than a decaying maximum: the reported peak is a
        // frame that really happened, and it is gone for good once it is two
        // buckets old.
        if (render > peakNow) peakNow = render;
        if (++peakFrames >= FRAME_PEAK_WINDOW) {
            peakPrev   = peakNow;
            peakNow    = 0;
            peakFrames = 0;
        }
    }

    // The frame period is show start to show start: what the strip sees, with
    // or without the overlap.
    void addShow(uint32_t start, uint32_t shown) {
        showAcc = usEmaAdd(showAcc, shown - start);
        if (started) frameAcc = usEmaAdd(frameAcc, start - lastStart);
        lastStart = start;
        started   = true;
    }

    uint32_t renderUs() const             { return usEmaValue(renderAcc); }
    uint32_t showUs() const               { return usEmaValue(showAcc); }
    uint32_t frameUs() const              { return usEmaValue(frameAcc); }
    uint32_t renderUsFx(uint8_t fx) const { return usEmaValue(fxAcc[fx]); }
    uint32_t renderPeakUs() const         { return peakNow > peakPrev ? peakNow : peakPrev; }

private:
    uint32_t renderAcc = 0, showAcc = 0, frameAcc = 0;
    uint32_t fxAcc[FX_COUNT] = {};
    uint32_t peakNow = 0, peakPrev = 0;
    uint32_t lastStart = 0;
    uint16_t peakFrames = 0;
    bool     started = false;
};
