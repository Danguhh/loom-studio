#include "TransportBar.h"

namespace loom
{
TransportBar::TransportBar (Session& x) : s (x)
{
    tabs.setItems ({ "Beat", "Compose", "Arrange", "Mix" }, true);
    tabs.tips = { "Channel rack and drum sequencer  (F1)", "Piano roll  (F2)", "Song timeline  (F3)", "Mixer and effects  (F4)" };
    tabs.onSelect = [this] (int i) { s.setWorkspace ((Workspace) i); };
    mode.setItems ({ "Pattern", "Song" });
    mode.tips = { "Play the current pattern", "Play the arrangement" };
    mode.onSelect = [this] (int i)
    {
        const bool was = s.isPlaying();
        if (was)
            s.stop();
        s.setMode (i == 0 ? Engine::Mode::pattern : Engine::Mode::song);
        if (was)
            s.togglePlay();
    };
    menuButton.onClick = [this]
    {
        if (onMenu)
            onMenu (menuButton);
    };
    home.onClick = [this] { onHome(); };
    helper.onClick = [this] { onHelper(); };
    helper.setTooltip ("Suggestions for this beat  (Ctrl+H)");
    stop.onClick = [this] { s.stop(); };
    play.onClick = [this] { s.togglePlay(); };
    search.onClick = [this]
    {
        if (onSearch)
            onSearch();
    };
    record.setTooltip ("Record  (R). To bring back something you just played without it, press Ctrl+Shift+R.");
    record.toggles().onColour = [] { return theme::c().record; };
    record.onClick = [this] { s.setRecordArmed (record.getToggleState()); };
    loop.toggles().onClick = [this] { s.setLooping (loop.getToggleState()); };
    click.toggles().onClick = [this] { s.setMetronome (click.getToggleState()); };
    keysButton.toggles().onClick = [this]
    {
        s.typingKeyboard = keysButton.getToggleState();
        s.viewChanged();
    };
    undo.onClick = [this] { s.doc.undo(); };
    redo.onClick = [this] { s.doc.redo(); };
    play.iconSize = 20;
    tempo.min = 20;
    tempo.max = 400;
    tempo.step = 1;
    tempo.pixelsPerStep = 3;
    tempo.size = 15;
    tempo.strong = true;
    tempo.setTooltip ("Tempo in BPM. Drag, or double-click to type. Hold Shift for fine steps.");
    tempo.get = [this] { return s.project().bpm; };
    tempo.set = [this] (double v, int g) { s.edit ("Tempo", [&] (Project& p) { p.bpm = v; }, g); };
    tempo.newGesture = [this] { return s.doc.newGesture(); };
    tempo.format = [] (double v)
    {
        return std::abs (v - std::round (v)) < 0.005 ? String (roundToInt (v))
                                                     : String (v, std::abs (v * 10 - std::round (v * 10)) < 0.01 ? 1 : 2);
    };
    position.setTooltip ("Position. Click to switch between bars and time.");
    position.click = [this]
    {
        showTime = ! showTime;
        posText = {};
    };
    position.draw = [this] (Graphics& g, Rectangle<int> r)
    {
        auto f = theme::font (17, 500);
        g.setFont (f);
        g.setColour (theme::c().text);
        const float w = 11.0f;
        float px = (float) r.getCentreX() - w * (float) posText.length() / 2;
        for (int i = 0; i < posText.length(); ++i, px += w)
            g.drawText (String::charToString (posText[i]),
                        Rectangle<float> (px, (float) r.getY(), w, (float) r.getHeight()).expanded (4, 0), Justification::centred,
                        false);
    };
    title.draw = [this] (Graphics& g, Rectangle<int> r)
    {
        auto& t = theme::c();
        const bool d = s.doc.isDirty();
        theme::text (g, s.project().name, r, 13, 500, t.dim);
        if (d)
        {
            const int w = jmin (r.getWidth() - 8, GlyphArrangement::getStringWidthInt (theme::font (13, 500), s.project().name));
            g.setColour (t.accent);
            g.fillEllipse ((float) (r.getX() + w + 7), (float) r.getCentreY() - 2.5f, 5, 5);
        }
    };
    title.setTooltip ("A dot means there are unsaved changes. Click to save.");
    title.click = [this]
    {
        if (onSave)
            onSave();
    };
    status.click = [this]
    {
        if (onAudioClick)
            onAudioClick();
    };
    status.draw = [this] (Graphics& g, Rectangle<int> r)
    {
        auto& t = theme::c();
        if (! s.audioRunning())
        {
            theme::text (g, "No audio", r.removeFromTop (16), 11.5f, 500, t.warn, Justification::centredRight);
            return;
        }
        // Only shown when the computer is struggling; the tooltip and Settings always have the number.
        if (cpu > 0.6f)
            theme::text (g, "CPU " + String (roundToInt (cpu * 100)) + " %", r.removeFromTop (16), 11.5f, 500, t.warn, Justification::centredRight);
    };
    for (auto* c : std::initializer_list<Component*> { &home, &helper, &menuButton, &title, &tabs, &mode, &stop, &play, &record, &position,
                                                       &tempo, &loop, &click, &keysButton, &undo, &redo, &search, &status })
        addAndMakeVisible (c);
    s.listeners.add (this);
    viewChanged();
}

TransportBar::~TransportBar()
{
    s.listeners.remove (this);
}

void TransportBar::projectChanged()
{
    undo.setEnabled (s.doc.canUndo());
    redo.setEnabled (s.doc.canRedo());
    undo.setTooltip (s.doc.canUndo() ? "Undo " + s.doc.undoName().toLowerCase() + "  (Ctrl+Z)" : "Nothing to undo");
    redo.setTooltip (s.doc.canRedo() ? "Redo " + s.doc.redoName().toLowerCase() + "  (Ctrl+Y)" : "Nothing to redo");
    tempo.repaint();
    title.repaint();
}

void TransportBar::viewChanged()
{
    tabs.select ((int) s.workspace);
    mode.select (s.engine.mode() == Engine::Mode::song ? 1 : 0);
    record.setToggleState (s.recordArmed, dontSendNotification);
    loop.setToggleState (s.looping, dontSendNotification);
    click.setToggleState (s.metronome, dontSendNotification);
    keysButton.setToggleState (s.typingKeyboard, dontSendNotification);
    projectChanged();
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (10, 0);
    const int W = getWidth();
    auto btn = [] (Rectangle<int>& a, Component& c, int w = 34)
    { c.setBounds (a.removeFromLeft (w).withSizeKeepingCentre (w, 34)); };
    auto left = r;
    btn (left, home);
    btn (left, menuButton);
    left.removeFromLeft (6);
    const bool narrow = W < 1260;
    title.setVisible (! narrow);
    if (! narrow)
    {
        title.setBounds (left.removeFromLeft (W > 1500 ? 160 : 92));
        left.removeFromLeft (6);
    }
    tabs.setBounds (left.removeFromLeft (W > 1500 ? 372 : 304));
    const int leftEnd = left.getX() + 12;
    auto right = r;
    helper.setBounds (right.removeFromRight (84).withSizeKeepingCentre (84, 34));
    right.removeFromRight (10);
    const int mw = W > 1700 ? 110 : narrow ? 0 : 60;
    meterArea = right.removeFromRight (mw).withSizeKeepingCentre (mw, 11);
    status.setBounds (meterArea.withSizeKeepingCentre (mw, 44));
    right.removeFromRight (8);
    search.setVisible (false); // Ctrl+K and the menu have it
    for (auto* b : { &redo, &undo })
        b->setBounds (right.removeFromRight (32).withSizeKeepingCentre (32, 34));
    const int rightStart = right.getRight() - 8;
    const int pw = W > 1500 ? 104 : 88, cw = 126 + 10 + 34 * 3 + 6 + pw + 4 + 66 + 6 + 34 * 3;
    int x = (W - cw) / 2;
    x = jlimit (leftEnd, jmax (leftEnd, rightStart - cw), x);
    Rectangle<int> c (x, 0, cw, getHeight());
    mode.setBounds (c.removeFromLeft (126).withSizeKeepingCentre (126, 30));
    c.removeFromLeft (10);
    btn (c, stop);
    btn (c, play);
    btn (c, record);
    c.removeFromLeft (6);
    position.setBounds (c.removeFromLeft (pw));
    c.removeFromLeft (4);
    tempo.setBounds (c.removeFromLeft (66).withSizeKeepingCentre (66, 30));
    c.removeFromLeft (6);
    btn (c, loop);
    btn (c, click);
    btn (c, keysButton);
}

void TransportBar::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.panel);
    g.setColour (t.window);
    g.fillRect (0, getHeight() - 2, getWidth(), 2);
    auto r = meterArea.toFloat();
    drawMeter (g, r.removeFromTop (5), meter.level[0], meter.hold[0], false);
    r.removeFromTop (1);
    drawMeter (g, r.removeFromTop (5), meter.level[1], meter.hold[1], false);
}

void TransportBar::frame()
{
    if (auto* m = s.engine.meter (s.project().tracks[0].id))
    {
        // The Mix workspace owns the peaks while it is visible, so read without clearing there.
        const bool shared = s.workspace == Workspace::mix;
        if (meter.push (shared ? m->peakL.load() : m->peakL.exchange (0), shared ? m->peakR.load() : m->peakR.exchange (0)))
            repaint (meterArea);
    }
    const bool p = s.isPlaying();
    if (p != wasPlaying)
    {
        wasPlaying = p;
        play.setToggleState (p, dontSendNotification);
    }
    const double pos = s.playhead();
    String txt;
    if (showTime)
    {
        const double sec = pos * 60 / (s.project().bpm * ppq);
        txt = String ((int) sec / 60) + ":" + String ((int) sec % 60).paddedLeft ('0', 2) + "." + String ((int) (sec * 10) % 10);
    }
    else
    {
        const int bar = s.project().barTicks(), beat = ppq * 4 / s.project().sigDen, t = (int) pos;
        txt = String (t / bar + 1) + "." + String (t % bar / beat + 1) + "." + String (t % beat / stepTicks + 1);
    }
    if (txt != posText)
    {
        posText = txt;
        position.repaint();
    }
    if (++frames % 30 == 0)
    {
        cpu = s.engine.cpuLoad();
        const int d = s.dropouts();
        status.setTooltip (s.audioRunning() ? String (d) + (d == 1 ? " audio dropout" : " audio dropouts")
                                                  + " since start. Click for audio settings."
                                            : "No audio device is open. Click for audio settings.");
        status.repaint();
    }
}
}
