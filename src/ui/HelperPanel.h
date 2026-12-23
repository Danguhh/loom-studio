#pragma once
#include "Widgets.h"
#include "../app/Session.h"
#include "../model/Coach.h"

namespace loom
{
// Suggestions for the current beat. Each one can be heard in place, compared with the beat as it is, and added.
class HelperPanel : public Component, private Session::Listener, private Timer
{
public:
    explicit HelperPanel (Session&);
    ~HelperPanel() override;
    void paint (Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    std::function<void()> onClose;

private:
    struct Card : Component
    {
        Card (HelperPanel&, coach::Suggestion);
        void paint (Graphics&) override;
        void resized() override;
        int heightFor (int width) const;
        void update();

        HelperPanel& v;
        coach::Suggestion idea;
        Btn listen { Icon::play, "Listen", Btn::filled }, add { "Add", Btn::primary }, another { "Another idea", Icon::refresh };
        Segmented compare;
    };

    void projectChanged() override;
    void viewChanged() override;
    void timerCallback() override;
    void rebuild();
    void layout();
    void play (Card&);
    void apply (Card&);
    void vary (Card&);
    coach::Suggestion find (const String& id) const;

    Session& s;
    Btn close { "Close the helper  (Ctrl+H)", Icon::close };
    Segmented areas;
    Dropdown style;
    Viewport viewport;
    Component list;
    std::vector<std::unique_ptr<Card>> cards;
    std::map<String, int> variation;
    String playing;
    int styleChoice = -1, lastPattern = 0;
};
}
