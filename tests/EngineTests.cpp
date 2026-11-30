#include "DelayEngine.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <vector>

using namespace leday;

// Replacing global new/delete lets the tests prove the audio path never allocates.
std::atomic<int>  gAllocs { 0 };
std::atomic<bool> gTrackAllocs { false };

void* operator new (std::size_t n)
{
    if (gTrackAllocs.load (std::memory_order_relaxed)) gAllocs.fetch_add (1, std::memory_order_relaxed);
    if (void* p = std::malloc (n != 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

namespace
{
int failures = 0;
int checks = 0;
const char* currentTest = "";

void check (bool ok, const char* what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("  FAIL [%s] %s\n", currentTest, what);
    }
}

void checkNear (double a, double b, double tol, const char* what)
{
    ++checks;
    if (! (std::abs (a - b) <= tol))
    {
        ++failures;
        std::printf ("  FAIL [%s] %s (%.6f vs %.6f, tol %.6f)\n", currentTest, what, a, b, tol);
    }
}

constexpr double kSr = 48000.0;
constexpr int    kBlock = 512;

struct Rig
{
    DelayEngine engine;
    DelayEngine::Settings s;
    std::vector<float> left, right;
    int written = 0;

    Rig()
    {
        s.tapeSaturation = false; // baseline tests use the original feedback timing
        s.timeMode = TimeMode::Regrid;
        s.dry = 0.0f;
        s.wet = 1.0f;
        s.feedback = 0.5f;
        s.timeMs = 100.0;
        engine.setSettings (s);
        engine.prepare (kSr, kBlock, 2);
    }

    void apply() { engine.setSettings (s); }

    int inputIndex = 0;

    /** Runs `numSamples` through the engine. The index handed to `input` continues across
        calls, so staged tests do not splice their own signal at every stage boundary. */
    void run (int numSamples, const std::function<float (int)>& input)
    {
        juce::AudioBuffer<float> buf (2, kBlock);
        int done = 0;
        while (done < numSamples)
        {
            const int nb = juce::jmin (kBlock, numSamples - done);
            buf.setSize (2, nb, false, false, true);
            for (int i = 0; i < nb; ++i)
            {
                const float x = input (inputIndex++);
                buf.setSample (0, i, x);
                buf.setSample (1, i, x);
            }
            engine.setSettings (s);
            engine.process (buf);
            for (int i = 0; i < nb; ++i)
            {
                left.push_back (buf.getSample (0, i));
                right.push_back (buf.getSample (1, i));
            }
            done += nb;
        }
        written = (int) left.size();
    }

    void runSilence (int numSamples) { run (numSamples, [] (int) { return 0.0f; }); }

    float peak (int from, int to) const
    {
        float p = 0.0f;
        for (int i = juce::jmax (0, from); i < juce::jmin ((int) left.size(), to); ++i)
            p = juce::jmax (p, std::abs (left[(size_t) i]));
        return p;
    }

    int firstNonZero (int from, int to, float thresh = 1.0e-6f) const
    {
        for (int i = juce::jmax (0, from); i < juce::jmin ((int) left.size(), to); ++i)
            if (std::abs (left[(size_t) i]) > thresh) return i;
        return -1;
    }

    int peakIndex (int from, int to) const
    {
        int best = -1;
        float p = 0.0f;
        for (int i = juce::jmax (0, from); i < juce::jmin ((int) left.size(), to); ++i)
            if (std::abs (left[(size_t) i]) > p) { p = std::abs (left[(size_t) i]); best = i; }
        return best;
    }

    double maxStep (int from, int to) const
    {
        double m = 0.0;
        for (int i = juce::jmax (1, from); i < juce::jmin ((int) left.size(), to); ++i)
            m = juce::jmax (m, (double) std::abs (left[(size_t) i] - left[(size_t) i - 1]));
        return m;
    }

    bool allFinite() const
    {
        for (float v : left) if (! std::isfinite (v)) return false;
        return true;
    }
};

void test (const char* name, const std::function<void()>& body)
{
    currentTest = name;
    const int before = failures;
    body();
    std::printf ("%s %s\n", failures == before ? "ok  " : "FAIL", name);
}

//==============================================================================
void testUnityDelay()
{
    Rig r;
    r.s.speed = 1.0;
    r.s.feedback = 0.0f;
    r.s.timeMs = 100.0;
    r.apply();

    const int T = (int) std::round (0.1 * kSr);
    r.run (T, [] (int i) { return i == 100 ? 1.0f : 0.0f; });
    r.runSilence (T * 3);

    const int hit = r.firstNonZero (T / 2, T * 3);
    check (hit >= 0, "impulse repeats");
    checkNear (hit, T + 100, 2.0, "delayed by exactly T");
    checkNear (r.peak (T, T * 2), 1.0f, 0.02, "unity gain at fb 0 wet 1");
    check (r.peak (T * 2, T * 3) < 1.0e-5f, "no second repeat at fb 0");
}

void testRawSpeedUp()
{
    Rig r;
    r.s.speed = 2.0;
    r.s.feedback = 1.0f;
    r.s.timeMs = 100.0;
    r.apply();

    const int T = (int) std::round (0.1 * kSr);
    r.run (T, [T] (int i) { return i == T / 2 ? 1.0f : 0.0f; });
    r.runSilence (T * 5);

    // rep k starts at kT and the event lands at T/2 / 2^k inside it
    for (int k = 1; k <= 3; ++k)
    {
        const int hit = r.peakIndex (k * T + 1, (k + 1) * T);
        const int expected = k * T + (T / 2) / (1 << k);
        check (hit >= 0, "repetition present");
        if (hit >= 0) checkNear (hit, expected, 4.0, "raw r=2 compresses toward the boundary");
    }
}

void testStableConstantDuration()
{
    Rig r;
    r.s.speed = 2.0;
    r.s.fbType = FbType::Stable;
    r.s.feedback = 1.0f;
    r.s.timeMs = 100.0;
    r.apply();

    const int T = (int) std::round (0.1 * kSr);
    r.run (T, [T] (int i) { return i == T / 2 ? 1.0f : 0.0f; });
    r.runSilence (T * 5);

    // every repetition plays the same buffer at the same rate: same offset every time
    const int expected = T / 2 / 2;
    for (int k = 1; k <= 3; ++k)
    {
        const int hit = r.peakIndex (k * T + 1, (k + 1) * T);
        check (hit >= 0, "repetition present");
        if (hit >= 0) checkNear (hit - k * T, expected, 4.0, "stable keeps the same offset");
    }
}

void testSlowOverlap()
{
    Rig r;
    r.s.speed = 0.5;
    r.s.feedback = 1.0f;
    r.s.timeMs = 100.0;
    r.apply();

    const int T = (int) std::round (0.1 * kSr);
    r.run (T, [] (int) { return 0.3f; });          // one period of DC
    r.runSilence (T * 6);

    // rep 1 lasts 2T, so it is still sounding when rep 2 starts at 2T
    check (r.peak (T * 2 + 100, T * 2 + 1000) > 0.05f, "repeats overlap at r < 1");
    check (r.engine.maxConcurrentVoices() >= 2, "two voices sound at once");
    check (r.allFinite(), "finite");
}

void testVoiceAndBufferLimits()
{
    Rig r;
    r.s.speed = 0.25;
    r.s.feedback = 0.9f;
    r.s.timeMs = 60.0;
    r.apply();

    r.run ((int) (kSr * 20), [] (int i) { return 0.2f * std::sin ((float) i * 0.01f); });

    check (r.engine.maxConcurrentVoices() <= kMaxVoices, "voice count never exceeds kMaxVoices");
    check (! r.engine.readOverrun(), "no read past written length");
    check (r.allFinite(), "finite over 20 s at 0.25x");
}

void testSpeedSweep()
{
    Rig r;
    r.s.feedback = 0.9f;
    r.s.timeMs = 250.0;
    r.s.speed = 0.25;
    r.apply();

    r.run ((int) (kSr * 2), [] (int i) { return 0.3f * std::sin ((float) i * 0.02f); });

    // sweep 0.25 -> 4 over 4 seconds
    const int sweepLen = (int) (kSr * 4);
    const int base = r.written;
    for (int done = 0; done < sweepLen; done += kBlock)
    {
        const double p = (double) done / sweepLen;
        r.s.speed = std::pow (2.0, -2.0 + 4.0 * p);
        r.apply();
        r.run (juce::jmin (kBlock, sweepLen - done),
               [] (int i) { return 0.3f * std::sin ((float) i * 0.02f); });
    }

    check (r.allFinite(), "no NaN after a 0.25 -> 4 sweep");
    check (r.engine.maxConcurrentVoices() <= kMaxVoices, "voice pool respected during the sweep");

    // no step discontinuity beyond what the signal itself can produce
    float maxStep = 0.0f;
    for (size_t i = (size_t) base + 1; i < r.left.size(); ++i)
        maxStep = juce::jmax (maxStep, std::abs (r.left[i] - r.left[i - 1]));
    check (maxStep < 1.0f, "smoothed sweep produces no click-sized step");
}

void testRegridShrink()
{
    Rig r;
    r.s.timeMs = 20000.0;
    r.s.feedback = 0.9f;
    r.s.timeMode = TimeMode::Regrid;
    r.apply();

    r.run ((int) (kSr * 1.0), [] (int i) { return 0.3f * std::sin ((float) i * 0.01f); });

    r.s.timeMs = 200.0;
    r.apply();
    const int before = r.written;
    r.run ((int) (kSr * 2.0), [] (int i) { return 0.3f * std::sin ((float) i * 0.01f); });

    // a boundary must have happened within one new period (200 ms)
    checkNear (r.engine.getEffectiveTimeSamples(), 0.2 * kSr, 1.0, "regrid snaps T immediately");
    check (r.engine.getActiveVoices() > 0, "repetitions arrive on the new grid");
    check (r.peak (before, r.written) < 8.0f, "output stays bounded after a big shrink");
    check (r.allFinite(), "finite after regrid shrink");
}

void testBendGlide()
{
    Rig r;
    r.s.timeMs = 20000.0;
    r.s.timeMode = TimeMode::Regrid;   // snap to 20 s first
    r.s.feedback = 0.5f;
    r.apply();
    r.run (kBlock, [] (int) { return 0.0f; });

    r.s.timeMode = TimeMode::Bend;
    r.s.timeMs = 200.0;
    r.apply();

    const double start = r.engine.getEffectiveTimeSamples();
    double minM = 10.0, maxM = -10.0;
    int samples = 0;
    const int limit = (int) (kSr * 10);
    while (samples < limit && r.engine.getEffectiveTimeSamples() > 0.2 * kSr + 1.0)
    {
        r.run (kBlock, [] (int) { return 0.0f; });
        samples += kBlock;
        minM = juce::jmin (minM, r.engine.getBendFactor());
        maxM = juce::jmax (maxM, r.engine.getBendFactor());
    }

    const double expected = (start - 0.2 * kSr) / kBendDown;
    checkNear (samples / kSr, expected / kSr, 0.3, "20 s -> 200 ms glides in ~6.6-6.8 s");
    check (minM >= 0.25 - 1.0e-9, "bend factor >= 0.25");
    check (maxM <= 4.0 + 1.0e-9, "bend factor <= 4");

    r.run (kBlock * 4, [] (int) { return 0.0f; });
    checkNear (r.engine.getBendFactor(), 1.0, 1.0e-9, "bend returns to exactly 1 when settled");
}

// A mouse drag arrives as a staircase of per-block parameter steps. BEND must turn that
// into one continuous glide, not a burst of full-rate slew per step separated by unity.
void testBendDrag()
{
    Rig r;
    r.s.timeMs = 500.0;
    r.s.timeMode = TimeMode::Bend;
    r.s.speed = 1.0;
    r.s.feedback = 0.5f;
    r.apply();
    r.run ((int) kSr, [] (int i) { return 0.3f * std::sin ((float) i * 0.05f); });

    // 500 -> 400 ms over one second: a 0.1 s move per 1 s of audio, so the honest doppler
    // is m = 1.1. Anything near the 4x rate limit is the staircase leaking through.
    const int chunk = 8;
    const int perStep = kBlock / chunk;
    const int steps = (int) (kSr / kBlock);
    double minM = 10.0, maxM = -10.0;

    for (int k = 1; k <= steps; ++k)
    {
        r.s.timeMs = 500.0 - 100.0 * k / steps;
        r.apply();
        for (int c = 0; c < perStep; ++c)
        {
            r.run (chunk, [] (int i) { return 0.3f * std::sin ((float) i * 0.05f); });
            minM = juce::jmin (minM, r.engine.getBendFactor());
            maxM = juce::jmax (maxM, r.engine.getBendFactor());
        }
    }

    check (maxM <= 1.15, "a slow drag bends at the drag rate, not the rate limit");
    check (minM >= 0.99, "and never lurches back the other way");
    check (r.allFinite(), "finite through the drag");

    r.run ((int) (kSr * 0.5), [] (int i) { return 0.3f * std::sin ((float) i * 0.05f); });
    checkNear (r.engine.getBendFactor(), 1.0, 1.0e-9, "settles back to unity after the drag");
    checkNear (r.engine.getEffectiveTimeSamples(), 0.4 * kSr, 1.0, "and lands on the new time");
}

void testDeadband()
{
    Rig r;
    r.s.speed = 1.0;
    r.s.feedback = 0.0f;
    r.s.timeMs = 500.0;
    r.s.dry = 0.0f;
    r.s.wet = 1.0f;
    r.apply();

    // flat automation lane with float jitter: the unity bypass must stay engaged, so a
    // constant input comes back out constant, with no dip at the repetition boundary.
    int block = 0;
    const int T = (int) std::round (0.5 * kSr);
    const int total = T * 8;
    for (int done = 0; done < total; done += kBlock)
    {
        r.s.timeMs = 500.0 + ((block++ % 2) ? 1.0e-5 : -1.0e-5);
        r.apply();
        r.run (juce::jmin (kBlock, total - done), [] (int) { return 0.5f; });
    }

    // measure well past the forceFade window that the initial time latch opens
    float lo = 10.0f, hi = -10.0f;
    for (int i = T * 5; i < T * 7; ++i)
    {
        lo = juce::jmin (lo, r.left[(size_t) i]);
        hi = juce::jmax (hi, r.left[(size_t) i]);
    }
    checkNear (hi - lo, 0.0, 1.0e-4, "no periodic dip under jittered automation at speed 1");
    checkNear (hi, 0.5, 1.0e-4, "and the level is right");
}

void testTailTracksTime()
{
    Rig r;
    r.s.timeMs = 500.0;
    r.apply();
    r.run (kBlock, [] (int) { return 0.0f; });
    checkNear (r.engine.getTailSeconds(), 10.0 * 4.0 * 0.5, 0.01, "tail = 10 x Dmax");

    r.s.timeMs = 20000.0;
    r.apply();
    r.run (kBlock, [] (int) { return 0.0f; });
    checkNear (r.engine.getTailSeconds(), 10.0 * kMaxRepSeconds, 0.01, "tail clamps at kMaxRepSeconds");
}

void testSoftClip()
{
    // transparent below the threshold, monotonic and continuous above it
    for (float x = -0.5f; x <= 0.5f; x += 0.01f)
        checkNear (softClip (x, true), x, 1.0e-6, "transparent below -6 dBFS");

    float prev = softClip (-8.0f, true);
    for (float x = -8.0f; x <= 8.0f; x += 0.001f)
    {
        const float y = softClip (x, true);
        check (y >= prev - 1.0e-6f, "monotonic");
        prev = y;
    }
    checkNear (softClip (1.0f, true), 0.8808f, 0.001, "0 dBFS peak comes out at 0.88 (-1.1 dB)");
    check (softClip (1.0e30f, true) <= kSafetyClamp, "clipped output bounded");
    check (softClip (1.0e30f, false) <= kSafetyClamp, "safety clamp holds with clip off");
    check (std::isfinite (softClip (1.0e30f, false)), "no inf reaches the bus");

    // the shape has to hold at every threshold the knob can reach, not just the default
    for (float t : { 0.0158f, 0.1f, kClipThreshold, 0.891f })
    {
        for (float x = -t; x <= t; x += t * 0.05f)
            checkNear (softClip (x, true, t), x, 1.0e-6, "transparent below the threshold");

        float p = softClip (-8.0f, true, t);
        for (float x = -8.0f; x <= 8.0f; x += 0.002f)
        {
            const float y = softClip (x, true, t);
            check (y >= p - 1.0e-6f, "monotonic at any threshold");
            p = y;
        }

        check (softClip (1.0e6f, true, t) <= kClipCeiling + 1.0e-4f, "asymptotes to the ceiling");

        const float d = 1.0e-4f;
        const float below = (softClip (t - d, true, t) - softClip (t - 2 * d, true, t)) / d;
        const float above = (softClip (t + 2 * d, true, t) - softClip (t + d, true, t)) / d;
        checkNear (below, above, 0.02, "derivative continuous at the threshold");
    }

    // a threshold at or past the ceiling would divide by zero
    check (std::isfinite (softClip (2.0f, true, kClipCeiling)), "threshold at the ceiling is finite");
    check (std::isfinite (softClip (2.0f, true, 4.0f)), "threshold past the ceiling is finite");
}

void testClipThreshold()
{
    // a hot runaway: the lower the threshold, the harder the recycle path is held down
    auto peakAt = [] (float thresh, bool clip)
    {
        Rig r;
        r.s.feedback = 1.6f;
        r.s.timeMs = 60.0;
        r.s.clip = clip;
        r.s.clipThresh = thresh;
        r.s.dry = 0.0f;
        r.s.wet = 1.0f;
        r.apply();
        r.run ((int) (kSr * 2), [] (int i) { return i < 2000 ? 0.9f * std::sin ((float) i * 0.05f) : 0.0f; });
        return r.peak (0, r.written);
    };

    const float hi = peakAt (0.891f, true);
    const float mid = peakAt (kClipThreshold, true);
    const float lo = peakAt (0.0158f, true);
    check (lo < mid && mid < hi, "a lower threshold holds the runaway down harder");
    check (hi < kSafetyClamp, "and every setting stays under the safety clamp");

    // with the clipper off the knob must do nothing at all
    checkNear (peakAt (0.891f, false), peakAt (0.0158f, false), 1.0e-9,
               "threshold is inert when CLIP is off");

    // a preset recall drops the threshold in one block; the 20 ms glide keeps that out of
    // the recycle write, where a step would be recorded and clicked back a period later
    Rig r;
    r.s.clip = true;
    r.s.clipThresh = 0.891f;
    r.apply();
    r.runSilence (kBlock * 2);            // past the 20 ms glide
    checkNear (r.engine.getClipThreshold(), 0.891, 1.0e-6, "settles on the set threshold");

    r.s.clipThresh = 0.0158f;
    r.apply();
    r.runSilence (64);                    // 1.3 ms into a 20 ms glide
    const double moved = r.engine.getClipThreshold();
    check (moved < 0.891 && moved > 0.7, "a jump glides instead of snapping");

    r.runSilence ((int) (kSr * 0.05));
    checkNear (r.engine.getClipThreshold(), 0.0158, 1.0e-4, "and arrives inside the glide");

    // the UI dot: lit only while the clip is actually working
    auto clipping = [] (bool clip, float thresh, float amp)
    {
        Rig g;
        g.s.clip = clip;
        g.s.clipThresh = thresh;
        g.s.feedback = 0.9f;
        g.s.timeMs = 60.0;
        g.apply();
        g.run ((int) (kSr * 0.5), [amp] (int i) { return amp * std::sin ((float) i * 0.05f); });
        return g.engine.isClipping();
    };

    check (clipping (true, 0.0158f, 0.9f), "dot lights when a hot tail hits the threshold");
    check (! clipping (true, 0.891f, 0.05f), "stays dark when nothing reaches it");
    check (! clipping (false, 0.0158f, 0.9f), "and stays dark with CLIP off");
}

void testRunawayBounded()
{
    Rig r;
    r.s.feedback = 2.0f;
    r.s.clip = true;
    r.s.timeMs = 120.0;
    r.s.speed = 0.75;
    r.apply();
    r.run ((int) (kSr * 30), [] (int i) { return 0.4f * std::sin ((float) i * 0.017f); });

    check (r.allFinite(), "fb = 2 stays finite over 30 s");
    check (r.peak (0, r.written) <= kSafetyClamp * (float) kMaxVoices + 1.0f, "runaway stays bounded");
}

void testTapeSpacing()
{
    // at r = 1 TAPE and GRID must be identical
    auto render = [] (Spacing sp)
    {
        Rig r;
        r.s.spacing = sp;
        r.s.speed = 1.0;
        r.s.feedback = 0.7f;
        r.s.timeMs = 120.0;
        r.apply();
        r.run ((int) (kSr * 2), [] (int i) { return 0.3f * std::sin ((float) i * 0.01f); });
        return r.left;
    };

    const auto grid = render (Spacing::Grid);
    const auto tape = render (Spacing::Tape);
    check (grid.size() == tape.size(), "same length");

    double worst = 0.0;
    for (size_t i = 0; i < grid.size(); ++i) worst = juce::jmax (worst, (double) std::abs (grid[i] - tape[i]));
    checkNear (worst, 0.0, 1.0e-5, "TAPE == GRID at r = 1");

    // at r = 2 the repetitions accelerate: more boundaries in the same time
    Rig fast;
    fast.s.spacing = Spacing::Tape;
    fast.s.speed = 2.0;
    fast.s.feedback = 0.8f;
    fast.s.timeMs = 400.0;
    fast.apply();
    fast.run ((int) (kSr * 3), [] (int i) { return i < 100 ? 0.5f : 0.0f; });
    check (fast.allFinite(), "tape runaway stays finite");
    check (! fast.engine.readOverrun(), "tape never chases a source still being written");

    // the runaway bottoms out at the buffer clamp, and the UI must report that period
    // rather than the time knob, which in TAPE only ever set the first one
    checkNear (fast.engine.getPeriodSamples(), (double) fast.engine.getMinPeriodSamples(), 0.5,
               "tape period collapses to the buffer clamp at r = 2");
    checkNear (fast.engine.getPeriodMs(), fast.engine.getMinPeriodMs(), 1.0e-6,
               "and the UI period follows the real one, not the 400 ms knob");
    checkNear (fast.engine.getEffectiveTimeMs(), 400.0, 1.0e-6, "while T_eff still holds the knob");
}

void testSyncBoundaries()
{
    Rig r;
    r.s.sync = true;
    r.s.divIndex = 8;         // 1/4
    r.s.feedback = 0.0f;
    r.s.speed = 1.0;
    r.apply();

    DelayEngine::Transport t;
    t.valid = true;
    t.playing = true;
    t.bpm = 143.0;            // fractional period
    t.ppq = 0.0;

    const double ppqPerSample = t.bpm / 60.0 / kSr;
    const int total = (int) (kSr * 4);
    juce::AudioBuffer<float> buf (2, kBlock);

    std::vector<float> out;
    for (int done = 0; done < total; done += kBlock)
    {
        const int nb = juce::jmin (kBlock, total - done);
        buf.setSize (2, nb, false, false, true);
        buf.clear();
        for (int i = 0; i < nb; ++i)
        {
            const float x = (done + i) % 64 == 0 ? 1.0f : 0.0f;
            buf.setSample (0, i, x);
            buf.setSample (1, i, x);
        }
        t.ppq = done * ppqPerSample;
        r.engine.setTransport (t);
        r.engine.setSettings (r.s);
        r.engine.process (buf);
        for (int i = 0; i < nb; ++i) out.push_back (buf.getSample (0, i));
    }

    const double beatSamples = 60.0 / t.bpm * kSr;
    checkNear (r.engine.getEffectiveTimeSamples(), beatSamples, 1.0, "sync T = one beat at 143 bpm");

    bool finite = true;
    for (float v : out) finite = finite && std::isfinite (v);
    check (finite, "sync output finite");
    check (! r.engine.readOverrun(), "sync: no read past written length");

    // division change mid-flight must not blow up
    r.s.divIndex = 11;        // 1/2
    r.apply();
    r.run ((int) (kSr * 2), [] (int) { return 0.2f; });
    check (r.allFinite(), "division change is clean");
}

void testEqAccumulates()
{
    auto repGain = [] (bool eqOn, FbType type)
    {
        Rig r;
        r.s.eqOn = eqOn;
        r.s.fbType = type;
        r.s.feedback = 1.0f;
        r.s.speed = 1.0;
        r.s.timeMs = 100.0;
        for (auto& b : r.s.eqDb) b = 0.0f;
        r.s.eqDb[3] = 12.0f;      // 1 kHz
        r.apply();

        const int T = (int) std::round (0.1 * kSr);
        const double w = 2.0 * juce::MathConstants<double>::pi * 1000.0 / kSr;
        r.run (T, [w] (int i) { return 0.1f * (float) std::sin (w * i); });
        r.runSilence (T * 4);

        std::vector<float> peaks;
        for (int k = 1; k <= 3; ++k) peaks.push_back (r.peak (k * T + T / 4, (k + 1) * T - T / 4));
        return peaks;
    };

    const auto flat = repGain (false, FbType::Raw);
    checkNear (flat[0], 0.1, 0.01, "EQ off: repetition 1 is unity");

    for (auto type : { FbType::Raw, FbType::Stable })
    {
        const auto boosted = repGain (true, type);
        checkNear (20.0 * std::log10 (boosted[0] / 0.1f), 12.0, 1.5, "rep 1 already carries +12 dB");
        checkNear (20.0 * std::log10 (boosted[1] / 0.1f), 24.0, 2.5, "rep 2 carries +24 dB");
    }
}

void testStablePreservesBandwidth()
{
    // Stable recycles a unity-rate copy. Compare rep 1 and rep 8 peaks of a fixed
    // tone to check that resampling loss does not accumulate in this mode.
    Rig r;
    r.s.speed = 2.0;
    r.s.feedback = 1.0f;
    r.s.timeMs = 100.0;
    r.s.fbType = FbType::Stable;
    r.apply();

    const int T = (int) std::round (0.1 * kSr);
    const double w = 2.0 * juce::MathConstants<double>::pi * 8000.0 / kSr;
    r.run (T, [w] (int i) { return 0.2f * (float) std::sin (w * i); });
    r.runSilence (T * 10);

    const float rep1 = r.peak (T + 200, T + T / 2 - 200);
    const float rep8 = r.peak (8 * T + 200, 8 * T + T / 2 - 200);
    check (rep1 > 0.05f, "rep 1 audible");
    checkNear (rep8 / rep1, 1.0, 0.08, "Stable: no generational HF loss");
}

void testPositionalEnvelope()
{
    // a rate drop while a repetition is fading out must un-fade it, not latch to silence
    Rig r;
    r.s.speed = 1.5;
    r.s.feedback = 0.0f;
    r.s.timeMs = 500.0;
    r.apply();

    const int T = (int) std::round (0.5 * kSr);
    r.run (T, [] (int) { return 0.4f; });
    r.runSilence (T / 2);       // into the tail of rep 1 (which lasts T/1.5)

    r.s.speed = 0.5;
    r.apply();
    const int before = r.written;
    r.runSilence (T);

    check (r.peak (before, before + T / 2) > 0.05f, "slowing down extends the repetition");
    check (r.allFinite(), "finite");
}

void testNoSpliceInsideGeneration()
{
    // A generation records input for one period, but its writing voice recycles past that
    // at any rate below 1, leaving a butt join at index periodLen. DC exposes it: a tone
    // at an exact multiple of 1/T would hide the step at a zero crossing.
    for (auto type : { FbType::Raw, FbType::Stable })
    {
        for (double speed : { 0.25, 0.5, 0.8, 1.0, 2.0 })
        {
            Rig r;
            r.s.speed = speed;
            r.s.feedback = 0.0f;
            r.s.fbType = type;
            r.s.timeMs = 200.0;
            r.apply();

            const int T = (int) std::round (0.2 * kSr);
            r.run (T * 8, [] (int) { return 0.4f; });

            // skip the forceFade transient that the initial time latch opens
            float maxStep = 0.0f;
            int at = 0;
            for (size_t i = (size_t) T * 4; i < r.left.size(); ++i)
            {
                const float d = std::abs (r.left[i] - r.left[i - 1]);
                if (d > maxStep) { maxStep = d; at = (int) i; }
            }

            // DC in, so every legitimate change is a raised-cosine fade of 8 ms at most
            check (maxStep < 0.01f, "no step at the input/recycle join");
            if (maxStep >= 0.01f)
                std::printf ("     %-6s speed %.2f step %.4f at n/T=%.3f\n",
                             type == FbType::Raw ? "raw" : "stable", speed, maxStep,
                             (double) at / T);
        }
    }
}

void testUnityAfterSpeedChange()
{
    // Returning to exactly 1x leaves generations that are longer than a period behind, so
    // repetitions overlap and no longer tile the grid. The unity bypass must not assume
    // they do, and the fade policy either side of a join must agree.
    for (double from : { 0.25, 0.5, 0.8, 2.0, 4.0, 1.0 })
    {
        Rig r;
        r.s.speed = from;
        r.s.feedback = 0.0f;
        r.s.eqOn = false;
        r.s.timeMs = 200.0;
        r.apply();

        const int T = (int) std::round (0.2 * kSr);
        auto tone = [] (int i) { return 0.4f * (float) std::sin ((float) i * 0.004); };
        r.run (T * 6, tone);

        r.s.speed = 1.0;
        r.apply();
        const int mark = r.written;
        r.run (T * 10, tone);

        // the input's own slope bounds any legitimate step; a splice is ~0.4
        float maxStep = 0.0f;
        int at = 0;
        for (size_t i = (size_t) mark + (size_t) T; i < r.left.size(); ++i)
        {
            const float d = std::abs (r.left[i] - r.left[i - 1]);
            if (d > maxStep) { maxStep = d; at = (int) i; }
        }

        check (maxStep < 0.02f, "no step after returning to unity");
        if (maxStep >= 0.02f)
            std::printf ("     %.2f -> 1.0 step %.4f at %.2f T after the switch\n",
                         from, maxStep, (double) (at - mark) / T);
        check (r.engine.maxConcurrentVoices() <= kMaxVoices, "voice pool respected");
    }
}

//==============================================================================
void testChainSpacing()
{
    // CHAIN unrolls the feedback loop: every recorded window gets its own chain of
    // repetitions instead of one recycled buffer. At r = 1 that has to be the very same
    // delay - the terms are just summed in a different order. Keep the Rig's prepared time
    // so no regrid splice fires, and stay inside the concurrency cap so nothing truncates.
    auto render = [] (Spacing sp)
    {
        Rig r;
        r.s.spacing = sp;
        r.s.speed = 1.0;
        r.s.feedback = 0.7f;
        r.s.clip = false;
        r.apply();
        r.run ((int) (kSr * 1.0), [] (int i) { return 0.3f * (float) std::sin ((float) i * 0.01); });
        return r.left;
    };

    const auto grid = render (Spacing::Grid);
    const auto chain = render (Spacing::Chain);
    check (grid.size() == chain.size(), "same length");

    double worst = 0.0;
    for (size_t i = 0; i < grid.size(); ++i)
        worst = juce::jmax (worst, (double) std::abs (grid[i] - chain[i]));
    checkNear (worst, 0.0, 1.0e-5, "CHAIN == GRID at r = 1");

    // feedback is the recycle gain, so the first repetition still arrives at full level
    {
        Rig r;
        r.s.spacing = Spacing::Chain;
        r.s.speed = 1.0;
        r.s.feedback = 0.0f;
        r.apply();

        const int T = (int) std::round (0.1 * kSr);
        r.run (T, [] (int i) { return i == 100 ? 1.0f : 0.0f; });
        r.runSilence (T * 3);

        checkNear (r.firstNonZero (T / 2, T * 3), T + 100, 2.0, "delayed by exactly T");
        checkNear (r.peak (T, T * 2), 1.0f, 0.02, "unity gain at fb 0");
        check (r.peak (T * 2, T * 3) < 1.0e-5f, "no second repeat at fb 0");
    }

    // the grid never runs away from the knob, at any speed, and the pool holds
    for (double speed : { 0.25, 0.5, 1.5, 2.0, 4.0 })
    {
        Rig r;
        r.s.spacing = Spacing::Chain;
        r.s.speed = speed;
        r.s.feedback = 0.9f;
        r.apply();
        r.run ((int) (kSr * 6), [] (int i) { return 0.4f * (float) std::sin ((float) i * 0.02); });

        check (r.allFinite(), "chain stays finite at every speed");
        checkNear (r.engine.getPeriodMs(), 100.0, 1.0e-6, "the period is always the knob");
        check (r.engine.maxConcurrentVoices() <= kMaxChains, "chain pool respected");
        check (r.engine.getTailSeconds() > 0.0, "tail is reported");
    }
}

void testChainIsIndependentOfBlockSize()
{
    // the CHAIN grid is the delay time, never the host buffer, so two buffer sizes have to
    // produce the same samples - this is the whole point of it above 1x, and at a delay
    // shorter than either buffer
    auto render = [] (int block, double timeMs)
    {
        DelayEngine e;
        DelayEngine::Settings s;
        s.spacing = Spacing::Chain;
        s.speed = 2.0;
        s.timeMs = timeMs;
        s.feedback = 0.8f;
        s.dry = 0.0f;
        s.wet = 1.0f;
        e.setSettings (s);
        e.prepare (kSr, block, 2);

        std::vector<float> out;
        juce::AudioBuffer<float> buf (2, block);
        int idx = 0;
        while ((int) out.size() < (int) (kSr * 2))
        {
            for (int i = 0; i < block; ++i)
            {
                const float x = 0.4f * (float) std::sin (idx++ * 0.02);
                buf.setSample (0, i, x);
                buf.setSample (1, i, x);
            }
            e.process (buf);
            for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
        }
        return out;
    };

    for (double timeMs : { 200.0, 5.0 })
    {
        const auto small = render (64, timeMs);
        const auto large = render (1024, timeMs);
        const size_t n = juce::jmin (small.size(), large.size());

        double worst = 0.0;
        for (size_t i = 0; i < n; ++i)
            worst = juce::jmax (worst, (double) std::abs (small[i] - large[i]));
        checkNear (worst, 0.0, 1.0e-6, "CHAIN sounds the same at 64 and 1024 samples");
    }

    // a window shorter than kMinChainRepMs still feeds back at 1x
    {
        Rig r;
        r.s.spacing = Spacing::Chain;
        r.s.speed = 1.0;
        r.s.timeMs = 2.0;
        r.s.feedback = 0.8f;
        r.s.clip = false;
        r.apply();

        const int T = (int) std::round (0.002 * kSr);
        const int hit = T * 50 + 10;
        r.run (hit + 1, [hit] (int i) { return i == hit ? 1.0f : 0.0f; });
        r.runSilence (T * 4);
        checkNear (r.engine.getPeriodMs(), 2.0, 1.0e-6, "the period is the knob, not the buffer");
        checkNear (r.peak (hit + T + T / 2, hit + 2 * T + T / 2), 0.8f, 0.02, "second repetition at fb");
    }
}

void testChainRepetitionsAccelerateAndStop()
{
    // one window, 2x: its repetitions last T/2, T/4, T/8 ... so they start at T, T + T/2,
    // T + 3T/4 ... and the chain runs out just as the next window's would arrive
    Rig r;
    r.s.spacing = Spacing::Chain;
    r.s.speed = 2.0;
    r.s.feedback = 0.9f;
    r.apply();

    const int T = (int) std::round (0.1 * kSr);
    const int burst = T / 10;
    r.run (T, [burst] (int i) { return i < burst ? 0.4f * (float) std::sin ((float) i * 0.05) : 0.0f; });
    r.runSilence (T * 5);

    const int starts[] { T, T + T / 2, T + T / 2 + T / 4, T + T / 2 + T / 4 + T / 8 };
    for (int k = 0; k < 4; ++k)
    {
        const int hit = r.firstNonZero (starts[k] - burst / 2, starts[k] + burst, 1.0e-4f);
        checkNear (hit, starts[k], 24.0, "repetition starts where the last one ended");
    }

    // T/2 + T/4 + ... = T, so nothing of this window is left by the time 2T comes round
    check (r.peak (2 * T + burst, 5 * T) < 1.0e-4f, "the chain ends by itself");
}

void testChainPlaysEveryRepetition()
{
    // at 1x every repetition lasts T, so twelve of them overlap twelve later chains - the
    // pool has to hold them all, and silence afterwards must not displace them
    Rig r;
    r.s.spacing = Spacing::Chain;
    r.s.speed = 1.0;
    r.s.feedback = 0.95f;
    r.s.clip = false;
    r.apply();

    const int T = (int) std::round (0.1 * kSr);
    const int hit = T * 5 + 100;
    r.run (hit + 1, [hit] (int i) { return i == hit ? 1.0f : 0.0f; });
    r.runSilence (T * 15);

    for (int j = 1; j <= kMaxChainReps; ++j)
        checkNear (r.peak (hit + j * T - 10, hit + j * T + 10), std::pow (0.95, j - 1), 1.0e-3,
                   "repetition j arrives at fb^(j-1)");
    check (r.peak (hit + (kMaxChainReps + 1) * T - 10, r.written) < 1.0e-5f, "and no more");

    const int lastOut = [&r]
    {
        for (int i = r.written - 1; i > 0; --i) if (std::abs (r.left[(size_t) i]) > 1.0e-6f) return i;
        return 0;
    }();
    check (r.engine.getTailSeconds() * kSr >= lastOut - hit, "the tail covers the last repetition");
}

void testChainSeamsDoNotStep()
{
    // at r = 1 only a forward seam between two equally long windows may skip its fade;
    // a reversed repetition, a regrid and a fractional sync period all have to fade instead
    auto sine = [] (int i) { return 0.3f * (float) std::sin ((float) i * 0.01); };
    constexpr double kMaxSeamStep = 0.03;

    for (auto dir : { Direction::Reverse, Direction::Alternate })
    {
        Rig r;
        r.s.spacing = Spacing::Chain;
        r.s.speed = 1.0;
        r.s.feedback = 0.7f;
        r.s.direction = dir;
        r.apply();
        r.run ((int) (kSr * 1.5), sine);
        check (r.maxStep (0, r.written) < kMaxSeamStep, "reversed seams fade at r = 1");
    }

    {
        Rig r;
        r.s.spacing = Spacing::Chain;
        r.s.speed = 1.0;
        r.s.feedback = 0.8f;
        r.apply();
        r.run ((int) (kSr * 0.5), sine);
        r.s.timeMs = 130.0;
        r.run ((int) (kSr * 1.5), sine);
        check (r.maxStep (0, r.written) < kMaxSeamStep, "regrid seams fade at r = 1");
    }

    {
        Rig r;
        r.s.spacing = Spacing::Chain;
        r.s.speed = 1.0;
        r.s.feedback = 0.8f;
        r.s.sync = true;
        r.s.divIndex = 2;     // 1/16
        r.apply();

        DelayEngine::Transport t;
        t.valid = true;
        t.playing = true;
        t.bpm = 121.0;        // 5950.4 samples, so windows alternate in length

        const double ppqPerSample = t.bpm / 60.0 / kSr;
        juce::AudioBuffer<float> buf (2, kBlock);
        std::vector<float> out;
        int idx = 0;
        for (int b = 0; b < (int) (kSr * 1.5) / kBlock; ++b)
        {
            t.ppq = idx * ppqPerSample;
            for (int i = 0; i < kBlock; ++i) { const float x = sine (idx++); buf.setSample (0, i, x); buf.setSample (1, i, x); }
            r.engine.setTransport (t);
            r.engine.process (buf);
            for (int i = 0; i < kBlock; ++i) out.push_back (buf.getSample (0, i));
        }

        double worst = 0.0;
        for (size_t i = 1; i < out.size(); ++i) worst = juce::jmax (worst, (double) std::abs (out[i] - out[i - 1]));
        check (worst < kMaxSeamStep, "fractional sync seams fade at r = 1");
    }
}

void testChainFeedbackModeSwitch()
{
    // Put late Stable repetitions near the end of the ring before switching to Raw.
    // At 4x, advancing repetition 11 then jumps millions of samples in one step.
    // Run this under ASan too: a finite result alone cannot prove the read was in bounds.
    for (auto dir : { Direction::Forward, Direction::Reverse, Direction::Alternate })
    {
        Rig r;
        r.s.spacing = Spacing::Chain;
        r.s.fbType = FbType::Stable;
        r.s.direction = dir;
        r.s.speed = 4.0;
        r.s.feedback = 0.95f;
        r.run ((int) (kSr * 40.35), [] (int i) { return 0.1f * (float) std::sin ((float) i * 0.02); });

        const int mark = r.written;
        r.s.fbType = FbType::Raw;
        r.runSilence ((int) kSr);
        check (r.allFinite(), "Stable to Raw stays finite with late repetitions active");
        check (r.peak (mark + (int) (kSr * 0.5), r.written) < 1.0e-6f,
               "accelerated chains finish without reading unrelated history");
    }
}

void testChainUnityAfterSpeedChange()
{
    auto tone = [] (int i) { return 0.1f * (float) std::sin ((float) i * 0.01); };
    for (auto type : { FbType::Raw, FbType::Stable })
        for (double from : { 0.25, 0.5, 0.8, 1.5, 2.0, 4.0 })
        {
            Rig r;
            r.s.spacing = Spacing::Chain;
            r.s.fbType = type;
            r.s.speed = from;
            r.s.feedback = 0.7f;
            r.s.clip = false;
            r.run ((int) kSr, tone);

            const int mark = r.written;
            r.s.speed = 1.0;
            r.run ((int) (kSr * 3), tone);
            check (r.maxStep (mark, r.written) < 0.02, "misaligned chains keep fading after returning to 1x");
        }

    // New windows must recover the sample-exact unity path once their neighbours are clean.
    Rig r;
    r.s.spacing = Spacing::Chain;
    r.s.speed = 0.5;
    r.s.feedback = 0.0f;
    r.s.clip = false;
    r.run ((int) kSr, tone);
    r.s.speed = 1.0;
    r.run ((int) kSr, tone);
    double worst = 0.0;
    for (int i = (int) (kSr * 1.5); i < r.written; ++i)
        worst = std::max (worst, (double) std::abs (r.left[(size_t) i] - tone (i - (int) (kSr * 0.1))));
    checkNear (worst, 0.0, 1.0e-6, "clean chains resume seamless unity playback");
}

void testNoAllocationInProcess()
{
    DelayEngine e;
    DelayEngine::Settings s;
    s.timeMs = 150.0;
    s.feedback = 0.8f;
    s.wet = 1.0f;
    e.setSettings (s);
    e.prepare (kSr, kBlock, 2);

    juce::AudioBuffer<float> buf (2, kBlock);
    DelayEngine::Transport t;
    t.valid = true;
    t.playing = true;
    t.bpm = 128.0;

    for (int i = 0; i < kBlock; ++i) { buf.setSample (0, i, 0.2f); buf.setSample (1, i, 0.2f); }
    e.process (buf);          // warm up outside the tracked window

    gAllocs.store (0);
    gTrackAllocs.store (true);

    for (int b = 0; b < 400; ++b)
    {
        // exercise every branch: boundaries, glides, sync, EQ, mode and spacing switches
        s.speed    = 0.25 + 3.5 * (b % 100) / 100.0;
        s.timeMs   = 40.0 + (b % 7) * 30.0;
        s.eqOn     = (b % 3) == 0;
        s.sync     = (b % 2) == 0;
        s.divIndex = b % numDivisions();
        s.spacing  = (b % 11) == 0 ? Spacing::Tape
                   : (b % 7) == 0  ? Spacing::Chain : Spacing::Grid;
        s.timeMode = (b % 13) == 0 ? TimeMode::Bend : TimeMode::Regrid;
        s.fbType   = (b % 17) == 0 ? FbType::Stable : FbType::Raw;
        s.direction = (Direction) (b % 3);
        for (auto& g : s.eqDb) g = (float) ((b % 5) - 2) * 3.0f;
        e.setSettings (s);

        t.ppq = b * kBlock * t.bpm / 60.0 / kSr;
        e.setTransport (t);

        for (int i = 0; i < kBlock; ++i)
        {
            const float x = 0.3f * std::sin ((float) (b * kBlock + i) * 0.01f);
            buf.setSample (0, i, x);
            buf.setSample (1, i, x);
        }
        e.process (buf);

        DelayEngine::VoiceInfo info[kMaxUiTaps];
        e.getVoiceSnapshot (info, kMaxUiTaps);
        (void) e.getTailSeconds();
    }

    gTrackAllocs.store (false);
    const int n = gAllocs.load();
    check (n == 0, "the audio path allocates nothing");
    if (n != 0) std::printf ("     %d allocations during process()\n", n);
}

void testTapeReplaysWholeWindow()
{
    // TAPE at 0.5x: each generation records the previous repetition's duration, so the
    // windows run away. Nothing may be truncated until a repetition would exceed the
    // 20 s buffer ceiling — capping at 4x the delay time instead threw away half of
    // every window from the third generation on.
    Rig r;
    r.s.timeMs = 2000.0;
    r.s.spacing = Spacing::Tape;
    r.s.speed = 0.5;
    r.s.feedback = 0.0f;
    r.apply();

    int lastPeriod = -1;
    double prevWindow = 0.0;
    int gen = 0;
    for (int done = 0; done < (int) (kSr * 120); done += kBlock)
    {
        r.run (kBlock, [] (int i) { return 0.3f * (float) std::sin ((float) i * 0.01); });
        const int p = r.engine.getPeriodSamples();
        if (p == lastPeriod) continue;
        lastPeriod = p;

        const double rep = r.engine.getRepetitionMs() / 1000.0;
        if (gen++ >= 3 && rep < kMaxRepSeconds - 0.5)
            checkNear (rep, prevWindow / 0.5, 0.2,
                       "repetition replays its whole source window below the ceiling");
        prevWindow = p / kSr;
    }
    check (gen > 3, "the tape runaway actually produced several generations");
}

void testMinimumPeriodIsOneBuffer()
{
    // asking for less than a buffer must give a period of exactly one buffer
    for (int block : { 16, 64, 512, 2048 })
    {
        DelayEngine e;
        DelayEngine::Settings s;
        s.timeMs = kMinTimeParamMs;  // the knob floor, below every buffer size here
        s.speed = 1.0;
        s.feedback = 0.0f;
        s.dry = 0.0f;
        s.wet = 1.0f;
        e.setSettings (s);
        e.prepare (kSr, block, 2);

        check (e.getMinPeriodSamples() == block, "minimum period equals the buffer size");

        const int expected = juce::jmax (block, (int) std::round (kMinTimeParamMs * 0.001 * kSr));
        checkNear (e.getEffectiveTimeSamples(), expected, 1.0, "period floored at one buffer");

        // an impulse comes back no earlier than one buffer later
        std::vector<float> out;
        juce::AudioBuffer<float> buf (2, block);
        for (int b = 0; b < 40; ++b)
        {
            buf.clear();
            if (b == 0) { buf.setSample (0, 0, 1.0f); buf.setSample (1, 0, 1.0f); }
            e.process (buf);
            for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
        }

        int hit = -1;
        for (size_t i = 0; i < out.size(); ++i)
            if (std::abs (out[i]) > 1.0e-4f) { hit = (int) i; break; }

        check (hit >= expected - 1, "first repeat is never earlier than the floor");
    }
}

void testTransportRestartClearsState()
{
    // Replays the same take twice on one engine and once on a fresh one: a stop/rewind and
    // a cycle wrap both have to sound like the fresh start.
    auto signal = [] (int i) { return i % 977 == 0 ? 0.8f : (i % 311 == 0 ? -0.5f : 0.0f); };

    auto play = [&] (DelayEngine& e, double startSec, int total, std::vector<float>& out, bool running)
    {
        juce::AudioBuffer<float> buf (2, kBlock);
        DelayEngine::Transport t;
        t.valid = true;
        t.running = running;
        t.playing = running;
        t.timeValid = true;
        for (int done = 0; done < total; done += kBlock)
        {
            const int nb = juce::jmin (kBlock, total - done);
            buf.setSize (2, nb, false, false, true);
            for (int i = 0; i < nb; ++i)
            {
                const float x = running ? signal (done + i) : 0.0f;
                buf.setSample (0, i, x);
                buf.setSample (1, i, x);
            }
            t.timeSec = startSec + done / kSr;
            e.setTransport (t);
            e.process (buf);
            for (int i = 0; i < nb; ++i) out.push_back (buf.getSample (0, i));
        }
    };

    DelayEngine::Settings s;
    s.dry = 0.0f;
    s.wet = 1.0f;
    s.feedback = 0.7f;
    s.speed = 1.5;
    s.timeMs = 120.0;

    const int pass = (int) (kSr * 1.5);

    DelayEngine fresh;
    fresh.setSettings (s);
    fresh.prepare (kSr, kBlock, 2);
    std::vector<float> first;
    play (fresh, 0.0, pass, first, true);

    DelayEngine looped;
    looped.setSettings (s);
    looped.prepare (kSr, kBlock, 2);
    std::vector<float> warm, second, third;
    play (looped, 0.0, pass, warm, true);      // first pass of the cycle
    play (looped, 0.0, pass, second, true);    // wrap back to the loop start
    play (looped, 0.0, kBlock * 4, third, false);  // stopped: transport off
    third.clear();
    play (looped, 0.0, pass, third, true);     // stop / rewind / play

    const int skip = (int) (kResetDeclickMs * 0.001 * kSr) + 8;   // past the declick ramp
    float wrapErr = 0.0f, restartErr = 0.0f;
    for (int i = skip; i < pass; ++i)
    {
        wrapErr = juce::jmax (wrapErr, std::abs (second[(size_t) i] - first[(size_t) i]));
        restartErr = juce::jmax (restartErr, std::abs (third[(size_t) i] - first[(size_t) i]));
    }
    check (wrapErr == 0.0f, "cycle wrap replays the first pass exactly");
    check (restartErr == 0.0f, "stop / rewind / play replays the first pass exactly");

    float declickPeak = 0.0f, warmPeak = 0.0f;
    for (int i = 0; i < skip; ++i) declickPeak = juce::jmax (declickPeak, std::abs (second[(size_t) i]));
    for (int i = pass - 1000; i < pass; ++i) warmPeak = juce::jmax (warmPeak, std::abs (warm[(size_t) i]));
    check (declickPeak <= warmPeak + 1.0e-5f, "the killed tail ramps out, it does not jump");

    // A continuous timeline must not be mistaken for a jump.
    DelayEngine straight;
    straight.setSettings (s);
    straight.prepare (kSr, kBlock, 2);
    std::vector<float> a, b;
    play (straight, 0.0, pass, a, true);
    play (straight, pass / kSr, pass, b, true);
    bool differs = false;
    for (int i = 0; i < pass; ++i) differs = differs || std::abs (b[(size_t) i] - a[(size_t) i]) > 1.0e-6f;
    check (differs, "no reset while the transport runs on");
}


void testMonoAndBlockSizes()
{
    for (int nch : { 1, 2 })
    {
        for (int block : { 32, 512, 2048 })
        {
            DelayEngine e;
            DelayEngine::Settings s;
            s.timeMs = 80.0;
            s.feedback = 0.8f;
            s.speed = 0.6;
            s.wet = 1.0f;
            e.setSettings (s);
            e.prepare (44100.0, block, nch);

            juce::AudioBuffer<float> buf (nch, block);
            bool finite = true;
            for (int b = 0; b < 200; ++b)
            {
                for (int ch = 0; ch < nch; ++ch)
                    for (int i = 0; i < block; ++i)
                        buf.setSample (ch, i, 0.3f * std::sin ((float) (b * block + i) * 0.01f));
                e.process (buf);
                for (int ch = 0; ch < nch; ++ch)
                    for (int i = 0; i < block; ++i)
                        finite = finite && std::isfinite (buf.getSample (ch, i));
            }
            check (finite, "finite across channel counts and block sizes");
            check (e.maxConcurrentVoices() <= kMaxVoices, "voice pool respected");
        }
    }
}

//==============================================================================
// An impulse at offset p inside the recorded period returns at offset T-1-p when the
// repetition is reversed, and at p when it is not.
constexpr int kRevT = 4800;   // 100 ms at 48 kHz
constexpr int kRevP = kRevT / 4;

void testReverseMirrorsTheRepetition()
{
    Rig r;
    r.s.speed = 1.0;
    r.s.feedback = 0.0f;
    r.s.timeMs = 100.0;
    r.s.direction = Direction::Reverse;
    r.apply();

    r.run (kRevT, [] (int i) { return i == kRevP ? 1.0f : 0.0f; });
    r.runSilence (kRevT * 3);

    const int hit = r.peakIndex (kRevT + 1, kRevT * 2);
    check (hit >= 0, "reversed repetition present");
    if (hit >= 0) checkNear (hit - kRevT, kRevT - 1 - kRevP, 2.0, "repetition 1 plays backwards");
}

void testReverseHoldsOrientation()
{
    for (auto fb : { FbType::Raw, FbType::Stable })
    {
        Rig r;
        r.s.speed = 1.0;
        r.s.feedback = 0.7f;
        r.s.clip = false;
        r.s.fbType = fb;
        r.s.timeMs = 100.0;
        r.s.direction = Direction::Reverse;
        r.apply();

        r.run (kRevT, [] (int i) { return i == kRevP ? 1.0f : 0.0f; });
        r.runSilence (kRevT * 4);

        for (int k = 1; k <= 3; ++k)
        {
            const int hit = r.peakIndex (k * kRevT + 1, (k + 1) * kRevT);
            check (hit >= 0, "repetition present");
            if (hit >= 0)
                checkNear (hit - k * kRevT, kRevT - 1 - kRevP, 3.0,
                           "every reverse repetition stays mirrored");
        }
    }
}

void testAlternateFlipsEveryOtherRepetition()
{
    for (auto fb : { FbType::Raw, FbType::Stable })
    {
        Rig r;
        r.s.speed = 1.0;
        r.s.feedback = 0.7f;
        r.s.clip = false;
        r.s.fbType = fb;
        r.s.timeMs = 100.0;
        r.s.direction = Direction::Alternate;
        r.apply();

        r.run (kRevT, [] (int i) { return i == kRevP ? 1.0f : 0.0f; });
        r.runSilence (kRevT * 4);

        for (int k = 1; k <= 3; ++k)
        {
            const int want = (k % 2) == 1 ? kRevT - 1 - kRevP : kRevP;
            const int hit = r.peakIndex (k * kRevT + 1, (k + 1) * kRevT);
            check (hit >= 0, "repetition present");
            if (hit >= 0)
                checkNear (hit - k * kRevT, want, 3.0, "alternate flips on every generation");
        }
    }
}

void testAlternateStableIsLossless()
{
    auto sig = [] (int i) { return 0.5f * std::sin ((float) i * 0.011f) * std::cos ((float) i * 0.0031f); };

    Rig r;
    r.s.speed = 1.0;
    r.s.feedback = 1.0f;
    r.s.clip = false;
    r.s.fbType = FbType::Stable;
    r.s.timeMs = 100.0;
    r.s.direction = Direction::Alternate;
    r.apply();

    r.run (kRevT, sig);
    r.runSilence (kRevT * 3);

    // rep 1 mirrors the recording, rep 2 mirrors it back: the input again, never resampled
    double worst = 0.0;
    for (int t = 600; t < kRevT - 600; ++t)
        worst = juce::jmax (worst, (double) std::abs (r.left[(size_t) (2 * kRevT + t)] - sig (t)));
    checkNear (worst, 0.0, 1.0e-6, "the mirrored unity copy costs stable nothing");
}

void testReverseStaysInsideWhatIsWritten()
{
    Rig r;
    r.s.speed = 0.5;
    r.s.feedback = 0.8f;
    r.s.timeMs = 100.0;
    r.s.direction = Direction::Reverse;
    r.apply();

    bool inRange = true;
    for (int b = 0; b < 40; ++b)
    {
        r.run (kRevT / 4, [] (int i) { return 0.3f * std::sin ((float) i * 0.02f); });

        for (int i = 0; i < kMaxVoices; ++i)
        {
            const Voice& v = r.engine.getVoice (i);
            if (! v.active || v.sourceLost) continue;
            if (v.srcEnd > (double) r.engine.getGenWritten (v.src) + 1.0e-9) inRange = false;
            if (v.pOut > v.srcEnd - 1.0 + 1.0e-9) inRange = false;
        }
    }

    check (inRange, "the latched source length never outruns the writer");
    check (! r.engine.readOverrun(), "reverse never trips the chasing clamp");
    check (r.allFinite(), "output stays finite");
}

void testDirectionSwitchIsClickFree()
{
    auto tone = [] (int i) { return 0.4f * std::sin ((float) i * 0.017f); };

    for (double speed : { 1.0, 0.5 })
    {
        Rig ctl, sw;
        for (Rig* r : { &ctl, &sw })
        {
            r->s.speed = speed;
            r->s.feedback = 0.6f;
            r->s.timeMs = 100.0;
            r->apply();
            r->run (kRevT * 4, tone);
        }

        sw.s.direction = Direction::Reverse;

        ctl.run (kRevT * 4, tone);
        sw.run (kRevT * 4, tone);

        const double control = ctl.maxStep (kRevT * 4, kRevT * 8);
        const double switched = sw.maxStep (kRevT * 4, kRevT * 8);
        const bool ok = switched < juce::jmax (4.0 * control, 0.05);
        check (ok, "switching direction mid-tail leaves no step");
        if (! ok) std::printf ("     step %.4f vs control %.4f\n", switched, control);
    }
}
} // namespace

namespace
{
double toneAmplitude (const std::vector<float>& signal, int first, int length, double hz)
{
    double re = 0.0, im = 0.0;
    for (int i = 0; i < length; ++i)
    {
        const double phase = 2.0 * juce::MathConstants<double>::pi * hz * i / kSr;
        re += signal[(size_t) (first + i)] * std::cos (phase);
        im += signal[(size_t) (first + i)] * std::sin (phase);
    }
    return 2.0 * std::hypot (re, im) / length;
}

void testAliasRejection()
{
    for (auto spacing : { Spacing::Grid, Spacing::Tape, Spacing::Chain })
        for (auto direction : { Direction::Forward, Direction::Reverse })
            for (double rate : { 2.0, 4.0 })
            {
                Rig r;
                r.s.speed = rate;
                r.s.feedback = 0.0f;
                r.s.clip = false;
                r.s.spacing = spacing;
                r.s.direction = direction;
                r.apply();
                r.engine.prepare (kSr, kBlock, 2);
                const double inputHz = rate < 3.0 ? 18000.0 : 10000.0;
                const double aliasHz = rate < 3.0 ? 12000.0 : 8000.0;
                r.run (4800, [inputHz] (int i) { return 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * inputHz * i / kSr); });
                r.runSilence (4800);
                const double amplitude = toneAmplitude (r.left, 5100, 600, aliasHz);
                std::printf ("     mode %d direction %d %.0fx alias %.1f dB\n", (int) spacing, (int) direction, rate,
                             20.0 * std::log10 (juce::jmax (amplitude / 0.2, 1.0e-12)));
                check (amplitude < 0.0002, "speed-up aliases suppressed by at least 60 dB");
            }

    PlaybackResampler resampler;
    resampler.prepare();
    PlaybackPyramid pyramid;
    juce::AudioBuffer<float> source (1, 960000);
    for (int i = 0; i < source.getNumSamples(); ++i)
        source.setSample (0, i, 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 10000.0 * i / kSr));
    pyramid.prepare (source.getNumSamples(), 1);
    pyramid.update (source, source.getNumSamples());
    for (double rate : { 16.0, 64.0, 256.0, 4096.0 })
    {
        double peak = 0.0;
        for (int i = 0; i < 80; ++i)
            peak = juce::jmax (peak, (double) std::abs (resampler.read (source, pyramid, 250000.0 + rate * i, rate, 0, 0, source.getNumSamples())));
        check (peak < 0.0002, "late Raw Chain rates remain band-limited");
    }
    juce::AudioBuffer<float> circular (1, 32768), reference (1, 80000);
    PlaybackPyramid circularPyramid, referencePyramid;
    circularPyramid.prepare (circular.getNumSamples(), 1);
    referencePyramid.prepare (reference.getNumSamples(), 1);
    for (int i = 0; i < reference.getNumSamples(); ++i)
    {
        const float x = 0.2f * (float) std::sin (i * 0.04);
        reference.setSample (0, i, x);
        circular.setSample (0, i % circular.getNumSamples(), x);
        circularPyramid.update (circular, i + 1);
    }
    referencePyramid.update (reference, reference.getNumSamples());
    for (int i = 0; i < 400; ++i)
    {
        const double position = 65000.0 + i * 4.0;
        checkNear (resampler.read (circular, circularPyramid, position, 4.0, 0, 64000, 72000),
                   resampler.read (reference, referencePyramid, position, 4.0, 0, 64000, 72000), 1.0e-6,
                   "octave history stays aligned across ring wraps");
    }
    circularPyramid.reset();
    for (int i = 0; i < 1024; ++i)
    {
        circular.setSample (0, i, 0.0f);
        circularPyramid.update (circular, i + 1);
    }
    checkNear (resampler.read (circular, circularPyramid, 256.5, 2.0, 0, 0, 1024), 0.0, 1.0e-9,
               "reset cannot replay stale octave samples");

    Rig chain;
    chain.s.spacing = Spacing::Chain;
    chain.s.speed = 2.0;
    chain.s.feedback = 1.0f;
    chain.s.clip = false;
    chain.apply();
    chain.engine.prepare (kSr, kBlock, 2);
    chain.run (4800, [] (int i) { return 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 10000.0 * i / kSr); });
    chain.runSilence (9600);
    check (toneAmplitude (chain.left, 7400, 600, 8000.0) < 0.0002,
           "Raw Chain's second repetition filters its effective 4x rate");

}

void testTapeControls()
{
    TapeClipState saturation;
    const auto kernel = TapeClipState::makeKernel();
    std::vector<float> classic, tape;
    for (int i = 0; i < 12000; ++i)
    {
        const float x = 0.9f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 10000.0 * i / kSr);
        classic.push_back (softClip (x, true, 0.2f));
        tape.push_back (saturation.process (x, true, 1.0f, kernel,
            [] (float v) { return softClip (v, true, 0.2f); }));
    }
    const double classicAlias = toneAmplitude (classic, 6000, 6000, 18000.0);
    const double tapeAlias = toneAmplitude (tape, 6000, 6000, 18000.0);
    std::printf ("     tape saturation alias improvement %.1f dB\n", 20.0 * std::log10 (classicAlias / tapeAlias));
    check (tapeAlias < classicAlias * 0.1, "oversampling reduces the folded third harmonic by at least 20 dB");

    auto level = [] (double hz, float lowCut, float highCut, int rep)
    {
        Rig r;
        r.s.feedback = 0.8f;
        r.s.clip = false;
        r.s.lowCutHz = lowCut;
        r.s.highCutHz = highCut;
        r.apply();
        r.engine.prepare (kSr, kBlock, 2);
        r.run (4800, [hz] (int i) { return 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / kSr); });
        r.runSilence (4800 * 4);
        return toneAmplitude (r.left, rep * 4800 + 600, 2400, hz);
    };
    check (level (10000.0, 0.0f, 3000.0f, 3) < level (10000.0, 0.0f, 3000.0f, 2) * 0.5,
           "high-cut loss accumulates in the feedback path");
    check (level (40.0, 200.0f, 0.0f, 3) < level (40.0, 0.0f, 0.0f, 3) * 0.1,
           "low cut removes feedback rumble");

    auto advance = [] (double motorMs, float wow, double target)
    {
        Rig rig;
        rig.s.timeMs = 500.0;
        rig.s.feedback = 0.0f;
        rig.s.motorMs = motorMs;
        rig.s.wow = wow;
        rig.apply();
        rig.engine.prepare (kSr, kBlock, 2);
        rig.run (24512, [] (int) { return 0.1f; });
        const double before = rig.engine.getVoice (0).pOut;
        rig.s.speed = target;
        rig.run (4800, [] (int) { return 0.1f; });
        return rig.engine.getVoice (0).pOut - before;
    };
    check (advance (300.0, 0.0f, 2.0) < advance (1.0, 0.0f, 2.0) * 0.7,
           "motor glide slows an actual read-head transition");
    check (std::abs (advance (20.0, 30.0f, 1.0) - 4800.0) > 2.0,
           "wow changes playback position at a fixed speed setting");

    Rig r;
    r.s.tapeSaturation = true;
    r.s.wow = 20.0f;
    r.s.flutter = 8.0f;
    r.s.motorMs = 300.0;
    r.s.spliceMs = 30.0;
    r.s.feedback = 1.6f;
    r.apply();
    r.engine.prepare (kSr, kBlock, 2);
    r.run (4800, [] (int i) { return 0.8f * (float) std::sin ((double) i * 0.03); });
    r.s.speed = 0.5;
    r.runSilence (48000);
    check (r.allFinite() && r.peak (0, r.written) < 4.0f, "tape saturation bounds a modulated runaway");
}

void testTapeDelayPitchShift()
{
    // 1. Increasing delay time (500 ms -> 1000 ms) must pitch an isolated note DOWN an octave,
    //    even when the change happens in the silent gap between echoes, and keep it pitched
    //    down in subsequent feedback repeats (DAFx-18 speed-type tape equation).
    {
        Rig r;
        r.s.timeMode = TimeMode::Bend;
        r.s.spacing = Spacing::Grid;   // default mode
        r.s.speed = 1.0;
        r.s.feedback = 0.6f;
        r.s.clip = false;
        r.s.timeMs = 500.0;
        r.s.motorMs = 5.0;
        r.apply();
        r.engine.prepare (kSr, kBlock, 2);

        // 100 ms 440 Hz pluck at t = 0, followed by 550 ms silence (Echo 1 plays at 500..600 ms)
        r.run (4800, [] (int i) { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / kSr); });
        r.runSilence (26400); // t = 100..650 ms

        // Increase delay time to 1000 ms during the silent gap after Echo 1
        r.s.timeMs = 1000.0;
        r.apply();
        r.runSilence (105600); // t = 650..2850 ms (covers Echo 2 ~1350..1550 ms and Echo 3 ~2350..2550 ms)

        const double echo2At220 = toneAmplitude (r.left, 66000, 7200, 220.0);
        const double echo2At440 = toneAmplitude (r.left, 66000, 7200, 440.0);
        check (echo2At220 > 0.15, "increasing delay time pitches Echo 2 down an octave (220 Hz)");
        check (echo2At220 > echo2At440 * 10.0, "Echo 2 has shifted down rather than staying at 440 Hz");

        const double echo3At220 = toneAmplitude (r.left, 114000, 7200, 220.0);
        const double echo3At440 = toneAmplitude (r.left, 114000, 7200, 440.0);
        check (echo3At220 > 0.08, "pitched-down Echo 2 stays pitched down in Echo 3 feedback");
        check (echo3At220 > echo3At440 * 10.0, "Echo 3 stays at 220 Hz");
    }

    // 2. Decreasing delay time (500 ms -> 250 ms) must pitch an isolated note UP an octave
    //    and keep it pitched up in subsequent feedback repeats.
    {
        Rig r;
        r.s.timeMode = TimeMode::Bend;
        r.s.spacing = Spacing::Grid;
        r.s.speed = 1.0;
        r.s.feedback = 0.6f;
        r.s.clip = false;
        r.s.timeMs = 500.0;
        r.s.motorMs = 5.0;
        r.apply();
        r.engine.prepare (kSr, kBlock, 2);

        // 100 ms 220 Hz pluck at t = 0
        r.run (4800, [] (int i) { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / kSr); });
        r.runSilence (26400); // t = 100..650 ms

        // Decrease delay time to 250 ms during silent gap after Echo 1
        r.s.timeMs = 250.0;
        r.apply();
        r.runSilence (36000); // t = 650..1400 ms (covers Echo 2 ~825..875 ms and Echo 3 ~1075..1125 ms)

        // Echo 2 is 50 ms long (2400 samples) starting around sample 39600 (825 ms)
        const double echo2At440 = toneAmplitude (r.left, 40000, 1800, 440.0);
        const double echo2At220 = toneAmplitude (r.left, 40000, 1800, 220.0);
        check (echo2At440 > 0.15, "decreasing delay time pitches Echo 2 up an octave (440 Hz)");
        check (echo2At440 > echo2At220 * 10.0, "Echo 2 has shifted up rather than staying at 220 Hz");

        const double echo3At440 = toneAmplitude (r.left, 52000, 1800, 440.0);
        check (echo3At440 > 0.08, "pitched-up Echo 2 stays pitched up in Echo 3 feedback");
    }

    // 3. Continuous tone: increasing delay shifts down cleanly, decreasing shifts up cleanly,
    //    both in GRID and TAPE spacing.
    for (auto sp : { Spacing::Grid, Spacing::Tape })
    {
        Rig r;
        r.s.timeMode = TimeMode::Bend;
        r.s.spacing = sp;
        r.s.speed = 1.0;
        r.s.feedback = 0.0f;
        r.s.clip = false;
        r.s.timeMs = 400.0;
        r.s.motorMs = 10.0;
        r.apply();
        r.engine.prepare (kSr, kBlock, 2);

        auto sine440 = [] (int i) { return 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / kSr); };
        r.run (28800, sine440); // 600 ms steady state

        r.s.timeMs = 800.0;
        r.apply();
        const int mark = r.written;
        r.run (48000, sine440); // 1000 ms

        // Middle of the 800 ms transition should be cleanly at 220 Hz
        const double shiftedDown = toneAmplitude (r.left, mark + 9600, 19200, 220.0);
        const double unshifted   = toneAmplitude (r.left, mark + 9600, 19200, 440.0);
        check (shiftedDown > 0.3 && shiftedDown > unshifted * 10.0,
               "continuous tone shifts down an octave when delay doubles");
        check (r.allFinite(), "continuous tape shift stays finite");
    }

    // 4. Wow & Flutter produce clear, smooth, click-free pitch modulation in tape mode.
    {
        Rig r;
        r.s.timeMode = TimeMode::Bend;
        r.s.spacing = Spacing::Tape;
        r.s.speed = 1.0;
        r.s.feedback = 0.5f;
        r.s.timeMs = 460.0;
        r.s.wow = 45.0f;
        r.s.flutter = 22.0f;
        r.apply();
        r.engine.prepare (kSr, kBlock, 2);

        auto sine = [] (int i) { return 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / kSr); };
        double minK = 2.0, maxK = 0.0;
        for (int b = 0; b < 200; ++b)
        {
            r.run (kBlock, sine);
            if (b > 60)
            {
                minK = std::min (minK, r.engine.getBendFactor());
                maxK = std::max (maxK, r.engine.getBendFactor());
            }
        }
        const double swingCents = 1200.0 * std::log2 (maxK / minK);
        std::printf ("     worn tape wow+flutter pitch swing %.1f cents\n", swingCents);
        check (swingCents > 60.0, "wow + flutter produce clearly audible pitch modulation");
        check (r.maxStep (30000, r.written) < 0.08, "wow + flutter modulation is smooth without clicks");
    }

    // 5. Seamless click-free handoff between Tape engine and Generation engine when
    //    Speed leaves 1.0 and returns to 1.0.
    {
        Rig r;
        r.s.timeMode = TimeMode::Bend;
        r.s.spacing = Spacing::Tape;
        r.s.speed = 1.0;
        r.s.feedback = 0.5f;
        r.s.timeMs = 200.0;
        r.apply();
        r.engine.prepare (kSr, kBlock, 2);

        auto tone = [] (int i) { return 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 300.0 * i / kSr); };
        r.run (24000, tone);
        check (r.engine.isTapeLineActive(), "starts in DAFx-18 tape line at unity Bend");

        r.s.speed = 0.5;
        r.apply();
        const int leaveMark = r.written;
        r.run (24000, tone);
        check (! r.engine.isTapeLineActive(), "hands off to generation engine when Speed != 1");

        r.s.speed = 1.0;
        r.apply();
        r.run (36000, tone);
        check (r.engine.isTapeLineActive(), "returns cleanly to DAFx-18 tape line at Speed == 1");
        float worstStep = 0.0f;
        int worstAt = leaveMark;
        for (int i = leaveMark + 1; i < r.written; ++i)
        {
            const float d = std::abs (r.left[(size_t) i] - r.left[(size_t) (i - 1)]);
            if (d > worstStep) { worstStep = d; worstAt = i; }
        }
        std::printf ("     handoff maxStep %.5f at sample %d (leave=%d, return=%d)\n",
                     worstStep, worstAt, leaveMark, leaveMark + 24000);
        check (worstStep < 0.06f, "handoffs between tape and generation engines are click-free");
        check (r.allFinite(), "handoff output stays finite");
    }
}

void testTapePull()
{
    Rig r;
    r.s.timeMode = TimeMode::Bend;
    r.s.motorMs = 1000.0;
    r.s.feedback = 0.0f;
    r.apply();
    r.engine.prepare (kSr, kBlock, 2);

    const auto phase = r.engine.getTapeMotion().phase;
    r.runSilence (4800);
    check (std::abs (r.engine.getTapeMotion().phase - phase) > 0.01f, "reels advance through silence");
    const auto sine = [] (int i) { return 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 300.0 * i / kSr); };
    r.run (14400, sine);
    checkNear (r.engine.getEffectiveTimeMs(), 100.0, 0.001, "neutral pull keeps the baseline delay");
    const int start = r.written;
    r.s.pullMs = kMaxTapePullMs;
    r.run (kBlock, sine);
    check (r.engine.getBendFactor() < 0.6, "sharp pull bends the audio independently of Motor Glide");
    r.run (19200, sine);
    checkNear (r.engine.getEffectiveTimeMs(), 220.0, 0.01, "held pull lengthens the actual delay");
    check (r.engine.getTapeMotion().pull > 0.99f, "snapshot shows the applied pull");
    r.s.pullMs = 0.0f;
    r.run (kBlock, sine);
    check (r.engine.getBendFactor() > 1.4, "release bends the audio up");
    r.run (19200, sine);
    checkNear (r.engine.getEffectiveTimeMs(), 100.0, 0.01, "damped release restores the baseline");

    for (int b = 0; b < 60; ++b)
    {
        r.s.pullMs = b % 3 == 0 ? 0.0f : kMaxTapePullMs;
        r.run (kBlock, sine);
        const double ratio = r.engine.getBendFactor();
        check (ratio >= 0.249 && ratio <= 4.001, "fast repeated pulls keep playback moving forward");
    }
    check (r.allFinite() && r.maxStep (start, r.written) < 0.055, "pulls produce smooth, finite audio");

    r.s.direction = Direction::Reverse;
    r.run (14400, sine);
    const auto unsupported = r.engine.getTapeMotion();
    check (! unsupported.canPull && unsupported.pull < 0.001f, "changing modes releases the pull");
    r.s.direction = Direction::Forward;
    r.s.timeMs = kMaxDelayMs;
    r.apply();
    r.engine.reset();
    check (r.engine.getTapeMotion().pull < 0.001f, "reset clears the applied pull");
    r.runSilence (kBlock * 4);
    checkNear (r.engine.getEffectiveTimeMs(), kMaxDelayMs, 0.01, "pull respects the delay ceiling");
}
}

int main()
{
    std::printf ("LedayTape engine tests\n");

    test ("band-limited playback", testAliasRejection);
    test ("tape controls", testTapeControls);
    test ("DAFx-18 tape delay pitch shift, wow/flutter and handoffs", testTapeDelayPitchShift);
    test ("interactive tape pull offsets, pitch and release", testTapePull);
    test ("unity speed, zero feedback -> clean delay of exactly T", testUnityDelay);
    test ("raw r=2 compresses each generation toward the boundary", testRawSpeedUp);
    test ("stable keeps every repetition at the same speed", testStableConstantDuration);
    test ("r=0.5 repetitions overlap", testSlowOverlap);
    test ("voice pool and buffer bounds hold", testVoiceAndBufferLimits);
    test ("speed sweep 0.25 -> 4 is smooth and safe", testSpeedSweep);
    test ("REGRID shrink 20 s -> 200 ms", testRegridShrink);
    test ("BEND glide rate limits and settle", testBendGlide);
    test ("BEND drag glides continuously", testBendDrag);
    test ("time deadband kills the unity tremolo", testDeadband);
    test ("tail = 10 x Dmax and tracks T", testTailTracksTime);
    test ("soft clip shape", testSoftClip);
    test ("clip threshold", testClipThreshold);
    test ("fb = 2 saturates instead of exploding", testRunawayBounded);
    test ("TAPE spacing", testTapeSpacing);
    test ("sync boundaries at fractional bpm", testSyncBoundaries);
    test ("EQ accumulates, rep 1 already filtered", testEqAccumulates);
    test ("Stable preserves bandwidth between repetitions", testStablePreservesBandwidth);
    test ("positional envelope un-fades", testPositionalEnvelope);
    test ("no splice at the input/recycle join", testNoSpliceInsideGeneration);
    test ("unity is clean after a speed change", testUnityAfterSpeedChange);
    test ("no allocation on the audio thread", testNoAllocationInProcess);
    test ("TAPE replays its whole window", testTapeReplaysWholeWindow);
    test ("minimum period is one buffer", testMinimumPeriodIsOneBuffer);
    test ("mono and odd block sizes", testMonoAndBlockSizes);
    test ("transport restart and cycle wrap replay identically", testTransportRestartClearsState);
    test ("REV mirrors the repetition", testReverseMirrorsTheRepetition);
    test ("REV stays mirrored under feedback", testReverseHoldsOrientation);
    test ("ALT flips every other repetition", testAlternateFlipsEveryOtherRepetition);
    test ("ALT + STABLE is a lossless mirrored copy", testAlternateStableIsLossless);
    test ("reverse never reads unwritten samples", testReverseStaysInsideWhatIsWritten);
    test ("a direction switch mid-tail is click free", testDirectionSwitchIsClickFree);
    test ("CHAIN spacing", testChainSpacing);
    test ("CHAIN does not depend on the host buffer", testChainIsIndependentOfBlockSize);
    test ("CHAIN repetitions accelerate and stop", testChainRepetitionsAccelerateAndStop);
    test ("CHAIN seams do not step", testChainSeamsDoNotStep);
    test ("CHAIN plays every repetition", testChainPlaysEveryRepetition);
    test ("CHAIN survives a feedback mode switch", testChainFeedbackModeSwitch);
    test ("CHAIN is clean after returning to unity", testChainUnityAfterSpeedChange);

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
