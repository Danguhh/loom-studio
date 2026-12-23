// Two tiny VST3 plugins with exactly known behaviour, used to test hosting. Never shipped.
#include <juce_audio_processors/juce_audio_processors.h>

struct TestPlugin : juce::AudioProcessor
{
#if JucePlugin_IsSynth
    TestPlugin() : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo()))
#else
    TestPlugin()
        : AudioProcessor (BusesProperties()
                              .withInput ("In", juce::AudioChannelSet::stereo())
                              .withOutput ("Out", juce::AudioChannelSet::stereo())
                              .withInput ("Key", juce::AudioChannelSet::stereo(), false))
#endif
    {
        addParameter (level = new juce::AudioParameterFloat ({ "level", 1 }, "Level", 0.0f, 1.0f, 0.5f));
    }

    void prepareToPlay (double r, int) override
    {
        rate = r;
        phase = env = 0;
        note = -1;
#if ! JucePlugin_IsSynth
        setLatencySamples (lag);
        line.setSize (2, lag);
        line.clear();
        at = 0;
#endif
    }

    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override
    {
#if JucePlugin_IsSynth
        // A sine that starts and stops exactly on its note events.
        auto it = m.begin();
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            for (; it != m.end() && (*it).samplePosition <= i; ++it)
            {
                const auto e = (*it).getMessage();
                if (e.isNoteOn())
                {
                    note = e.getNoteNumber();
                    phase = 0.25;
                }
                else if (e.isNoteOff() && e.getNoteNumber() == note)
                    note = -1;
            }
            const float x = note < 0 ? 0.0f : level->get() * (float) std::sin (phase * 2 * juce::MathConstants<double>::pi);
            phase += juce::MidiMessage::getMidiNoteInHertz (juce::jmax (0, note)) / rate;
            for (int c = 0; c < b.getNumChannels(); ++c)
                b.setSample (c, i, x);
        }
#else
        // Delays by the latency it reports, scales by twice the level, and goes silent while its side input is loud.
        auto main = getBusBuffer (b, true, 0), out = getBusBuffer (b, false, 0);
        const bool keyed = getBusCount (true) > 1 && getBus (true, 1)->isEnabled() && getBusBuffer (b, true, 1).getMagnitude (0, b.getNumSamples()) > 0.1f;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                const float x = main.getSample (c, i);
                out.setSample (c, i, keyed ? 0.0f : line.getSample (c, at) * 2 * level->get());
                line.setSample (c, at, x);
            }
            at = (at + 1) % lag;
        }
#endif
    }

    void releaseResources() override {}
    const juce::String getName() const override { return JucePlugin_Name; }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return JucePlugin_WantsMidiInput; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override
    {
        struct Editor final : juce::GenericAudioProcessorEditor
        {
            using GenericAudioProcessorEditor::GenericAudioProcessorEditor;
            // Wine has no Direct2D composition, so draw in software.
            void parentHierarchyChanged() override
            {
                if (auto* peer = getPeer())
                    peer->setCurrentRenderingEngine (0);
            }
        };
        return new Editor (*this);
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& b) override { juce::MemoryOutputStream (b, false).writeFloat (*level); }

    void setStateInformation (const void* d, int n) override
    {
        if (n >= 4)
            *level = juce::MemoryInputStream (d, (size_t) n, false).readFloat();
    }

    juce::AudioParameterFloat* level;
    double rate = 44100, phase = 0, env = 0;
    int note = -1, at = 0;
    static constexpr int lag = 480;
    juce::AudioBuffer<float> line;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestPlugin(); }
