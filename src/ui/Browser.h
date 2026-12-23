#pragma once
#include "Widgets.h"
#include "../app/Session.h"

namespace loom
{
// Drag payloads used across the app:  "sample|<ref>"  "inst|<type>|<preset>"  "pattern|<id>"
void drawWaveform (Graphics&, const Sample&, Rectangle<float>, double fromSample, double toSample, Colour, bool stereo = false);

// The instruments grouped by what they are for, so the list stays short enough to read.
struct InstrumentGroup
{
    const char* name;
    std::vector<InstrumentType> types;
};

const std::vector<InstrumentGroup>& instrumentGroups();
void fillInstrumentMenu (PopupMenu&, std::optional<InstrumentType> ticked, std::function<void (InstrumentType)>);
void addPluginMenu (PopupMenu&, Session&, bool instruments, std::function<void (const juce::PluginDescription&)>);

class Browser : public Component, private Session::Listener, private Timer
{
public:
    explicit Browser (Session&);
    ~Browser() override;
    void paint (Graphics&) override;
    void resized() override;
    void rescan();

private:
    struct Row
    {
        enum Kind
        {
            header,
            sample,
            instrument,
            preset,
            pattern,
            plugin,
            action
        } kind;

        String text, ref;
        int depth = 0, a = 0, b = 0;
        bool open = false;
    };

    struct List : Component, TooltipClient
    {
        explicit List (Browser& b) : owner (b) {}

        Browser& owner;
        int hover = -1, down = -1;
        bool dragged = false;
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;
        void mouseDoubleClick (const MouseEvent&) override;

        void mouseMove (const MouseEvent& e) override
        {
            const int h = e.y / rowH;
            if (h != hover)
            {
                hover = h;
                repaint();
            }
        }

        void mouseExit (const MouseEvent&) override
        {
            hover = -1;
            repaint();
        }

        String getTooltip() override;
    };

    static constexpr int rowH = 28;
    void rebuild();
    void activate (const Row&);
    void rowMenu (const Row&);

    void projectChanged() override
    {
        if (tab == 2)
            rebuild();
    }

    void viewChanged() override;
    void timerCallback() override;
    void addFolder();
    void addSampleRows (const File& dir, int depth, const String& filter);

    Session& s;
    Segmented tabs;
    TextEditor search;
    Viewport viewport;
    List list { *this };
    Btn addFolderButton { Icon::folder, "Add sample folder", Btn::plain };
    std::vector<Row> rows;
    std::set<String> open;
    int tab = 0;
    String selected;
    std::unique_ptr<FileChooser> chooser;
    Rectangle<int> previewArea;
    int lastPattern = 0;
};
}
