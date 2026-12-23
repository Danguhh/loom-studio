#pragma once
#include "Widgets.h"
#include "../app/Session.h"

namespace loom
{
class MixView : public Component, private Session::Listener
{
public:
    explicit MixView (Session&);
    ~MixView() override;
    void paint (Graphics&) override;
    void resized() override;
    bool key (const KeyPress&);

private:
    struct Strip : Component, SettableTooltipClient
    {
        Strip (MixView&, int id);
        MixView& v;
        int id;
        Knob pan;
        std::vector<std::unique_ptr<Knob>> sends;
        std::vector<int> buses;
        MeterState meter;
        int gesture = 0;
        float faderStart = 0, shownGain = 0;
        ParamRef gainRef() const { return { ParamRef::trackGain, id }; }
        bool dragging = false;
        Rectangle<int> name, fx, sendArea, out, mute, solo, fader, meterArea, readout;
        void paint (Graphics&) override;
        void resized() override;
        bool showSend (size_t) const;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;

        void mouseUp (const MouseEvent&) override
        {
            dragging = false;
            repaint();
        }

        void mouseDoubleClick (const MouseEvent&) override;
        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails&) override;
        void mouseMove (const MouseEvent& e) override;

        const MixTrack* track() const { return v.s.project().track (id); }

        void menu();
        void outputMenu();
    };

    struct EffectCard : Component
    {
        EffectCard (MixView&, int trackId, int effectId);
        MixView& v;
        int track, id;
        EffectType type;
        Btn power { "Bypass", Icon::power }, more { "Preset, order and removal", Icon::more };
        Dropdown preset, side;
        Btn openPlugin { "Open", Btn::filled };
        bool missing = false;
        bool sidechains() const;
        void sideMenu();
        std::vector<std::unique_ptr<Knob>> knobs;
        struct Curve;
        std::unique_ptr<Component> curve;
        float shownGr = 0;
        void paint (Graphics&) override;
        void resized() override;
        int idealHeight() const;
        const Effect* fx() const;
        void sync();
        void menu();
        void tick();
    };

    static constexpr int stripW = 98;
    int inspectorW = 344;
    void projectChanged() override;
    void viewChanged() override;
    void frame() override;
    void rebuild();
    void rebuildInspector();
    void addEffectMenu (Component& below, int track);
    void layoutInspector();
    Session& s;
    Viewport stripPort, fxPort;
    Component stripBody, fxBody;
    std::vector<std::unique_ptr<Strip>> strips;
    std::unique_ptr<Strip> masterStrip;
    std::vector<std::unique_ptr<EffectCard>> cards;
    Btn addBus { Icon::plus, "Bus", Btn::filled }, addFx { Icon::plus, "Add effect", Btn::filled },
        resetLoudness { "Reset", Btn::plain };
    std::vector<int> shownTracks, shownFx, shownBuses;
    int inspected = -1, frames = 0;
    std::unique_ptr<Splitter> split;
};
}
