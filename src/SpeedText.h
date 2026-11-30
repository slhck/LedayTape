#pragma once

#include <juce_core/juce_core.h>
#include <locale>
#include <optional>
#include <cmath>
#include <sstream>

namespace leday
{
inline std::optional<float> parseSpeed (juce::String text)
{
    text = text.trim().toLowerCase();
    bool semitones = false;
    for (const auto* suffix : { "semitones", "semitone", "semi", "st", "s", "x" })
        if (text.endsWith (suffix))
        {
            semitones = juce::String (suffix) != "x";
            text = text.dropLastCharacters ((int) juce::String (suffix).length()).trim();
            break;
        }
    auto number = [] (juce::String token) -> std::optional<double>
    {
        token = token.trim();
        if (token.startsWithChar ('+')) token = token.substring (1);
        if (token.startsWithChar ('+') || ! token.containsOnly ("0123456789.e-+"))
            return std::nullopt;
        std::istringstream stream (token.toStdString());
        stream.imbue (std::locale::classic());
        double value = 0.0;
        stream >> std::noskipws >> value;
        if (stream.fail() || ! stream.eof() || ! std::isfinite (value))
            return std::nullopt;
        return value;
    };
    const int slash = text.indexOfChar ('/');
    auto value = number (slash < 0 ? text : text.substring (0, slash));
    if (! value) return std::nullopt;
    if (slash >= 0)
    {
        if (semitones) return std::nullopt;
        const auto denominator = number (text.substring (slash + 1));
        if (! denominator || *denominator <= 0.0) return std::nullopt;
        *value /= *denominator;
    }
    if (semitones) *value = std::exp2 (*value / 12.0);
    if (! std::isfinite (*value) || *value <= 0.0) return std::nullopt;
    return (float) juce::jlimit (0.25, 4.0, *value);
}
} // namespace leday
