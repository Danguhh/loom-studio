#pragma once
#include "../engine/Instruments.h"
#include "../model/Project.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace loom
{
// One running VST3 plugin. Created, configured and destroyed on the message thread, played on the audio thread.
class PluginUnit : private juce::AudioProcessorListener, private juce::AudioPlayHead
{
public:
    struct Time
    {
        double bpm = 120, tick = 0, ticksPerSample = 0;
        bool rolling = false;
        int sigNum = 4, sigDen = 4;
    };

    // Takes ownership. The returned pointer may be released on any thread.
    static std::shared_ptr<PluginUnit> wrap (std::unique_ptr<juce::AudioPluginInstance>, bool offline);
    ~PluginUnit() override;

    void prepare (double sampleRate); // no-op when nothing changed

    // --- audio thread ---
    // Instruments overwrite the buffers, effects work in place. The key is the sidechain signal, or null.
    void process (float* l, float* r, int n, const NoteEvent*, int numEvents, const float* keyL, const float* keyR, const Time&);
    void setParameter (int index, float value);

    int latency() const { return delay; }

    // --- message thread ---
    juce::String state() const;
    void setState (const juce::String& base64);
    int numParams() const;
    juce::String paramName (int) const;
    juce::String paramText (int) const;
    float param (int) const;

    juce::AudioPluginInstance& instance() { return *plugin; }

    bool hasSideInput() const { return sideChannels > 0; }

    std::atomic<int> lastTouched { -1 };       // parameter moved last in the plugin's own window
    std::atomic<bool> touched { false };       // something changed since this was last cleared
    std::atomic<bool> latencyChanged { false };

private:
    PluginUnit (std::unique_ptr<juce::AudioPluginInstance>, bool offline);
    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float) override;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
    juce::Optional<PositionInfo> getPosition() const override;
    void addNote (const NoteEvent&, int n);

    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    double rate = 0;
    int mainIn = 0, mainOut = 0, sideStart = 0, sideChannels = 0;
    bool instrument = false;
    std::atomic<int> delay { 0 };
    std::atomic<bool> settingState { false };
    Time time;

    struct Sounding
    {
        int pitch = -1;
        int64_t left = -1; // samples until the note ends, -1 = held
    };

    Sounding notes[64];
};

// How the engine gets at plugins without knowing where they come from.
struct PluginProvider
{
    virtual ~PluginProvider() = default;
    // Live units are shared by project and id. Offline ones are private copies in their saved state. Null when missing.
    virtual std::shared_ptr<PluginUnit> unitFor (uint32_t epoch, int id, const PluginSlot&, double sampleRate, bool offline) = 0;
    static inline PluginProvider* current = nullptr;
};
}
