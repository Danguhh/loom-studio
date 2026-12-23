#pragma once
#include "../model/Project.h"
#include "../model/Samples.h"
#include "Instruments.h"
#include "Effects.h"
#include "../host/PluginUnit.h"
#include "Workers.h"
#include <atomic>
#include <map>

namespace loom
{
// K-weighted loudness, sample peak and stereo correlation for the master bus.
class LoudnessMeter
{
public:
    void prepare (double sampleRate);
    void process (const float* l, const float* r, int n);

    void requestReset() { resetFlag = true; }

    std::atomic<float> momentary { -100 }, shortTerm { -100 }, integrated { -100 }, truePeakDb { -100 }, correlation { 0 };

private:
    dsp::Biquad pre, rlb;
    double sr = 44100, acc = 0, ll = 0, rr = 0, lr = 0;
    int count = 0, hop = 4410, blocks = 0;
    double ring[30] {};
    float histL[12] {}, histR[12] {}, tp = 0;
    std::vector<uint32_t> histogram; // gating blocks in 0.1 LU bins, -70..+10
    std::atomic<bool> resetFlag { false };
};

struct TrackMeter
{
    std::atomic<float> peakL { 0 }, peakR { 0 }, rms { 0 };
};

// Real-time engine. The message thread publishes immutable snapshots of the project;
// the audio thread swaps them in at a chunk boundary. The two never share a lock.
class Engine
{
public:
    enum class Mode
    {
        pattern,
        song
    };

    Engine();
    ~Engine();

    // --- message thread ---
    void prepare (double sampleRate); // audio must be stopped
    // With waitForStretch off, clips whose stretched audio is still being made play their last ready version.
    void setProject (const Project&, SamplePool&, bool waitForStretch = true);
    void collectGarbage();
    void play();
    void stop();
    void finish(); // ends the transport but lets every note ring out
    void seek (double tick);
    void setMode (Mode);
    void setPattern (int patternId);

    void setLooping (bool b) { looping = b; }

    void setMetronome (bool b) { metronome = b; }

    void setRecording (bool b) { recording = b; }

    // Keeps the song running past its last clip while audio is being recorded.
    void setOpenEnd (bool b) { openEnd = b; }

    void setOffline (bool b) { offline = b; } // private plugin copies, for rendering
    void setThreads (int n);                  // extra threads for channels and tracks; audio must be stopped
    void setMonitor (int trackId) { monitorTrack = trackId; } // plays the input through a track, 0 = off

    void preview (SamplePtr, float gain = 0.7f); // null stops the preview
    void panic();
    void watchSpectrum (int trackId); // feeds spectrumBuffer after that track's effects

    // --- any thread except the audio thread ---
    void noteOn (int channelId, int pitch, float velocity, int64_t durationSamples = -1);
    void noteOff (int channelId, int pitch);

    // --- audio thread ---
    void process (float* left, float* right, int numSamples, const float* inL = nullptr, const float* inR = nullptr);

    // --- readable from anywhere ---
    bool isPlaying() const { return playing; }

    double position() const { return shownPos; } // ticks; pattern mode is unwrapped

    Mode mode() const { return currentMode; }

    double sampleRate() const { return sr; }

    float cpuLoad() const { return load; }

    int dropouts() const { return overruns; }

    juce::StringArray missingPlugins; // found out by the last setProject; they pass sound through or stay silent
    int masterLatency() const; // samples between the sequencer and the output, plugin delay included
    int latency (int trackId) const;

    int64_t clock() const { return sampleClock; }          // samples processed so far
    int64_t startClock() const { return startedAt; }       // clock value at which playback last began
    TrackMeter* meter (int trackId);
    float reduction (int effectId) const;
    LoudnessMeter loudness;
    std::atomic<uint32_t> channelHits[256] {}; // bumped on every note, for activity lights

    static constexpr int spectrumSize = 4096;
    float spectrumBuffer[spectrumSize] {};
    std::atomic<int> spectrumWrite { 0 };

    struct Recorded
    {
        int channelId, pitch;
        float velocity;
        double start, end;
        bool armed;   // record was on; otherwise the note is only remembered for Capture
        bool rolling; // timed by the song position, otherwise by the sample clock
    };

    std::vector<Recorded> takeRecorded();

    // Offline capture of each mixer track's post-fader output (used for stem export).
    std::function<void (int trackId, const float*, const float*, int)> trackTap;

private:
    struct ChannelNode;
    struct TrackNode;
    struct EffectNode;
    struct State;
    struct Command;
    void publish (State*);
    void push (const Command&);
    void processChunk (float* l, float* r, int n, const float* inL, const float* inR);
    void automate (State&);
    void runTrack (State&, int index, int n);
    void runJobs (int count, void (*) (void*, int), void*);
    void runCommand (const Command&);
    void sequence (State&, int n);
    void schedulePattern (State&, int patternIndex, double a, double b, double offsetSamples, double clipEnd, double minLocal,
                          uint32_t salt);
    void addEvent (ChannelNode&, const NoteEvent&);
    void allNotesOff (State&, NoteEvent::Type);

    double sr = 44100;
    std::map<int, std::shared_ptr<ChannelNode>> channelNodes;
    std::map<int, std::shared_ptr<TrackNode>> trackNodes;
    std::map<int, std::shared_ptr<EffectNode>> effectNodes;
    std::atomic<State*> pending { nullptr };
    State* active = nullptr;
    static constexpr int retireSize = 256;
    juce::AbstractFifo retireFifo { retireSize };
    State* retired[retireSize] {};
    static constexpr int commandSize = 1024;
    juce::AbstractFifo commandFifo { commandSize };
    std::unique_ptr<Command[]> commands;
    juce::SpinLock commandLock;
    static constexpr int recordSize = 1024;
    juce::AbstractFifo recordFifo { recordSize };
    std::unique_ptr<Recorded[]> records;

    std::atomic<bool> playing { false }, looping { true }, metronome { false }, recording { false }, openEnd { false };
    std::atomic<int> monitorTrack { 0 };
    std::atomic<int64_t> sampleClock { 0 }, startedAt { 0 };
    bool offline = false, parallel = false;
    std::unique_ptr<Workers> workers;
    std::atomic<double> shownPos { 0 };
    std::atomic<Mode> currentMode { Mode::pattern };
    std::atomic<int> currentPattern { 0 }, spectrumTrack { 0 }, overruns { 0 };
    std::atomic<float> load { 0 };

    // audio-thread state
    double pos = 0;
    uint32_t loopCount = 0;
    double fadeFrom = -1;
    SamplePtr previewHold[8];
    int previewSlot = 0; // message side keeps previews alive
    const Sample* previewNow = nullptr;
    double previewPos = 0;
    float previewGain = 0, previewFade = 1;
    const Sample* previewOld = nullptr;
    double previewOldPos = 0;
    float previewOldGain = 0;
    float clickPhase = 0, clickEnv = 0, clickHz = 1000;

    struct Held
    {
        bool on = false;
        int channelId = 0, pitch = 0;
        float velocity = 0;
        double start = 0;
        bool armed = false, rolling = false;
    };

    Held held[64];
    struct Block
    {
        State* s;
        Engine* e;
        int n;
        double tick;
        bool rolling;
    } block {};
};
}
