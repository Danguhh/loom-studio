#pragma once
#include "Widgets.h"
#include "../app/Session.h"

namespace loom
{
class TransportBar : public Component, private Session::Listener
{
public:
    explicit TransportBar (Session&);
    ~TransportBar() override;
    void paint (Graphics&) override;
    void resized() override;
    std::function<void (Component&)> onMenu;
    std::function<void()> onSearch, onAudioClick, onSave, onHome, onHelper;
    void setHelper (bool on) { helper.setToggleState (on, dontSendNotification); }

private:
    void projectChanged() override;
    void viewChanged() override;
    void frame() override;

    struct Readout : Component, SettableTooltipClient
    {
        std::function<void (Graphics&, Rectangle<int>)> draw;
        std::function<void()> click;

        void paint (Graphics& g) override { draw (g, getLocalBounds()); }

        void mouseDown (const MouseEvent&) override
        {
            if (click)
                click();
        }
    };

    Session& s;
    Btn home { "All your beats  (Ctrl+Shift+H)", Icon::home }, helper { Icon::bulb, "Helper", Btn::plain },
        menuButton { "Menu", Icon::menu }, stop { "Stop (press again to return to the start)", Icon::stop },
        play { "Play or stop  (Space)", Icon::play },
        record { "Record notes from the keyboard or a MIDI controller  (R)", Icon::record }, loop { "Loop  (L)", Icon::loop },
        click { "Metronome  (K)", Icon::metronome },
        keysButton { "Play notes with the computer keyboard  (Ctrl+T)", Icon::keyboard }, undo { "Undo", Icon::undo },
        redo { "Redo", Icon::redo }, search { "Find any command  (Ctrl+K)", Icon::search };
    Segmented tabs, mode;
    NumberBox tempo;
    Readout position, title, status;
    MeterState meter;
    Rectangle<int> meterArea;
    String posText;
    bool showTime = false, wasPlaying = false;
    int frames = 0;
    float cpu = 0;
};
}
