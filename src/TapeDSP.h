#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace leday
{
/** Streaming octave pyramid. Each level is a filtered 2:1 decimation; its
    causal FIR delay is compensated when reading. Storage is allocated in prepare. */
class PlaybackPyramid
{
public:
    static constexpr int levels = 13, taps = 63, delay = (taps - 1) / 2;

    void prepare (int length, int channels)
    {
        for (int level = 0; level < levels; ++level)
            data[level].setSize (channels, juce::jmax (1, (length + (1 << (level + 1)) - 1) >> (level + 1)));
        double sum = 0.0;
        for (int i = 0; i < taps; ++i)
        {
            const double x = i - delay;
            const double sinc = x == 0.0 ? 0.5 : std::sin (juce::MathConstants<double>::pi * 0.5 * x)
                                                   / (juce::MathConstants<double>::pi * x);
            const double phase = 2.0 * juce::MathConstants<double>::pi * i / (taps - 1);
            kernel[i] = (float) (sinc * (0.42 - 0.5 * std::cos (phase) + 0.08 * std::cos (2.0 * phase)));
            sum += kernel[i];
        }
        for (auto& k : kernel) k /= (float) sum;
        reset();
    }

    void reset() noexcept { for (auto& count : counts) count = 0; baseCount = 0; }

    void update (const juce::AudioBuffer<float>& base, juce::int64 written)
    {
        if (written <= baseCount) return;
        for (int level = 0; level < levels; ++level)
        {
            const auto& source = level == 0 ? base : data[level - 1];
            const auto available = level == 0 ? written : counts[level - 1];
            const auto wanted = (available + 1) / 2;
            auto& destination = data[level];
            while (counts[level] < wanted)
            {
                const auto centre = counts[level] * 2;
                const int output = (int) (counts[level] % destination.getNumSamples());
                for (int ch = 0; ch < base.getNumChannels(); ++ch)
                {
                    float value = 0.0f;
                    for (int k = 0; k < taps; ++k)
                    {
                        const auto index = juce::jmax ((juce::int64) 0, centre - k);
                        value += source.getSample (ch, (int) (index % source.getNumSamples())) * kernel[k];
                    }
                    destination.setSample (ch, output, value);
                }
                ++counts[level];
            }
        }
        baseCount = written;
    }

    const juce::AudioBuffer<float>& buffer (int level) const { return data[level - 1]; }
    juce::int64 count (int level) const { return counts[level - 1]; }

private:
    juce::AudioBuffer<float> data[levels];
    juce::int64 counts[levels] {};
    float kernel[taps] {};
    juce::int64 baseCount = 0;
};

/** Table-driven windowed sinc, with one octave of rate-dependent bandwidth.
    The octave pyramid keeps the convolution cost independent of playback rate. */
class PlaybackResampler
{
public:
    static constexpr int taps = 32, phases = 128, rates = 64;
    void prepare()
    {
        table.resize ((rates + 1) * (phases + 1) * taps);
        for (int r = 0; r <= rates; ++r)
            for (int p = 0; p <= phases; ++p)
            {
                const double bandwidth = 1.0 - 0.5 * (double) r / rates;
                double sum = 0.0;
                auto* weights = &table[(size_t) ((r * (phases + 1) + p) * taps)];
                for (int k = 0; k < taps; ++k)
                {
                    const double x = k - (taps / 2 - 1) - (double) p / phases;
                    const double z = juce::MathConstants<double>::pi * bandwidth * x;
                    const double window = 0.42 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / (taps / 2))
                                               + 0.08 * std::cos (2.0 * juce::MathConstants<double>::pi * x / (taps / 2));
                    weights[k] = (float) (bandwidth * (std::abs (z) < 1.0e-10 ? 1.0 : std::sin (z) / z) * window);
                    sum += weights[k];
                }
                for (int k = 0; k < taps; ++k) weights[k] /= (float) sum;
            }
    }

    float read (const juce::AudioBuffer<float>& base, const PlaybackPyramid& pyramid,
                double position, double rate, int ch, juce::int64 first, juce::int64 end) const noexcept
    {
        if (end <= first) return 0.0f;
        rate = std::abs (rate);
        // Exact unity also keeps the ordinary delay's timing and impulse response intact.
        if (std::abs (rate - 1.0) < 1.0e-10 && std::abs (position - std::round (position)) < 1.0e-9)
            return sample (base, (juce::int64) std::round (position), ch, first, end);
        int level = 0;
        while (rate >= 2.0 && level < PlaybackPyramid::levels) { rate *= 0.5; ++level; }
        const auto* source = &base;
        if (level > 0)
        {
            const double stride = (double) (1 << level);
            const double offset = PlaybackPyramid::delay * (stride - 1.0);
            position = (position + offset) / stride;
            first = (juce::int64) std::ceil (((double) first + offset) / stride);
            end = juce::jmin (pyramid.count (level), (juce::int64) std::ceil (((double) end + offset) / stride));
            // Very short windows can be smaller than the FIR support.
            first = juce::jmin (first, end - 1);
            source = &pyramid.buffer (level);
        }
        const auto centre = (juce::int64) std::floor (position);
        const double phase = (position - (double) centre) * phases;
        const int p = juce::jlimit (0, phases - 1, (int) phase);
        const float pf = (float) (phase - p);
        const double rt = juce::jlimit (0.0, 1.0, rate - 1.0) * rates;
        const int r = juce::jlimit (0, rates - 1, (int) rt);
        const float rf = (float) (rt - r);
        const float* a = &table[(size_t) ((r * (phases + 1) + p) * taps)];
        const float* b = a + (phases + 1) * taps;
        float result = 0.0f;
        for (int k = 0; k < taps; ++k)
        {
            const float wa = a[k] + pf * (a[taps + k] - a[k]);
            const float wb = b[k] + pf * (b[taps + k] - b[k]);
            result += sample (*source, centre + k - (taps / 2 - 1), ch, first, end) * (wa + rf * (wb - wa));
        }
        return result;
    }

private:
    static float sample (const juce::AudioBuffer<float>& buffer, juce::int64 index,
                         int ch, juce::int64 first, juce::int64 end) noexcept
    {
        index = juce::jlimit (first, end - 1, index);
        const auto length = (juce::int64) buffer.getNumSamples();
        return buffer.getSample (ch, (int) ((index % length + length) % length));
    }
    std::vector<float> table;
};

struct TapeFilterState
{
    float low = 0.0f, high = 0.0f, previous = 0.0f;
    float process (float x, float lowPole, float highPole) noexcept
    {
        low = x - previous + lowPole * low;
        previous = x;
        const float highPassed = low;
        high += (1.0f - highPole) * (highPassed - high);
        return high;
    }
};

/** Four-times oversampled saturation with 12 samples of feedback-path latency.
    Both reconstruction and decimation use a 49-tap Blackman FIR. */
struct TapeClipState
{
    static constexpr int taps = 49, factor = 4, history = 13;
    float input[history] {}, output[taps] {};
    int inputHead = 0, outputHead = 0;

    static std::array<float, taps> makeKernel() noexcept
    {
        std::array<float, taps> kernel {};
        double sum = 0.0;
        for (int k = 0; k < taps; ++k)
        {
            const double x = (double) k - (taps - 1) * 0.5;
            const double phase = 2.0 * juce::MathConstants<double>::pi * k / (taps - 1);
            const double z = juce::MathConstants<double>::pi * x / factor;
            kernel[(size_t) k] = (float) ((std::abs (z) < 1.0e-9 ? 1.0 : std::sin (z) / z)
                                * (0.42 - 0.5 * std::cos (phase) + 0.08 * std::cos (2.0 * phase)));
            sum += kernel[(size_t) k];
        }
        for (auto& k : kernel) k /= (float) sum;
        return kernel;
    }

    template <typename Curve>
    float process (float x, bool on, float tapeMix, const std::array<float, taps>& kernel, Curve curve) noexcept
    {
        input[inputHead] = x;
        float filtered = 0.0f;
        for (int phase = 0; phase < factor; ++phase)
        {
            float up = 0.0f;
            for (int k = phase, j = 0; k < taps; k += factor, ++j)
                up += input[(inputHead - j + history) % history] * kernel[(size_t) k] * factor;
            output[outputHead] = on ? curve (up) : up;
            if (phase == 0)
                for (int k = 0; k < taps; ++k)
                    filtered += output[(outputHead - k + taps) % taps] * kernel[(size_t) k];
            outputHead = (outputHead + 1) % taps;
        }
        inputHead = (inputHead + 1) % history;
        const float classic = on ? curve (x) : x;
        return classic + (on ? tapeMix : 0.0f) * (filtered - classic);
    }
};

inline constexpr float kMaxTapePullMs = 120.0f;

/** Speed-type tape delay solving V(t) - V(t - T(t)) = L = 1 (Zavalishin & Parker, DAFx-18).
    Stores tape coordinates as 2.61 fixed point in uint64_t (mod 8) alongside a power-of-2
    audio ringbuffer and streaming octave pyramid for antialiased speedups. */
class TapeDelayLine
{
public:
    static constexpr uint64_t kFixedOne  = uint64_t (1) << 61;
    static constexpr int      kInitPad   = 32;
    static constexpr int      kFirstReal = kInitPad - 1;

    TapeFilterState tone[2];
    TapeClipState   saturation[2];

    void prepare (double sampleRate, int maxDelaySamples, int numChannels)
    {
        sr = sampleRate;
        maxDelay = juce::jmax (2, maxDelaySamples);
        pullAttack = -std::expm1 (-1.0 / (0.008 * sr));
        pullRelease = -std::expm1 (-1.0 / (0.018 * sr));
        int cap = 128;
        const int needed = maxDelay + kInitPad + 64;
        while (cap < needed) cap <<= 1;
        capacity = cap;
        mask = cap - 1;

        buf.setSize (juce::jlimit (1, 2, numChannels), capacity, false, true, false);
        pyramid.prepare (capacity, buf.getNumChannels());
        coord.assign ((size_t) capacity, 0);
        reset ((double) juce::jmin (maxDelay, (int) std::round (0.5 * sr)));
    }

    void reset (double initialDelaySamples) noexcept
    {
        if (capacity <= 0) return;

        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            buf.clear (ch, 0, kInitPad);
        pyramid.reset();
        pyramid.update (buf, kInitPad);

        coord[(size_t) (kFirstReal - 1)] = uint64_t (0) - kFixedOne;
        coord[(size_t) kFirstReal] = 0;

        nr = kFirstReal;
        nw = kInitPad;
        xw = 0;
        filled = false;

        const double t = juce::jlimit (2.0, (double) maxDelay, initialDelaySamples);
        vInit = vMotor = 1.0 / t;
        motorMsCached = 20.0;
        motorSm.reset (sr, motorMsCached * 0.001);
        motorSm.setCurrentAndTargetValue (vMotor);
        lastDelaySamples = t;
        lastPitchRatio = 1.0;
        lastReadPos = (double) kFirstReal;
        pullGoal = pullOffset = 0.0;
        travel = 0.0;

        for (auto& f : tone) f = TapeFilterState{};
        for (auto& s : saturation) s = TapeClipState{};
    }

    void stepRead (const PlaybackResampler& resampler,
                   double targetDelaySamples, double motorMs,
                   double modRatio, double speedScale,
                   int nch, float* wetOut, double& outK,
                   double targetPullSamples = 0.0) noexcept
    {
        const double tTarget = juce::jlimit (2.0, (double) maxDelay, targetDelaySamples);
        const double vTarget = 1.0 / tTarget;
        const double vMin = 1.0 / (double) maxDelay;
        const double vMax = 0.5;

        double vRef = vInit;
        if (filled)
        {
            const int64_t seg = diffCoord (coord[(size_t) ((nr + 1) & mask)], coord[(size_t) (nr & mask)]);
            if (seg > 0) vRef = (double) seg / (double) kFixedOne;
        }

        const double clampedMotorMs = juce::jmax (1.0, motorMs);
        if (std::abs (motorMsCached - clampedMotorMs) > 1.0e-6)
        {
            const double cur = motorSm.getCurrentValue();
            motorMsCached = clampedMotorMs;
            motorSm.reset (sr, motorMsCached * 0.001);
            motorSm.setCurrentAndTargetValue (cur);
        }

        // Keep instantaneous pitch shift inside [0.25x, 4x] (±2 octaves) on extreme jumps
        const double vClamped = juce::jlimit (std::max (vMin, 0.25 * vRef),
                                              std::min (vMax, 4.0 * vRef),
                                              vTarget);
        motorSm.setTargetValue (vClamped);
        vMotor = motorSm.getNextValue();

        const double vNow = juce::jlimit (vMin, vMax, vMotor * modRatio * speedScale);
        travel += vNow;
        const uint64_t vFixed = std::max<uint64_t> (1, (uint64_t) std::llround (vNow * (double) kFixedOne));

        xw += vFixed;
        coord[(size_t) (nw & mask)] = xw;
        const uint64_t xr = xw - kFixedOne;

        if (! filled && diffCoord (xr, coord[(size_t) (kFirstReal & mask)]) >= 0)
            filled = true;

        if (! filled)
        {
            const double xwNorm = (double) xw / (double) kFixedOne;
            lastDelaySamples = (double) (nw - kFirstReal) + std::max (0.0, 1.0 - xwNorm) / std::max (vInit, 1.0e-12);
            lastPitchRatio = vNow / std::max (vInit, 1.0e-12);
            lastPitchRatio = applyPull (targetPullSamples, lastDelaySamples, lastPitchRatio);
            lastDelaySamples += pullOffset;
            lastReadPos = (double) kFirstReal;
            outK = lastPitchRatio;
            for (int ch = 0; ch < nch; ++ch) wetOut[ch] = 0.0f;
            return;
        }

        const juce::int64 firstValid = std::max<juce::int64> (kFirstReal, nw - (juce::int64) capacity + 2);
        if (nr < firstValid) nr = firstValid;

        // Exponential search + bisection forward from previous nr (DAFx-18 Sec. 3.6)
        juce::int64 lo = nr;
        juce::int64 hi = nw;
        if (diffCoord (coord[(size_t) (lo & mask)], xr) <= 0)
        {
            juce::int64 step = 2;
            while (lo + step < nw)
            {
                if (diffCoord (coord[(size_t) ((lo + step) & mask)], xr) > 0)
                {
                    hi = lo + step;
                    break;
                }
                lo += step;
                step <<= 1;
            }
            while (hi - lo > 1)
            {
                const juce::int64 mid = lo + ((hi - lo) >> 1);
                if (diffCoord (coord[(size_t) (mid & mask)], xr) <= 0)
                    lo = mid;
                else
                    hi = mid;
            }
            nr = lo;
        }

        if (nr > nw - 2) nr = nw - 2;

        const uint64_t v0 = coord[(size_t) (nr & mask)];
        const uint64_t v1 = coord[(size_t) ((nr + 1) & mask)];
        const int64_t seg = diffCoord (v1, v0);
        const int64_t rem = diffCoord (xr, v0);
        const double nu = seg > 0 ? juce::jlimit (0.0, 1.0, (double) rem / (double) seg) : 0.0;
        const double segSpeed = seg > 0 ? (double) seg / (double) kFixedOne : vNow;

        const double baselinePos = (double) nr + nu;
        const double K = applyPull (targetPullSamples, (double) nw - baselinePos,
                                    vNow / std::max (segSpeed, 1.0e-12));
        const double pos = baselinePos - pullOffset;

        lastDelaySamples = (double) nw - pos;
        lastPitchRatio = K;
        lastReadPos = pos;
        outK = K;

        const auto readIndex = pullOffset == 0.0 ? nr : (juce::int64) std::floor (pos);
        const double readRate = (nw - readIndex < 64) ? std::min (K, 1.999) : K;
        const juce::int64 readFirst = std::max<juce::int64> (0, nw - (juce::int64) capacity + 1);
        for (int ch = 0; ch < nch; ++ch)
            wetOut[ch] = pos < 0.0 ? 0.0f : resampler.read (buf, pyramid, pos, readRate, ch, readFirst, nw);
    }

    void stepWrite (int nch, const float* sampleIn) noexcept
    {
        const int wIdx = (int) (nw & mask);
        for (int ch = 0; ch < nch; ++ch)
            buf.getWritePointer (ch)[wIdx] = sampleIn[ch];
        ++nw;
        pyramid.update (buf, nw);
    }

    double getDelaySamples() const noexcept { return lastDelaySamples; }
    double getPitchRatio()   const noexcept { return lastPitchRatio; }
    double getReadPosition() const noexcept { return lastReadPos; }
    double getPullSamples()  const noexcept { return pullOffset; }
    double getTravel()       const noexcept { return travel; }
    bool   isFilled()        const noexcept { return filled; }

private:
    double applyPull (double target, double baselineDelay, double pitch) noexcept
    {
        if (target == 0.0 && pullGoal == 0.0 && pullOffset == 0.0) return pitch;

        const double room = std::max (0.0, maxDelay - baselineDelay);
        target = std::min (target, room);
        const double coefficient = target > pullGoal ? pullAttack : pullRelease;
        pullGoal += coefficient * (target - pullGoal);

        // Move the audible head while the motor and its reference head track the baseline.
        // Limit the head's advance and retreat so a sharp gesture cannot reverse playback.
        const double step = coefficient * (pullGoal - pullOffset);
        const double previous = pullOffset;
        pullOffset = juce::jlimit (0.0, room,
            pullOffset + juce::jlimit (std::min (0.0, pitch - 4.0), std::max (0.0, pitch - 0.25), step));
        if (target == 0.0 && pullOffset < 1.0e-5 && pullGoal < 1.0e-5)
            pullOffset = pullGoal = 0.0;

        return pitch - (pullOffset - previous);
    }

    static int64_t diffCoord (uint64_t a, uint64_t b) noexcept
    {
        return static_cast<int64_t> (a - b);
    }

    double sr = 44100.0;
    int    maxDelay = 1;
    int    capacity = 0;
    int    mask = 0;

    juce::AudioBuffer<float> buf;
    PlaybackPyramid          pyramid;
    std::vector<uint64_t>    coord;

    juce::int64 nr = kFirstReal, nw = kInitPad;
    uint64_t    xw = 0;
    bool        filled = false;
    double      vInit = 1.0 / 24000.0;
    double      vMotor = 1.0 / 24000.0;
    double      motorMsCached = 20.0;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Multiplicative> motorSm { 1.0 / 24000.0 };
    double      lastDelaySamples = 24000.0;
    double      lastPitchRatio = 1.0;
    double      lastReadPos = 0.0;
    double      pullAttack = 0.0, pullRelease = 0.0;
    double      pullGoal = 0.0, pullOffset = 0.0;
    double      travel = 0.0;
};
} // namespace leday
