#pragma once
#include "Widgets.h"
#include "../app/Session.h"
#include "../app/Updater.h"
#include "../engine/Renderer.h"

namespace loom
{
struct Command
{
    String name, hint;
    KeyPress key;
    std::function<void()> run;
};

// Dimmed layer over the whole window holding one centred panel.
class Modal : public Component
{
public:
    Modal (std::unique_ptr<Component> content, std::function<void()> onDismiss, bool nearTop = false);
    void paint (Graphics&) override;
    void resized() override;

    void mouseDown (const MouseEvent&) override
    {
        if (dismiss)
            dismiss();
    }

    bool keyPressed (const KeyPress&) override;
    std::unique_ptr<Component> panel;

private:
    std::function<void()> dismiss;
    bool top;
};

class CommandPalette : public Component, private ListBoxModel, private KeyListener
{
public:
    CommandPalette (std::vector<Command>, std::function<void()> close);
    void paint (Graphics&) override;
    void resized() override;

    void parentHierarchyChanged() override
    {
        if (isShowing())
            search.grabKeyboardFocus();
    }

    void visibilityChanged() override { parentHierarchyChanged(); }

private:
    int getNumRows() override { return (int) shown.size(); }

    void paintListBoxItem (int, Graphics&, int, int, bool) override;

    void listBoxItemClicked (int row, const MouseEvent&) override { choose (row); }

    void filter();
    void choose (int);
    bool keyPressed (const KeyPress&, Component*) override;
    std::vector<Command> all;
    std::vector<int> shown;
    std::function<void()> close;
    TextEditor search;
    ListBox list;
};

class MessagePanel : public Component
{
public:
    MessagePanel (String title, String body, std::vector<std::pair<String, std::function<void()>>> buttons,
                  std::function<void()> close);
    void paint (Graphics&) override;
    void resized() override;
    bool keyPressed (const KeyPress&) override;

private:
    String title, body;
    std::vector<std::unique_ptr<Btn>> buttons;
};

class ExportPanel : public Component, private Thread, private Timer
{
public:
    ExportPanel (Session&, std::function<void()> close);
    ~ExportPanel() override;

    bool busy() const { return isThreadRunning(); }

    void paint (Graphics&) override;
    void resized() override;

private:
    void run() override;
    void timerCallback() override;
    void begin();
    void update();

    struct Line
    {
        String label;
        Component* c;
    };

    Session& s;
    std::function<void()> close;
    Segmented range, format, depth;
    Dropdown rate, tail;
    Knob normalise, dither, stems;
    Btn go { "Export", Btn::primary }, cancel { "Cancel", Btn::filled }, reveal { "Show in folder", Btn::filled };
    RenderSettings settings;
    std::atomic<double> progress { -1 };
    RenderResult result;
    bool finished = false;
    int bits = 24;
    Project copy;
    File target;
    std::unique_ptr<FileChooser> chooser;
    float norm = 0, dith = 1, stem = 0;
};

// What changed in each version, with the button to update when there is a newer one.
class UpdatePanel : public Component, private Timer
{
public:
    UpdatePanel (Session&, Updater&, std::function<void()> install, std::function<void()> close);
    ~UpdatePanel() override;
    void paint (Graphics&) override;
    void resized() override;

private:
    struct Notes;
    void refresh();
    void timerCallback() override { repaint(); } // while downloading

    Session& s;
    Updater& u;
    std::function<void()> install;
    String title, detail;
    std::unique_ptr<Notes> notes;
    juce::Viewport view;
    Btn go { "Update now", Btn::primary }, later { "Later", Btn::filled };
    Knob automatic;
    float autoCheck = 1;
};

// Installed VST3 plugins, the folders they are looked for in, and the ones that failed.
class PluginsPanel : public Component, private ListBoxModel, private Timer
{
public:
    PluginsPanel (Session&, std::function<void()> close);
    void paint (Graphics&) override;
    void resized() override;

private:
    int getNumRows() override { return (int) rows.size(); }

    void paintListBoxItem (int, Graphics&, int, int, bool) override;
    void timerCallback() override;
    void refresh();
    void folderMenu();

    struct Row
    {
        String name, detail;
        bool failed;
    };

    Session& s;
    std::vector<Row> rows;
    int found = 0;
    bool wasScanning = false;
    ListBox list;
    Dropdown folders;
    Btn scan { Icon::refresh, "Look for new plugins", Btn::filled }, unblock { "Allow it again", Btn::filled }, done { "Done", Btn::primary };
    std::unique_ptr<FileChooser> chooser;
};

class SettingsPanel : public Component
{
public:
    SettingsPanel (Session&, std::function<void()> close, std::function<void()> appearanceChanged);
    void paint (Graphics&) override;
    void resized() override;

private:
    void refresh();
    void apply (std::function<void (AudioDeviceManager::AudioDeviceSetup&)>);
    Session& s;
    std::function<void()> appearance;
    Dropdown driver, device, rate, buffer, input, inputChannel, midi, scale, base, accent, renderer;
    Btn test { "Play test tone", Btn::filled }, panel { "Driver panel", Btn::filled }, done { "Done", Btn::primary };
    String error;
};
}
