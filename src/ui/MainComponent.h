#pragma once
#include "TransportBar.h"
#include "Browser.h"
#include "DevicePanel.h"
#include "BeatView.h"
#include "ComposeView.h"
#include "ArrangeView.h"
#include "MixView.h"
#include "Dialogs.h"
#include "HomeView.h"
#include "HelperPanel.h"
#include "PluginWindow.h"

namespace loom
{
class MainComponent : public Component, public DragAndDropContainer, public FileDragAndDropTarget, private Session::Listener
{
public:
    explicit MainComponent (Session&, LoomLook&);
    ~MainComponent() override;
    void paint (Graphics&) override;
    void resized() override;
    bool keyPressed (const KeyPress&) override;
    bool keyStateChanged (bool) override;
    void openFile (const File&);
    void requestQuit();
    void applyAppearance();
    static void applyScale (Session&);
    static constexpr int minWidth = 1100, minHeight = 640;
    void started();
    std::function<void()> onTitleChange;

    bool isInterestedInFileDrag (const StringArray& f) override { return f.size() > 0 && knownFile (f[0]); }

    void filesDropped (const StringArray& f, int, int) override { openAny (File (f[0])); }

    void openAny (const File&); // beats, FL Studio projects and MIDI files

private:
    void viewChanged() override;

    void projectChanged() override
    {
        if (onTitleChange)
            onTitleChange();
    }

    void frame() override;
    static bool knownFile (const String& f) { return f.endsWithIgnoreCase (".loom") || f.endsWithIgnoreCase (".flp") || f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi"); }
    void importFl (const File&);
    void addMidi (const File&);
    void saveMidi (bool song);
    void choose (const String& title, const String& pattern, const String& key, std::function<void (const File&)>);
    void pluginList();
    void buildCommands();
    void showModal (std::unique_ptr<Component>, bool top = false, bool dismissable = true);
    void closeModal();
    void updates();
    void offerUpdate();
    void installUpdate();
    void message (const String&, const String&, std::vector<std::pair<String, std::function<void()>>> = {});
    void toast (const String&);
    void mainMenu (Component&);
    void palette();
    void newProject();
    void startFrom (Project, Workspace, bool unsaved = false);
    void openDemo();
    void showHome (bool);
    void renameBeat (File, const String& now);
    void deleteBeat (const File&);
    void forget (const File& gone, const File& now = {});
    void open();
    void save (bool as, std::function<void()> then = {});
    void guardUnsaved (std::function<void()>);
    void remember (const File&);
    void detachMixer();
    bool shown (const char* panel, bool def) const;
    void toggle (const char* panel, bool def);
    String wsKey (const char*) const;
    void run (const String& name);
    Session& s;
    LoomLook& look;
    TransportBar transport;
    Browser browser;
    BeatView beat;
    ComposeView compose;
    ArrangeView arrange;
    std::unique_ptr<MixView> mix;
    DevicePanel device;
    HelperPanel helper;
    HomeView home;
    Splitter split { true }, hsplit { false };
    std::vector<Command> commands;
    Updater updater;
    std::unique_ptr<Modal> modal;
    std::unique_ptr<FileChooser> chooser;
    std::unique_ptr<DocumentWindow> mixWindow;
    TooltipWindow tips { this, 600 };
    VBlankAttachment vblank;
    double lastFrame = 0;
    String toastText;
    float toastAlpha = 0;
    int browserW = 256, deviceH = 260;
    bool begun = false; // something has been opened or created since launch
    std::map<int, int> keysDown;
    int knownPlugins = 0;
    PluginWindows pluginWindows { s, *this }; // last, so the windows close before anything they use
};
}
