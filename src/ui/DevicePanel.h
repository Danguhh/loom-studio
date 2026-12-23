#pragma once
#include "Widgets.h"
#include "../app/Session.h"

namespace loom
{
// Editor for the selected channel's instrument.
class DevicePanel : public Component, private Session::Listener, public DragAndDropTarget, public FileDragAndDropTarget
{
public:
    explicit DevicePanel (Session&);
    ~DevicePanel() override;
    void paint (Graphics&) override;
    void resized() override;
    std::function<void()> onCollapse, onExpand;
    static constexpr int compactHeight = 148;

    bool expanded() const { return more.getToggleState(); }

    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        const auto t = d.description.toString();
        return t.startsWith ("sample|") || t.startsWith ("inst|") || t.startsWith ("plugin|");
    }

    void itemDropped (const SourceDetails&) override;

    bool isInterestedInFileDrag (const StringArray& f) override { return anyAudio (s, f); }

    void filesDropped (const StringArray&, int, int) override;

private:
    // Waveform with draggable start/end for the sampler; response and envelope curves for synths.
    struct Visual : Component, SettableTooltipClient
    {
        explicit Visual (Session& x) : s (x) {}

        Session& s;
        int dragging = 0, gesture = 0, slice = -1, hoverSlice = -1;
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void mouseMove (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;
        void mouseDoubleClick (const MouseEvent&) override;

        void mouseExit (const MouseEvent&) override
        {
            hoverSlice = -1;
            repaint();
        }

    private:
        void paintChop (Graphics&, const Channel&);
        void paintSound (Graphics&, const Channel&);
        int markerAt (const Channel&, int x) const;
        int sliceAt (const Channel&, int x) const;
        void playSlice (int);

        // A short note rendered with the real instrument, kept until a knob moves.
        std::shared_ptr<Sample> sound;
        std::vector<float> soundParams;
        InstrumentType soundType {};
        int soundRoot = 0;
    };

    void sliceMenu();

    void projectChanged() override;

    void viewChanged() override { projectChanged(); }

    void frame() override;
    void rebuild();
    void step (int);

    int nameWidth() const { return getWidth() < 1000 ? 104 : 168; }

    int matchingPreset() const;
    Session& s;
    Visual visual { s };
    Dropdown typeBox, presetBox, sliceBox;
    Btn prev { "Previous preset", Icon::chevronLeft }, next { "Next preset", Icon::chevronRight },
        more { Icon::sliders, "All controls", Btn::plain }, chop { Icon::scissors, "Chop", Btn::filled },
        write { "Write to pattern", Btn::filled }, openPlugin { "Open plugin", Btn::primary }, autoPlugin { "Automate", Btn::filled }, collapse { "Hide instrument panel", Icon::chevronDown };

    struct Section
    {
        String name;
        Rectangle<int> area;
        std::vector<int> params;
    };

    std::vector<Section> sections;
    std::vector<std::unique_ptr<Knob>> knobs;
    Component body;
    Viewport viewport;
    int shownChannel = -1;
    bool shownMissing = false;
    InstrumentType shownType {};
    int lastPreset = 0;
};
}
