#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SpeedText.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>

// Replacing global new/delete lets the test prove processBlock never allocates.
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
struct FakePlayHead : juce::AudioPlayHead
{
    double ppq = 0.0;
    double bpm = 128.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (true);
        info.setBpm (bpm);
        info.setPpqPosition (ppq);
        info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return info;
    }
};

int failures = 0;
int checks = 0;
const char* currentTest = "";

void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("  FAIL [%s] %s\n", currentTest, what.toRawUTF8());
    }
}

void test (const char* name, const std::function<void()>& body)
{
    currentTest = name;
    const int before = failures;
    body();
    std::printf ("%s %s\n", failures == before ? "ok  " : "FAIL", name);
}

juce::StringArray registeredIds (juce::AudioProcessor& p)
{
    juce::StringArray ids;
    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            ids.add (rp->paramID);
    ids.sort (false);
    return ids;
}

juce::StringArray treeIds (const juce::ValueTree& tree)
{
    juce::StringArray ids;
    for (int i = 0; i < tree.getNumChildren(); ++i)
        if (tree.getChild (i).hasProperty ("id"))
            ids.add (tree.getChild (i).getProperty ("id").toString());
    ids.sort (false);
    return ids;
}

void setAll (LedayTapeProcessor& p, float normalised)
{
    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            rp->setValueNotifyingHost (normalised);
}

//==============================================================================
void testEmbeddedPresetsAreCurrent()
{
    LedayTapeProcessor p;
    auto& pm = p.getPresets();
    auto ids = registeredIds (p);
    ids.removeString (pid::pull);

    std::printf ("     %d embedded preset(s)\n", pm.numEmbedded());

    for (int i = 0; i < pm.numEmbedded(); ++i)
    {
        const auto name = pm.getName (i);
        check (name.isNotEmpty(), "preset " + juce::String (i) + " has a name");
        check (pm.apply (i), name + " applies");
        check (treeIds (pm.capture()) == ids, name + " parameter IDs match the stored set");
    }
}

void testFactoryPrograms()
{
    LedayTapeProcessor p;
    auto& state = p.getAPVTS();
    const char* names[] { "Default", "Warm Tape", "Slapback", "Dark Dub", "Dotted Eighth",
                          "Worn Tape", "Half Speed Wash", "Rising Fifths", "Reverse Bloom" };
    check (p.getNumPrograms() == (int) std::size (names), "all factory programs are embedded");
    check (state.getRawParameterValue (pid::saturation)->load() > 0.5f, "Tape saturation is the startup default");
    check (state.getRawParameterValue (pid::timeMode)->load() > 0.5f, "BEND is the startup default");
    for (int i = 0; i < p.getNumPrograms(); ++i)
    {
        if (i < (int) std::size (names))
            check (p.getProgramName (i) == names[i], "program order follows numbered preset files");
        p.setCurrentProgram (i);
        check (p.getCurrentProgram() == i, "host program selection is retained");
        check (state.getRawParameterValue (pid::saturation)->load() > 0.5f, "factory programs use Tape saturation");
        if (i > 0)
        {
            check (state.getRawParameterValue (pid::highCut)->load() > 0.0f, "effect presets use feedback high cut");
            check (state.getRawParameterValue (pid::timeMode)->load() > 0.5f, "effect presets bend time changes");
        }
        else
            for (auto* parameter : p.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                    check (std::abs (ranged->getValue() - ranged->getDefaultValue()) < 1.0e-6f,
                           ranged->paramID + " matches the Default program");

        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        bool finite = true;
        float peak = 0.0f;
        double tailEnergy = 0.0;
        for (int block = 0; block < 188; ++block)
        {
            for (int j = 0; j < 512; ++j)
            {
                const double time = (block * 512 + j) / 48000.0;
                const float input = time < 0.2 ? (float) (0.5 * std::exp (-12.0 * time)
                    * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * time)) : 0.0f;
                for (int ch = 0; ch < 2; ++ch) buffer.setSample (ch, j, input);
            }
            p.processBlock (buffer, midi);
            for (int j = 0; j < 512; ++j)
            {
                const float sample = buffer.getSample (0, j);
                finite = finite && std::isfinite (sample);
                peak = juce::jmax (peak, std::abs (sample));
                if (block > 24) tailEnergy += (double) sample * sample;
            }
        }
        check (finite && peak < 2.0f, p.getProgramName (i) + " renders a bounded signal");
        check (tailEnergy > 1.0e-6, p.getProgramName (i) + " produces an audible delay tail");
    }
}

void testRoundTrip()
{
    LedayTapeProcessor p;

    setAll (p, 0.37f);
    const auto snapshot = p.getPresets().capture().createCopy();

    setAll (p, 0.82f);
    check (treeIds (p.getPresets().capture()) == treeIds (snapshot), "same IDs after a change");

    p.getPresets().applyTree (snapshot);
    const auto restored = p.getPresets().capture();

    bool same = true;
    for (int i = 0; i < snapshot.getNumChildren(); ++i)
    {
        const auto want = snapshot.getChild (i);
        const auto id = want.getProperty ("id").toString();
        bool found = false;
        for (int j = 0; j < restored.getNumChildren(); ++j)
        {
            const auto got = restored.getChild (j);
            if (got.getProperty ("id").toString() != id) continue;
            found = true;
            const double a = want.getProperty ("value");
            const double b = got.getProperty ("value");
            if (std::abs (a - b) > 1.0e-4 * juce::jmax (1.0, std::abs (a))) same = false;
        }
        if (! found) same = false;
    }
    check (same, "apply -> capture -> compare round-trips");
}

void testNoPresetBleed()
{
    LedayTapeProcessor p;

    // "Preset A" moves everything away from the default
    setAll (p, 0.9f);
    const auto a = p.getPresets().capture().createCopy();

    // "Preset B" only carries the wet parameter — everything else must fall back to its
    // default, not stay at A's value.
    juce::ValueTree b ("PARAMS");
    juce::ValueTree wet ("PARAM");
    wet.setProperty ("id", pid::wet, nullptr);
    wet.setProperty ("value", 0.25, nullptr);
    b.addChild (wet, -1, nullptr);

    p.getPresets().applyTree (a);
    p.getPresets().applyTree (b);

    check (std::abs (p.getAPVTS().getRawParameterValue (pid::wet)->load() - 0.25f) < 1.0e-5f,
           "B's own value applied");

    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (rp->paramID != juce::String (pid::wet))
                check (std::abs (rp->getValue() - rp->getDefaultValue()) < 1.0e-5f,
                       rp->paramID + " reset to default, not left at A's value");
}

void testStateRoundTrip()
{
    LedayTapeProcessor p;
    setAll (p, 0.61f);

    juce::MemoryBlock block;
    p.getStateInformation (block);

    LedayTapeProcessor q;
    q.setStateInformation (block.getData(), (int) block.getSize());

    // compare snapped denormalised values: bools and choices only quantise on a round trip
    auto denorm = [] (juce::RangedAudioParameter* rp)
    {
        return rp->getNormalisableRange().snapToLegalValue (rp->convertFrom0to1 (rp->getValue()));
    };

    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param); rp != nullptr && rp->paramID != pid::pull)
            if (auto* other = q.getAPVTS().getParameter (rp->paramID))
                check (std::abs (denorm (rp) - denorm (other))
                         <= 1.0e-5f * juce::jmax (1.0f, std::abs (denorm (rp))),
                       rp->paramID + " restored ("
                         + juce::String (denorm (rp), 6) + " vs "
                         + juce::String (denorm (other), 6) + ")");
}

void testProcessorBasics()
{
    LedayTapeProcessor p;
    p.prepareToPlay (48000.0, 512);

    check (p.getLatencySamples() == 0, "reports zero latency");
    check (p.getTailLengthSeconds() > 0.0, "reports a tail");
    check (p.getNumPrograms() >= 1, "at least one program");

    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    bool finite = true;
    for (int b = 0; b < 200; ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                buf.setSample (ch, i, 0.3f * std::sin ((float) (b * 512 + i) * 0.01f));
        p.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                finite = finite && std::isfinite (buf.getSample (ch, i));
    }
    check (finite, "processBlock output is finite");
}
void testProcessBlockDoesNotAllocate()
{
    LedayTapeProcessor p;
    FakePlayHead playHead;
    p.setPlayHead (&playHead);
    p.getAPVTS().getParameter (pid::saturation)->setValue (1.0f);
    p.getAPVTS().getParameter (pid::wow)->setValue (0.5f);
    p.getAPVTS().getParameter (pid::highCut)->setValue (0.5f);
    p.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    p.processBlock (buf, midi);         // warm up outside the tracked window

    auto* speed = p.getAPVTS().getParameter (pid::speed);
    auto* time  = p.getAPVTS().getParameter (pid::timeMs);
    auto* sync  = p.getAPVTS().getParameter (pid::timeSync);
    auto* eq    = p.getAPVTS().getParameter (pid::eqOn);

    gAllocs.store (0);
    gTrackAllocs.store (true);

    for (int b = 0; b < 300; ++b)
    {
        speed->setValue ((float) (b % 100) / 100.0f);
        time->setValue ((float) (b % 37) / 37.0f);
        sync->setValue ((b % 2) == 0 ? 1.0f : 0.0f);
        eq->setValue ((b % 3) == 0 ? 1.0f : 0.0f);
        playHead.ppq = b * 512 * 128.0 / 60.0 / 48000.0;

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                buf.setSample (ch, i, 0.3f * std::sin ((float) (b * 512 + i) * 0.01f));

        p.processBlock (buf, midi);
        (void) p.getTailLengthSeconds();
    }

    gTrackAllocs.store (false);
    const int n = gAllocs.load();
    check (n == 0, "processBlock allocates nothing (" + juce::String (n) + " allocations)");
}
} // namespace

namespace
{
void testLegacyTapeDefaults()
{
    LedayTapeProcessor p;
    auto legacy = p.getAPVTS().copyState();
    const char* ids[] { pid::lowCut, pid::highCut, pid::wow, pid::flutter,
                       pid::motor, pid::splice, pid::saturation, pid::pull };
    for (auto* id : ids)
    {
        legacy.removeChild (legacy.getChildWithProperty ("id", id), nullptr);
        p.getAPVTS().getParameter (id)->setValueNotifyingHost (0.9f);
    }
    juce::MemoryBlock binary;
    juce::AudioProcessor::copyXmlToBinary (*legacy.createXml(), binary);
    p.setStateInformation (binary.getData(), (int) binary.getSize());
    for (auto* id : ids)
    {
        auto* parameter = p.getAPVTS().getParameter (id);
        check (std::abs (parameter->getValue() - parameter->getDefaultValue()) < 1.0e-6f,
               juce::String (id) + " defaults when loading a legacy session");
    }
}

void testPullAutomation()
{
    const auto render = [] (bool offline)
    {
        LedayTapeProcessor p;
        FakePlayHead playHead;
        p.setPlayHead (&playHead);
        p.setNonRealtime (offline);
        auto& state = p.getAPVTS();
        auto& pull = *state.getParameter (pid::pull);
        auto& division = *state.getParameter (pid::timeDiv);
        state.getParameter (pid::timeSync)->setValueNotifyingHost (1.0f);
        state.getParameter (pid::spacing)->setValueNotifyingHost (0.5f);
        p.prepareToPlay (48000.0, 512);

        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        std::vector<float> output;
        output.reserve (512 * 160);
        for (int b = 0; b < 160; ++b)
        {
            if (b == 64) pull.setValueNotifyingHost (0.8f);
            if (b == 74)
            {
                playHead.bpm = 150.0;
                division.setValueNotifyingHost (division.convertTo0to1 (5.0f));
            }
            if (b == 110) pull.setValueNotifyingHost (0.0f);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    buffer.setSample (ch, i, 0.2f * std::sin (0.039f * (float) (b * 512 + i)));

            p.processBlock (buffer, midi);
            playHead.ppq += 512.0 * playHead.bpm / (60.0 * 48000.0);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
            if (b == 105)
            {
                check (p.getEngine().getTapeMotion().pull > 0.79f, "headless automation applies the pull");
                check (std::abs (p.getEngine().getEffectiveTimeMs() - 296.0) < 0.1,
                       "pull follows the new tempo and note division");
            }
        }
        check (std::abs (p.getEngine().getEffectiveTimeMs() - 200.0) < 0.01,
               "release returns to the automated sync baseline");
        return output;
    };

    check (render (false) == render (true), "realtime and offline automation render identically");
}

void testMomentaryPullState()
{
    LedayTapeProcessor p;
    auto& pull = *p.getAPVTS().getParameter (pid::pull);
    pull.setValueNotifyingHost (0.75f);
    auto treeWithPull = p.getAPVTS().copyState();
    check (! p.getPresets().capture().getChildWithProperty ("id", pid::pull).isValid(),
           "presets omit the momentary adjustment");
    check (p.getPresets().applyTree (treeWithPull) && std::abs (pull.getValue()) < 1.0e-6f,
           "applying a preset clears even a supplied pull value");

    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (*treeWithPull.createXml(), state);
    pull.setValueNotifyingHost (0.5f);
    p.setStateInformation (state.getData(), (int) state.getSize());
    check (std::abs (pull.getValue()) < 1.0e-6f, "restoring state clears even a supplied pull value");
}

void testPullMouseGesture()
{
    struct GestureListener : juce::AudioProcessorParameter::Listener
    {
        void parameterValueChanged (int, float) override {}
        void parameterGestureChanged (int, bool starting) override { starting ? ++starts : ++ends; }
        int starts = 0, ends = 0;
    };

    LedayTapeProcessor p;
    p.prepareToPlay (48000.0, 512);
    auto& pull = *p.getAPVTS().getParameter (pid::pull);
    GestureListener listener;
    pull.addListener (&listener);
    {
        TapeTransport transport (p);
        transport.setSize (768, 173);
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> start { 384.0f, 121.0f };
        const auto eventAt = [&] (float distance, juce::ModifierKeys modifiers)
        {
            return juce::MouseEvent (source, start.translated (0.0f, distance), modifiers,
                                    0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                    &transport, &transport, now, start, now, 1, distance > 0.0f);
        };
        const juce::ModifierKeys down (juce::ModifierKeys::leftButtonModifier);
        transport.mouseDown (eventAt (0.0f, down));
        transport.mouseDrag (eventAt (21.0f, down));
        check (std::abs (pull.getValue() - 0.5f) < 1.0e-6f, "drag sets the Pull parameter");
        transport.mouseUp (eventAt (21.0f, {}));
        check (std::abs (pull.getValue()) < 1.0e-6f && listener.starts == 1 && listener.ends == 1,
               "release clears Pull and ends the host gesture");

        transport.mouseDown (eventAt (0.0f, down));
        transport.mouseDrag (eventAt (42.0f, down));
        p.setCurrentProgram (0);
        transport.mouseDrag (eventAt (50.0f, down));
        check (std::abs (pull.getValue()) < 1.0e-6f && listener.ends == 2,
               "preset changes cancel a held drag");

        transport.mouseDown (eventAt (0.0f, down));
        transport.mouseDrag (eventAt (35.0f, down));
    }
    check (std::abs (pull.getValue()) < 1.0e-6f && listener.starts == 3 && listener.ends == 3,
           "closing an editor mid-drag clears Pull and ends the gesture");
    pull.removeListener (&listener);
}

void testSpeedEntry()
{
    check (leday::parseSpeed ("1/2").value_or (0.0f) == 0.5f, "fraction selects half speed");
    check (leday::parseSpeed ("1/4 x").value_or (0.0f) == 0.25f, "fraction with unit selects quarter speed");
    check (leday::parseSpeed ("-12s").value_or (0.0f) == 0.5f, "semitones select half speed");
    check (leday::parseSpeed ("+1.5x").value_or (0.0f) == 1.5f, "signed decimal selects speed");
    check (leday::parseSpeed ("5e-1").value_or (0.0f) == 0.5f, "scientific notation selects speed");
    for (auto* text : { "", "garbage", "1/0", "1/2/3", "NaN", "inf", "0", "-2", "2oops",
                       "1,5", "1 2", "1e999", "0x1p0" })
        check (! leday::parseSpeed (text).has_value(), juce::String ("reject ") + text);
    LedayTapeProcessor p;
    EditorContent editor (p);
    auto* parameter = p.getAPVTS().getParameter (pid::speed);
    for (auto* child : editor.getChildren())
        if (auto* field = dynamic_cast<ValueField*> (child))
            if (field->getProperties()["help"].toString().startsWith ("Tape speed - type"))
            {
                field->onEdit ("1/2");
                check (std::abs (parameter->convertFrom0to1 (parameter->getValue()) - 0.5f) < 1.0e-6f,
                       "editor applies fraction");
                field->onEdit ("garbage");
                check (std::abs (parameter->convertFrom0to1 (parameter->getValue()) - 0.5f) < 1.0e-6f,
                       "editor leaves speed unchanged on invalid text");
            }
    check (std::abs (parameter->convertFrom0to1 (parameter->getValueForText ("1/2")) - 0.5f) < 1.0e-6f,
           "host and editor accept the same fraction syntax");
}
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI juceInit;

    std::printf ("LedayTape preset / parameter tests\n");

    test ("factory programs", testFactoryPrograms);
    test ("legacy tape defaults", testLegacyTapeDefaults);
    test ("headless Pull automation in realtime and offline", testPullAutomation);
    test ("momentary Pull state", testMomentaryPullState);
    test ("mouse Pull gestures and cancellation", testPullMouseGesture);
    test ("speed entry", testSpeedEntry);
    test ("embedded presets parse and match the registered parameter set", testEmbeddedPresetsAreCurrent);
    test ("apply -> capture round trip", testRoundTrip);
    test ("reset-then-overlay leaves nothing of the previous preset", testNoPresetBleed);
    test ("host state save/restore", testStateRoundTrip);
    test ("processor basics", testProcessorBasics);
    test ("processBlock does not allocate", testProcessBlockDoesNotAllocate);

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
