#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>
#include <vector>

namespace vspd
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
} // namespace vspd
