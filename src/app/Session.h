#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../model/Document.h"
#include "../engine/Engine.h"
#include "../host/PluginHost.h"
#include "Recorder.h"
#include <deque>

namespace loom
{
enum class Workspace
{
    beat,
    compose,
    arrange,
    mix
};

// Everything the interface shares: the document, the engine, the audio device and the
// (non-undoable) view selection. Lives on the message thread.
class Session : private juce::AudioIODeviceCallback, private juce::MidiInputCallback, private juce::AsyncUpdater
{
public:
    struct Listener
    {
        virtual ~Listener() = default;

        virtual void projectChanged() {}

        virtual void viewChanged() {}

        virtual void frame() {} // once per display frame
    };

    Session();
    ~Session() override;

    SamplePool pool;
    std::unique_ptr<PluginHost> plugins;
    Document doc;
    Engine engine;
    juce::AudioDeviceManager devices;

    juce::PropertiesFile& settings() { return *props; }

    juce::File dataDir() const { return data; }

    juce::ListenerList<Listener> listeners;

    const Project& project() const { return doc.project(); }

    void edit (const String& name, const std::function<void (Project&)>& fn, int gesture = 0) { doc.edit (name, fn, gesture); }

    // Selection. Setters notify viewChanged.
    Workspace workspace = Workspace::beat;
    int channelId = 0, patternId = 0, trackId = 0;
    int snap = stepTicks; // ticks, 0 = off
    bool typingKeyboard = false, metronome = false, recordArmed = false, looping = true;
    void setWorkspace (Workspace);
    void selectChannel (int);
    void selectPattern (int);
    void selectTrack (int);

    void viewChanged()
    {
        listeners.call ([] (Listener& l) { l.viewChanged(); });
    }

    const Channel* channel() const { return project().channel (channelId); }

    const Pattern* pattern() const { return project().pattern (patternId); }

    // Transport
    bool isPlaying() const { return engine.isPlaying(); }

    void togglePlay();
    void stop();
    void setRecordArmed (bool);
    void setMode (Engine::Mode);
    void setLooping (bool);
    void setMetronome (bool);
    double playhead() const;    // song tick, or tick inside the current pattern
    double patternTick() const; // where the selected pattern is sounding right now, or -1
    void seek (double tick);

    // Controls. While the song is the playback mode, an automated control shows and follows its line.
    float reading (const ParamRef&) const;
    void turn (const ParamRef&, float value, const String& name, int gesture);
    bool automated (const ParamRef&) const;
    void automate (const ParamRef&); // adds a line for it in the arrangement, or shows the one it has

    // Audio recording goes to one armed track of the arrangement.
    int recordLane = 0;
    String openInput (const String& name); // empty closes it; returns what went wrong
    void armLane (int laneId); // 0 disarms
    bool takeRunning() const { return takeStart >= 0; }
    double takeStart = -1; // song tick where the current take began
    float inputLevel() { return inputPeak.exchange (0); }
    bool hasInput() const;
    void setMonitoring (bool);
    bool monitoring() const { return settings_ ("monitorInput"); }
    StringArray inputChoices() const; // "1", "2", "1 + 2" ...
    void inputChanged();              // after the device or the input choice changed

    void capture(); // puts what was just played into the pattern, although record was off

    void audition (int channelId, int pitch, float velocity = 0.8f, int ticks = stepTicks * 2);
    void previewSample (const String& ref);
    SamplePtr lastPreview;

    // Auditioning plays another project, or an edited copy of this one, without touching the document. Any real edit
    // or transport action ends it.
    void beginAudition (Project, bool song, double from, int patternId = 0);
    void endAudition();
    void auditionOriginal (bool); // switch between the copy and the real project without stopping, for comparing

    bool auditioning() const { return guest.has_value(); }

    bool hearingOriginal() const { return original; }

    double auditionPosition() const; // 0..1 through the song or pattern being auditioned

    // Shared edits
    int addInstrument (InstrumentType); // first preset, with a sound to start from
    int addChannel (InstrumentType, int preset, const String& sample, const String& name);
    void setInstrument (int channelId, InstrumentType, int preset);
    void setSample (int channelId, const String& ref);
    int chopSample (const String& ref, const String& name); // new Chop channel with a slice at every hit
    void convertToChop (int channelId);
    void setSlices (int channelId, float sensitivity, int even); // even > 0 cuts into that many equal slices
    void writeSlices (int channelId); // one note per slice, in the original order and timing
    int addAudioClip (const String& ref, int laneId, int tick);
    int addPluginChannel (const juce::PluginDescription&);
    void setPlugin (int channelId, const juce::PluginDescription&);
    int addPluginEffect (int trackId, const juce::PluginDescription&);
    std::function<void()> showPluginList;    // where plugins are found and managed
    int revealLane = 0;                      // the arrangement scrolls to this lane next time it shows
    void refreshEngine() { triggerAsyncUpdate(); }
    std::function<void (int id)> openPlugin; // shows a plugin's own window; id of the channel or effect
    Project snapshot() const;                // the project with current plugin settings, for rendering
    void afterLoad(); // resets the selection to something valid

    // Audio device
    String openAudio(); // returns an error message or nothing
    void saveAudioSettings();

    bool audioRunning() const { return devices.getCurrentAudioDevice() != nullptr; }

    int dropouts() const;

    void onFrame();                             // called by the main window's refresh timer
    std::function<void (const String&)> notify; // brief status message

private:
    void validateSelection();
    void commitRecording();
    bool settings_ (const char* key) const { return props->getBoolValue (key, false); }
    void beginTake();
    void finishTake();
    static void place (Project&, int channelId, int patternId, const std::vector<Engine::Recorded>&, double base, int snap, bool fit);
    void handleAsyncUpdate() override;
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;

    void audioDeviceStopped() override {}

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

    static void analyse (Channel&, const Sample&, float sensitivity, int even);

    juce::File data;
    std::optional<Project> guest;
    bool original = false, guestSong = false;
    int guestPattern = 0;

    struct
    {
        Engine::Mode mode;
        double position;
    } before {};

    std::unique_ptr<juce::PropertiesFile> props;
    std::vector<float> scratch;
    double playStart = 0;
    Recorder recorder;
    std::atomic<int> inputLeft { 0 }, inputRight { 0 };
    std::atomic<float> inputPeak { 0 };
    double takeBegan = 0, takeLoopStart = 0, takeLoopEnd = 0;
    std::deque<Engine::Recorded> recent;
    std::map<int, int> lastWritten; // gesture and tick of automation being recorded
    double lastHint = 0;
    int recordGesture = 0, frames = 0;
    double lastFrame = 0, lastBackup = juce::Time::getMillisecondCounterHiRes();
    std::atomic<int> midiChannelId { 0 };
};

// Drop targets take sound files. Projects and MIDI files fall through to the main window.
inline bool anyAudio (const Session& s, const juce::StringArray& files)
{
    for (auto& f : files)
        if (s.pool.isAudioFile (juce::File (f)))
            return true;
    return false;
}
}
