#include "PluginEditor.h"

namespace
{
    // light scheme (same family as HatsOff)
    // StageDeck (FabFilter Pro-R-like) dark blue scheme
    const juce::Colour cBgTop   { 0xFF22303F };
    const juce::Colour cBg      { 0xFF111A23 };
    const juce::Colour cPanel   { 0xFF0E161F };
    const juce::Colour cInset   { 0xFF18232F };
    const juce::Colour cInset2  { 0xFF223142 };
    const juce::Colour cRollBg  { 0xFF0A1118 };
    const juce::Colour cGrid    { 0xFF1C2834 };
    const juce::Colour cLabel   { 0xFF8394A6 };
    const juce::Colour cText    { 0xFFE9EEF3 };
    const juce::Colour cTrack   { 0xFF2C3B4C };
    const juce::Colour cOnAcc   { 0xFF0D151D };   // dark text on coloured pills
    const juce::Colour cOrange  { 0xFFF2C14E };   // gold
    const juce::Colour cBlue    { 0xFF5AB4E8 };
    const juce::Colour cTeal    { 0xFF4FC7B4 };
    const juce::Colour cPurple  { 0xFFA48CF0 };
    const juce::Colour cPurpleL { 0xFF2A2F4A };
    const juce::Colour cRed     { 0xFFEF6A5B };
    const juce::Colour cGreen   { 0xFF4CC38A };
    const juce::Colour cGreenH  { 0xFF3EAF79 };
    const juce::Colour cDisabled{ 0xFF4A5A6B };

    constexpr float W = 1180.0f, H = 680.0f, G = 6.0f;

    juce::Font mono (float size, bool bold = false)
    {
       #if JUCE_WINDOWS
        const juce::String name ("Consolas");
       #else
        const juce::String name (juce::Font::getDefaultMonospacedFontName());
       #endif
        return juce::Font (juce::FontOptions (name, size, bold ? juce::Font::bold : juce::Font::plain));
    }

    double nowSeconds() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

    juce::Colour darker (juce::Colour c) { return c.darker (0.15f); }
}

//==============================================================================
ChordDeckEditor::ChordDeckEditor (ChordDeckProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    // dark blue popup menus to match the StageDeck scheme
    auto& lf = getLookAndFeel();
    lf.setColour (juce::PopupMenu::backgroundColourId, cPanel);
    lf.setColour (juce::PopupMenu::textColourId, cText);
    lf.setColour (juce::PopupMenu::highlightedBackgroundColourId, cBlue.withAlpha (0.35f));
    lf.setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);

    layout();
    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (W / H);
        c->setSizeLimits ((int) (W * 0.65f), (int) (H * 0.65f), (int) (W * 2.2f), (int) (H * 2.2f));
    }
    const int w = juce::jlimit ((int) (W * 0.65f), (int) (W * 2.2f), proc.editorW.load());
    setSize (w, juce::roundToInt (w * H / W));   // remembered size (aspect kept)
    sizeReady = true;
    startTimerHz (30);
}

ChordDeckEditor::~ChordDeckEditor() { stopTimer(); }

void ChordDeckEditor::resized()
{
    scale = juce::jmax (0.3f, (float) getWidth() / W);
    if (sizeReady)
    {
        proc.editorW = getWidth();
        proc.editorH = getHeight();
    }
}

//==============================================================================
void ChordDeckEditor::layout()
{
    btns.clear(); slds.clear(); panels.clear();
    auto& P = proc;

    auto addBtn = [this] (R r, std::function<juce::String()> text, std::function<bool()> on, std::function<void (bool)> click,
                          juce::Colour col, std::function<bool()> enabled = {}, float font = 11.0f, int kind = 0)
    {
        btns.push_back ({ r, std::move (text), std::move (on), std::move (click), col, std::move (enabled), font, kind });
    };
    auto txt = [] (juce::String s) { return [s] { return s; }; };
    auto never = [] { return false; };

    // choice-parameter pill: lit when the parameter equals `value`
    auto choicePill = [&] (R r, juce::String label, const char* id, int value, juce::Colour col, float font = 11.0f)
    {
        addBtn (r, txt (label), [&P, id, value] { return (int) P.param (id) == value; },
                [&P, id, value] (bool) { P.setParam (id, (float) value); }, col, {}, font);
    };
    auto togglePill = [&] (R r, juce::String label, const char* id, juce::Colour col)
    {
        addBtn (r, txt (label), [&P, id] { return P.param (id) > 0.5f; },
                [&P, id] (bool) { P.setParam (id, P.param (id) > 0.5f ? 0.0f : 1.0f); }, col);
    };

    // ---------------- row 1 ----------------
    const float y1 = G, h1 = 64.0f, by = y1 + 28.0f, bh = 26.0f;
    float x = G;
    pTitle = R (x, y1, 200, h1); x += 200 + G;

    const R pMel (x, y1, 316, h1); x += 316 + G;
    panels.push_back ({ pMel, "MELODY IN", cPurple });
    {
        float bx = pMel.getX() + 12;
        addBtn (R (bx, by, 86, bh), [&P] { return P.isListening() ? juce::String ("STOP") : juce::String ("LISTEN"); },
                [&P] { return P.isListening(); },
                [this, &P] (bool)
                {
                    if (P.isListening()) P.stopListening(), flash (P.getMelody().isEmpty() ? "NOTHING HEARD" : "GOT IT");
                    else P.startListening();
                }, cRed, {}, 12.0f, 2);
        bx += 86 + 6;
        addBtn (R (bx, by, 76, bh), txt ("REAPER"), never,
                [this, &P] (bool)
                {
                    juce::String err;
                    if (P.importFromReaper (err)) flash ("MELODY LOADED");
                    else flash (err, true);
                }, cPurple, [&P] { return P.isInReaper(); });
        bx += 76 + 6;
        addBtn (R (bx, by, 58, bh), txt ("LOAD"), never, [this] (bool) { chooseMidiFile(); }, cPurple);
        bx += 58 + 6;
        addBtn (R (bx, by, pMel.getRight() - 12 - bx, bh), txt ("CLEAR"), never,
                [&P] (bool) { P.clearMelody(); }, cRed, [&P] { return ! P.getMelody().isEmpty(); });
    }

    const R pKey (x, y1, 230, h1); x += 230 + G;
    panels.push_back ({ pKey, "KEY", cOrange });
    {
        auto stepKey = [&P] (int d)
        {
            const int cur = P.getSettings().tonic;
            P.setParam ("key", (float) (((cur + d) % 12 + 12) % 12 + 1));
        };
        addBtn (R (pKey.getX() + 12, by, 26, bh), txt ("<"), never, [stepKey] (bool) { stepKey (-1); }, cOrange, {}, 13.0f);
        rKey = R (pKey.getX() + 42, by, pKey.getWidth() - 42 - 12 - 44 - 6 - 26 - 4, bh);
        addBtn (R (rKey.getRight() + 4, by, 26, bh), txt (">"), never, [stepKey] (bool) { stepKey (1); }, cOrange, {}, 13.0f);
        addBtn (R (pKey.getRight() - 12 - 44, by, 44, bh), txt ("AUTO"), [&P] { return P.keyIsAuto(); },
                [&P] (bool) { P.setParam ("key", 0.0f); }, cGreen);
    }

    const R pIdea (x, y1, 160, h1); x += 160 + G;
    panels.push_back ({ pIdea, "IDEAS", cBlue });
    addBtn (R (pIdea.getX() + 12, by, 86, bh), txt ("NEW IDEA"), never, [&P] (bool) { P.newIdea(); }, cBlue, {}, 11.5f, 3);
    addBtn (R (pIdea.getX() + 104, by, pIdea.getRight() - 12 - pIdea.getX() - 104, bh), txt ("BACK"), never,
            [&P] (bool) { P.goBack(); }, cBlue, [&P] { return P.canGoBack(); });

    const R pClip (x, y1, W - G - x, h1);
    panels.push_back ({ pClip, "MIDI CLIP", cGreen });
    {
        float bx = pClip.getX() + 12;
        addBtn (R (bx, by, 74, bh), txt ("DRAG"), never, [] (bool) {}, cGreen, {}, 13.0f, 1);
        bx += 74 + 6;
        addBtn (R (bx, by, 88, bh),
                [this] { static const char* n[] = { "CHORDS+BASS", "CHORDS", "BASS", "+ MELODY" }; return juce::String (n[dragContent]); },
                never, [this] (bool right) { dragContent = (dragContent + (right ? 3 : 1)) % ChordDeckProcessor::numDragContents; },
                cGreen, {}, 10.5f);
        bx += 88 + 6;
        addBtn (R (bx, by, pClip.getRight() - 12 - bx, bh), txt ("SAVE"), never,
                [this, &P] (bool right)
                {
                    if (right) { ChordDeckProcessor::exportFolder().createDirectory(); ChordDeckProcessor::exportFolder().startAsProcess(); return; }
                    const auto f = P.exportMidiFile (dragContent);
                    flash (f.existsAsFile() ? "SAVED TO DOCUMENTS" : "SAVE FAILED", ! f.existsAsFile());
                }, cGreen);
    }

    // ---------------- row 2: progression ----------------
    const float y2 = y1 + h1 + G, h2 = 350.0f;
    pProg = R (G, y2, W - 2 * G, h2);
    rInfo = R (pProg.getX() + 160, y2 + 8, pProg.getWidth() - 200, 14);
    rStrip = R (pProg.getX() + 12, y2 + 30, pProg.getWidth() - 24, 44);
    rRoll  = R (pProg.getX() + 12, rStrip.getBottom() + 6, pProg.getWidth() - 24, h2 - 30 - 44 - 6 - 6 - 30 - 10);
    rSwap  = R (pProg.getX() + 12, rRoll.getBottom() + 8, pProg.getWidth() - 24, 26);
    swapRects.clear();
    for (int i = 0; i < 8; ++i) swapRects.push_back (R (rSwap.getX() + 150 + i * 92.0f, rSwap.getY(), 86, rSwap.getHeight()));

    // ---------------- row 3: controls ----------------
    const float y3 = y2 + h2 + G, h3 = H - G - y3;
    const float py = y3 + 30, ph = 24, pg = 6;
    x = G;

    const R pMood (x, y3, 330, h3); x += 330 + G;
    panels.push_back ({ pMood, "MOOD", cOrange });
    {
        const float cw = (pMood.getWidth() - 24 - 2 * pg) / 3.0f;
        for (int i = 0; i < cd::numMoods; ++i)
            choicePill (R (pMood.getX() + 12 + (i % 3) * (cw + pg), py + (i / 3) * (ph + pg), cw, ph), cd::moodName (i), "mood", i, cOrange, 10.5f);
        slds.push_back ({ R (pMood.getX() + 14, py + 3 * (ph + pg) + 8, pMood.getWidth() - 28, 30), "fit", "MELODY FIT",
                          0, 100, 70, 5, cOrange, [] (float v) { return juce::String ((int) v) + "%"; } });
        slds.push_back ({ R (pMood.getX() + 14, py + 3 * (ph + pg) + 44, pMood.getWidth() - 28, 30), "complexity", "COMPLEXITY",
                          1, 5, 2, 1, cOrange, [] (float v)
                          {
                              static const char* n[] = { "", "1  SIMPLE", "2  EASY", "3  MEDIUM", "4  RICH", "5  COMPLEX" };
                              return juce::String (n[juce::jlimit (1, 5, (int) v)]);
                          } });
    }

    const R pMode (x, y3, 250, h3); x += 250 + G;
    panels.push_back ({ pMode, "MODE", cBlue });
    {
        static const char* names[] = { "AUTO", "MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "HARM MINOR" };
        const float cw = (pMode.getWidth() - 24 - pg) / 2.0f;
        for (int i = 0; i < 8; ++i)
            choicePill (R (pMode.getX() + 12 + (i % 2) * (cw + pg), py + (i / 2) * (ph + pg), cw, ph), names[i], "mode", i, i == 0 ? cGreen : cBlue, 10.5f);
        const float sy = py + 4 * (ph + pg) + 8;
        slds.push_back ({ R (pMode.getX() + 14, sy, pMode.getWidth() - 28, 30), "octave", "OCTAVE",
                          -2, 2, 0, 1, cBlue, [] (float v) { return (v > 0 ? "+" : "") + juce::String ((int) v); } });
    }

    const R pShape (x, y3, 250, h3); x += 250 + G;
    panels.push_back ({ pShape, "LENGTH", cPurple });
    {
        auto lbl = [this] (R r, juce::String s) { btns.push_back ({ r, [s] { return s; }, [] { return false; }, nullptr, cLabel, {}, 11.0f, 9 }); };
        float yy = py;
        lbl (R (pShape.getX() + 12, yy, 60, ph), "BARS");
        const float cw = (pShape.getWidth() - 24 - 64 - 2 * pg) / 3.0f;
        for (int i = 0; i < 3; ++i)
            choicePill (R (pShape.getX() + 12 + 64 + i * (cw + pg), yy, cw, ph), i == 0 ? "4" : (i == 1 ? "8" : "16"), "bars", i, cPurple);
        yy += ph + pg;
        lbl (R (pShape.getX() + 12, yy, 64, ph), "PER BAR");
        const float cw2 = (pShape.getWidth() - 24 - 64 - pg) / 2.0f;
        for (int i = 0; i < 2; ++i)
            choicePill (R (pShape.getX() + 12 + 64 + i * (cw2 + pg), yy, cw2, ph), i == 0 ? "1" : "2", "perbar", i, cPurple);
        yy += ph + pg;
        lbl (R (pShape.getX() + 12, yy, 120, 18), "RHYTHM");
        yy += 18;
        const float cw3 = (pShape.getWidth() - 24 - pg) / 2.0f;
        for (int i = 0; i < cd::numRhythms; ++i)
            choicePill (R (pShape.getX() + 12 + (i % 2) * (cw3 + pg), yy + (i / 2) * (ph + pg), cw3, ph), cd::rhythmName (i), "rhythm", i,
                        i == 0 ? cGreen : cPurple, 10.5f);
    }

    const R pOut (x, y3, W - G - x, h3);
    panels.push_back ({ pOut, "OUTPUT", cTeal });
    {
        const float cw = (pOut.getWidth() - 24 - 2 * pg) / 3.0f;
        togglePill (R (pOut.getX() + 12, py, cw, ph), "PLAY", "play", cTeal);
        togglePill (R (pOut.getX() + 12 + cw + pg, py, cw, ph), "BASS", "bass", cTeal);
        togglePill (R (pOut.getX() + 12 + 2 * (cw + pg), py, cw, ph), "THRU", "thru", cTeal);
        float sy = py + ph + 14;
        auto chFmt = [] (float v) { return juce::String ((int) v); };
        slds.push_back ({ R (pOut.getX() + 14, sy, pOut.getWidth() - 28, 30), "velocity", "VELOCITY", 30, 127, 100, 4, cTeal, chFmt });
        sy += 36;
        slds.push_back ({ R (pOut.getX() + 14, sy, pOut.getWidth() - 28, 30), "chordch", "CHORD CHANNEL", 1, 16, 1, 1, cTeal, chFmt });
        sy += 36;
        slds.push_back ({ R (pOut.getX() + 14, sy, pOut.getWidth() - 28, 30), "bassch", "BASS CHANNEL", 1, 16, 1, 1, cTeal, chFmt });
    }
}

//==============================================================================
ChordDeckEditor::R ChordDeckEditor::slotRect (int i) const
{
    const int n = juce::jmax (1, (int) proc.getResult().slots.size());
    const float gap = n > 16 ? 3.0f : 5.0f;
    const float w = (rStrip.getWidth() - gap * (n - 1)) / n;
    return { rStrip.getX() + i * (w + gap), rStrip.getY(), w, rStrip.getHeight() };
}

ChordDeckEditor::Target ChordDeckEditor::findTarget (juce::Point<float> p) const
{
    for (int i = 0; i < (int) btns.size(); ++i)
        if (btns[(size_t) i].kind != 9 && btns[(size_t) i].r.contains (p)) return { Button, i };
    for (int i = 0; i < (int) slds.size(); ++i)
        if (slds[(size_t) i].r.expanded (8, 2).contains (p)) return { Slider, i };
    if (rStrip.contains (p))
        for (int i = 0; i < (int) proc.getResult().slots.size(); ++i)
            if (slotRect (i).contains (p)) return { Slot, i };
    for (int i = 0; i < (int) std::min (alts.size(), swapRects.size()); ++i)
        if (swapRects[(size_t) i].contains (p)) return { Swap, i };
    if (rRoll.contains (p)) return { Roll, -1 };
    return {};
}

void ChordDeckEditor::refreshAlternatives()
{
    const int v = proc.resultVersion.load();
    if (altsFor == selSlot && altsVersion == v) return;
    altsFor = selSlot;
    altsVersion = v;
    alts = selSlot >= 0 ? proc.alternatives (selSlot, (int) swapRects.size()) : std::vector<cd::Chord> {};
}

void ChordDeckEditor::flash (const juce::String& msg, bool error)
{
    message = msg;
    messageError = error;
    messageTime = nowSeconds();
    repaint();
}

void ChordDeckEditor::setSliderValue (int i, float v)
{
    const auto& d = slds[(size_t) i];
    v = juce::jlimit (d.lo, d.hi, std::round (v));
    if (std::abs (v - proc.param (d.id)) > 1.0e-4f) proc.setParam (d.id, v);
}

void ChordDeckEditor::timerCallback()
{
    const int v = proc.resultVersion.load();
    const int sounding = proc.soundingSlot.load();
    const double pos = proc.playPositionBeats.load();
    const int rec = proc.isListening() ? proc.recordedCount() : -1;
    const bool msgLive = nowSeconds() - messageTime < 4.2;
    if (selSlot >= (int) proc.getResult().slots.size()) selSlot = -1;
    if (v != lastVersion || sounding != lastSounding || std::abs (pos - lastPos) > 1.0e-6 || rec != lastRec || msgLive || proc.isListening())
    {
        lastVersion = v; lastSounding = sounding; lastPos = pos; lastRec = rec;
        repaint();
    }
}

//==============================================================================
void ChordDeckEditor::drawPanel (juce::Graphics& g, const Pnl& p) const
{
    g.setColour (cPanel);
    g.fillRoundedRectangle (p.r, 7.0f);
    g.setColour (cLabel);
    g.setFont (mono (12.0f));
    g.drawText (p.title, p.r.getX() + 12, p.r.getY() + 8, p.r.getWidth() - 40, 14, juce::Justification::centredLeft);
    g.setColour (p.dot);
    g.fillEllipse (p.r.getRight() - 19, p.r.getY() + 11, 8, 8);
}

void ChordDeckEditor::drawPill (juce::Graphics& g, R r, const juce::String& text, juce::Colour fill, juce::Colour textCol, float font) const
{
    g.setColour (fill);
    g.fillRoundedRectangle (r, r.getHeight() / 2.0f);
    g.setColour (textCol);
    g.setFont (mono (font, true));
    g.drawFittedText (text, r.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
}

void ChordDeckEditor::drawButton (juce::Graphics& g, int i) const
{
    const auto& b = btns[(size_t) i];
    const juce::String text = b.text ? b.text() : juce::String();
    if (b.kind == 9)   // plain label
    {
        g.setColour (cLabel);
        g.setFont (mono (11.0f));
        g.drawText (text, b.r, juce::Justification::centredLeft);
        return;
    }
    const bool en = ! b.enabled || b.enabled();
    const bool on = b.on && b.on();
    const bool hov = en && hover.kind == Button && hover.index == i && active.kind == None;

    if (b.kind == 1)   // drag
    {
        const bool hot = hov || midiDragging;
        drawPill (g, b.r, "", hot ? cGreenH : cGreen, {});
        g.setColour (cOnAcc);
        g.setFont (mono (13.0f, true));
        g.drawText ("DRAG", b.r.getX() + 12, b.r.getY(), 40, b.r.getHeight(), juce::Justification::centredLeft);
        juce::Path arrow;
        const float ax = b.r.getX() + 52, ay = b.r.getCentreY();
        arrow.addRectangle (ax, ay - 1.5f, 9, 3);
        arrow.addTriangle (ax + 8, ay - 5.5f, ax + 8, ay + 5.5f, ax + 14, ay);
        g.fillPath (arrow);
        return;
    }
    if (b.kind == 2)   // listen
    {
        const bool blink = on && std::fmod (nowSeconds(), 1.0) < 0.5;
        drawPill (g, b.r, "", on ? (blink ? cRed : darker (cRed)) : (hov ? cInset2 : cInset), {});
        g.setColour (on ? cOnAcc : cRed);
        g.fillEllipse (b.r.getX() + 12, b.r.getCentreY() - 4.5f, 9, 9);
        g.setFont (mono (12.0f, true));
        g.setColour (on ? cOnAcc : cText);
        g.drawText (text, b.r.withTrimmedLeft (24), juce::Justification::centred);
        return;
    }
    if (b.kind == 3)   // solid colour action
    {
        drawPill (g, b.r, text, hov ? darker (b.col) : b.col, cOnAcc, b.font);
        return;
    }
    juce::Colour fill = on ? (hov ? darker (b.col) : b.col) : (hov ? cInset2 : cInset);
    juce::Colour tc = ! en ? cDisabled : (on ? cOnAcc : (b.col == cRed ? cRed : cText));
    drawPill (g, b.r, text, fill, tc, b.font);
}

void ChordDeckEditor::drawSlider (juce::Graphics& g, int i) const
{
    const auto& d = slds[(size_t) i];
    const auto r = d.r;
    const float v = proc.param (d.id);
    g.setFont (mono (12.0f));
    g.setColour (cLabel);
    g.drawText (d.label, r.getX(), r.getY(), r.getWidth() * 0.6f, 15, juce::Justification::centredLeft);
    g.setFont (mono (13.0f, true));
    g.setColour (cText);
    g.drawText (d.fmt (v), r.getX() + r.getWidth() * 0.3f, r.getY(), r.getWidth() * 0.7f, 15, juce::Justification::centredRight);

    const float t = (v - d.lo) / (d.hi - d.lo), t0 = d.lo < 0 && d.hi > 0 ? (0 - d.lo) / (d.hi - d.lo) : 0.0f;
    const float y = r.getY() + 22.0f;
    g.setColour (cTrack);
    g.fillRoundedRectangle (r.getX(), y - 2, r.getWidth(), 4.0f, 2.0f);
    const bool isActive = active.kind == Slider && active.index == i;
    const bool hot = isActive || (hover.kind == Slider && hover.index == i && active.kind == None);
    g.setColour (d.col.withAlpha (hot ? 1.0f : 0.85f));
    g.fillRect (r.getX() + std::min (t, t0) * r.getWidth(), y - 2, std::abs (t - t0) * r.getWidth(), 4.0f);

    // round handle (easier to grab than a thin line)
    const float hx = r.getX() + t * r.getWidth(), rad = hot ? 7.0f : 6.0f;
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (hx - rad, y - rad + 1.5f, rad * 2, rad * 2);
    g.setColour (d.col);
    g.fillEllipse (hx - rad, y - rad, rad * 2, rad * 2);
    g.setColour (hot ? cText : d.col.brighter (0.4f));
    g.drawEllipse (hx - rad + 0.75f, y - rad + 0.75f, rad * 2 - 1.5f, rad * 2 - 1.5f, hot ? 1.5f : 1.0f);
}

void ChordDeckEditor::drawRoll (juce::Graphics& g) const
{
    const auto& res = proc.getResult();
    const auto& mel = proc.getMelody();
    g.setColour (cRollBg);
    g.fillRoundedRectangle (rRoll, 5.0f);
    if (fileHover)
    {
        g.setColour (cPurple);
        g.drawRoundedRectangle (rRoll.reduced (1.0f), 5.0f, 2.0f);
    }

    const double total = juce::jmax (1.0, res.totalBeats);
    const auto area = rRoll.reduced (6.0f, 6.0f);
    auto xOf = [&] (double beat) { return area.getX() + (float) (beat / total) * area.getWidth(); };

    // pitch range
    int lo = 127, hi = 0;
    for (auto& e : res.events) { lo = std::min (lo, e.pitch); hi = std::max (hi, e.pitch); }
    for (auto& n : mel.notes) { lo = std::min (lo, n.pitch); hi = std::max (hi, n.pitch); }
    if (lo > hi) { lo = 48; hi = 72; }
    lo -= 2; hi += 2;
    if (hi - lo < 24) { const int c = (lo + hi) / 2; lo = c - 12; hi = c + 12; }
    const float rowH = area.getHeight() / (float) (hi - lo + 1);
    auto yOf = [&] (int p) { return area.getBottom() - (p - lo + 1) * rowH; };

    // grid: beats, bars, selected / sounding slot
    const int sounding = proc.soundingSlot.load();
    for (int k = 0; k < (int) res.slots.size(); ++k)
    {
        const float x0 = xOf (k * res.slotBeats), x1 = xOf ((k + 1) * res.slotBeats);
        if (k == selSlot) { g.setColour (cPurpleL.withAlpha (0.6f)); g.fillRect (x0, area.getY(), x1 - x0, area.getHeight()); }
        if (k == sounding) { g.setColour (cTeal.withAlpha (0.10f)); g.fillRect (x0, area.getY(), x1 - x0, area.getHeight()); }
    }
    for (int b = 0; b <= (int) total; ++b)
    {
        const bool bar = b % 4 == 0;
        g.setColour (bar ? cTrack : cGrid);
        g.fillRect (xOf (b) - (bar ? 0.5f : 0.25f), area.getY(), bar ? 1.0f : 0.5f, area.getHeight());
        if (bar && b < (int) total)
        {
            g.setColour (cLabel);
            g.setFont (mono (10.0f));
            g.drawText (juce::String (b / 4 + 1), (int) xOf (b) + 3, (int) area.getY() + 1, 24, 11, juce::Justification::centredLeft);
        }
    }
    for (int p = lo; p <= hi; ++p)
        if (p % 12 == 0)
        {
            g.setColour (cGrid);
            g.fillRect (area.getX(), yOf (p) + rowH, area.getWidth(), 0.5f);
        }

    // chords + bass
    for (auto& e : res.events)
    {
        const float x0 = xOf (e.start), x1 = xOf (e.start + e.length);
        g.setColour (e.bass ? cBlue : (res.slots[(size_t) e.slot].locked ? darker (cTeal) : cTeal));
        g.fillRoundedRectangle (x0, yOf (e.pitch) + 0.5f, juce::jmax (2.0f, x1 - x0 - 1.0f), juce::jmax (2.0f, rowH - 1.0f), 1.5f);
    }
    // melody (looped across the chord length)
    if (! mel.isEmpty() && mel.lengthBeats > 0)
        for (double off = 0; off < total - 1.0e-6; off += mel.lengthBeats)
            for (auto& n : mel.notes)
            {
                const double s = n.start + off;
                if (s >= total) continue;
                const double e = std::min (total, s + n.length);
                const float x0 = xOf (s), x1 = xOf (e);
                g.setColour (off > 0 ? cPurple.withAlpha (0.55f) : cPurple);
                g.fillRoundedRectangle (x0, yOf (n.pitch) + 0.5f, juce::jmax (2.0f, x1 - x0 - 1.0f), juce::jmax (2.0f, rowH - 1.0f), 1.5f);
            }

    // playhead
    const double pos = proc.playPositionBeats.load();
    if (pos >= 0)
    {
        g.setColour (cOrange);
        g.fillRect (xOf (pos) - 1.0f, area.getY(), 2.0f, area.getHeight());
    }

    // hints
    g.setFont (mono (11.0f));
    g.setColour (cLabel);
    if (proc.isListening())
    {
        g.setColour (cRed);
        g.setFont (mono (14.0f, true));
        g.drawText ("LISTENING...  " + juce::String (proc.recordedCount()) + " NOTES", rRoll, juce::Justification::centred);
        g.setFont (mono (11.0f));
        g.setColour (cLabel);
        g.drawText ("PRESS PLAY IN REAPER (MELODY ON THIS TRACK) OR PLAY YOUR KEYBOARD, THEN STOP",
                    rRoll.withTrimmedTop (rRoll.getHeight() / 2 + 14).withHeight (14), juce::Justification::centred);
    }
    else if (mel.isEmpty())
    {
        const juce::String hint ("NO MELODY YET: CHORDS FOLLOW THE MOOD ONLY.  LISTEN, REAPER, LOAD, OR DROP A .MID HERE");
        const float hw = hint.length() * 6.1f + 16;
        const R hr (area.getRight() - hw, area.getBottom() - 16, hw, 16);
        g.setColour (cRollBg.withAlpha (0.9f));
        g.fillRoundedRectangle (hr, 4.0f);
        g.setColour (cLabel);
        g.drawText (hint, hr.reduced (6, 0), juce::Justification::centredRight);
    }
    // legend (bottom left)
    {
        float lx = area.getX() + 2;
        const float ly = area.getBottom() - 13;
        auto item = [&] (const juce::String& t, juce::Colour c)
        {
            g.setColour (c);
            g.fillRoundedRectangle (lx, ly + 3, 8, 8, 2);
            g.setColour (cLabel);
            g.setFont (mono (10.0f));
            g.drawText (t, (int) lx + 11, (int) ly, 60, 13, juce::Justification::centredLeft);
            lx += t.length() * 6.2f + 22;
        };
        item ("CHORDS", cTeal);
        item ("BASS", cBlue);
        if (! mel.isEmpty()) item ("MELODY", cPurple);
    }
}

void ChordDeckEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (cBgTop, 0, 0, cBg, 0, (float) getHeight(), false));
    g.fillAll();
    g.addTransform (juce::AffineTransform::scale (scale));
    const auto& res = proc.getResult();
    const auto& st = proc.getSettings();

    // ---- title ----
    g.setColour (cPanel);
    g.fillRoundedRectangle (pTitle, 7.0f);
    g.setFont (mono (25.0f, true));
    g.setColour (cText);
    g.drawText ("CHORD", pTitle.getX() + 14, pTitle.getY() + 9, 90, 28, juce::Justification::centredLeft);
    g.setColour (cBlue);
    g.drawText ("DECK", pTitle.getX() + 14 + 69, pTitle.getY() + 9, 80, 28, juce::Justification::centredLeft);
    g.setFont (mono (11.0f));
    g.setColour (cLabel);
    g.drawText ("MELODY TO CHORDS", pTitle.getX() + 15, pTitle.getY() + 41, 120, 14, juce::Justification::centredLeft);
    {
        juce::String s; juce::Colour c;
        if (proc.isListening())                      { s = "REC";     c = cRed; }
        else if (proc.playPositionBeats.load() >= 0) { s = "PLAYING"; c = cTeal; }
        else                                         { s = "READY";   c = cLabel; }
        const float pw = s.length() * 6.4f + 18.0f;
        drawPill (g, { pTitle.getRight() - 12 - pw, pTitle.getY() + 39, pw, 17 }, s, c, cOnAcc, 10.0f);
    }

    for (auto& p : panels) drawPanel (g, p);

    // ---- key readout ----
    g.setColour (cInset);
    g.fillRoundedRectangle (rKey, 6.0f);
    g.setColour (cText);
    g.setFont (mono (13.0f, true));
    g.drawFittedText (cd::chordRootName (st.tonic, st.tonic, st.mode) + " " + cd::modeName (st.mode), rKey.toNearestInt().reduced (3, 0),
                      juce::Justification::centred, 1, 0.7f);
    {
        const auto pk = panels[1].r;
        g.setFont (mono (10.0f));
        g.setColour (cLabel);
        juce::String how = proc.keyIsAuto() ? (proc.getMelody().isEmpty() ? "DEFAULT" : "DETECTED") : "SET";
        g.drawText (how, pk.getX() + 50, pk.getY() + 9, pk.getWidth() - 80, 12, juce::Justification::centredRight);
    }

    // ---- progression panel ----
    drawPanel (g, { pProg, "PROGRESSION", cTeal });
    {
        const auto& mel = proc.getMelody();
        juce::String info = juce::String (cd::moodName (st.mood)) + "   " + juce::String (st.bars) + " BARS   "
                          + (mel.isEmpty() ? juce::String ("NO MELODY") : ("MELODY: " + mel.source.toUpperCase().substring (0, 28)))
                          + "   CLICK = HEAR   RIGHT-CLICK = LOCK";
        if (nowSeconds() - messageTime < 4.0)
        {
            g.setFont (mono (12.0f, true));
            g.setColour (messageError ? cRed : cTeal);
            g.drawText (message, rInfo, juce::Justification::centredRight);
        }
        else
        {
            g.setFont (mono (11.0f));
            g.setColour (cLabel);
            g.drawText (info, rInfo, juce::Justification::centredRight);
        }
    }
    const int sounding = proc.soundingSlot.load();
    for (int i = 0; i < (int) res.slots.size(); ++i)
    {
        const auto& sl = res.slots[(size_t) i];
        const auto r = slotRect (i);
        const bool sel = i == selSlot, hov = hover.kind == Slot && hover.index == i;
        const bool snd = i == sounding;
        g.setColour (snd ? cTeal : (sel ? cPurpleL : (hov ? cInset2 : cInset)));
        g.fillRoundedRectangle (r, 6.0f);
        if (sel)
        {
            g.setColour (cPurple);
            g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 2.0f);
        }
        const bool small = r.getWidth() < 50;
        g.setColour (snd ? cOnAcc : cText);
        g.setFont (mono (small ? 11.0f : 14.0f, true));
        g.drawFittedText (sl.name, r.withTrimmedBottom (14).toNearestInt().reduced (2, 0), juce::Justification::centred, 1, 0.6f);
        g.setColour (snd ? cOnAcc : cLabel);
        g.setFont (mono (10.0f));
        g.drawFittedText (sl.numeral, r.withTrimmedTop (r.getHeight() - 17).toNearestInt().reduced (2, 0), juce::Justification::centred, 1, 0.6f);
        if (sl.locked)
        {
            g.setColour (snd ? cOnAcc : cOrange);
            g.fillEllipse (r.getRight() - 9, r.getY() + 4, 5, 5);
        }
    }

    drawRoll (g);

    // ---- swap row ----
    g.setFont (mono (11.0f));
    g.setColour (cLabel);
    if (selSlot >= 0 && selSlot < (int) res.slots.size())
    {
        g.drawText ("SWAP CHORD " + juce::String (selSlot + 1) + ":", rSwap.getX(), rSwap.getY(), 146, rSwap.getHeight(), juce::Justification::centredLeft);
        for (int i = 0; i < (int) std::min (alts.size(), swapRects.size()); ++i)
        {
            const bool hov = hover.kind == Swap && hover.index == i;
            drawPill (g, swapRects[(size_t) i], proc.chordName (alts[(size_t) i]), hov ? cPurpleL : cInset, cPurple, 12.0f);
        }
        g.drawText (res.slots[(size_t) selSlot].locked ? "LOCKED (KEPT BY NEW IDEA)" : "",
                    rSwap.withTrimmedLeft (150 + 8 * 92.0f), juce::Justification::centredRight);
    }
    else
    {
        g.drawText ("CLICK A CHORD TO HEAR IT AND SEE SWAPS.  NEW IDEA KEEPS LOCKED CHORDS.  DRAG PUTS THE CHORDS ON A REAPER TRACK.",
                    rSwap, juce::Justification::centredLeft);
    }

    for (int i = 0; i < (int) btns.size(); ++i) drawButton (g, i);
    for (int i = 0; i < (int) slds.size(); ++i) drawSlider (g, i);
}

//==============================================================================
void ChordDeckEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto t = findTarget (toBase (e.position));
    if (t != hover) { hover = t; repaint(); }
    const bool dragBtn = t.kind == Button && btns[(size_t) t.index].kind == 1;
    setMouseCursor (dragBtn ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void ChordDeckEditor::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    repaint();
}

void ChordDeckEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = toBase (e.position);
    const auto t = findTarget (p);
    active = t;
    const bool right = e.mods.isPopupMenu();

    switch (t.kind)
    {
        case Button:
        {
            auto& b = btns[(size_t) t.index];
            if (b.kind != 1 && b.click && (! b.enabled || b.enabled())) b.click (right);
            if (b.kind != 1) active = {};
            break;
        }
        case Slider:
            dragStartX = p.x;
            dragStartVal = proc.param (slds[(size_t) t.index].id);
            break;
        case Slot:
            if (right) proc.toggleLock (t.index);
            else
            {
                selSlot = t.index;
                proc.audition (t.index);
            }
            refreshAlternatives();
            active = {};
            break;
        case Swap:
            if (t.index < (int) alts.size() && selSlot >= 0)
            {
                proc.setChord (selSlot, alts[(size_t) t.index]);
                proc.audition (selSlot);
                altsFor = -2;
                refreshAlternatives();
            }
            active = {};
            break;
        case Roll:
        {
            const auto& res = proc.getResult();
            const auto area = rRoll.reduced (6.0f, 6.0f);
            const int k = (int) std::floor ((p.x - area.getX()) / area.getWidth() * res.totalBeats / res.slotBeats);
            if (k >= 0 && k < (int) res.slots.size())
            {
                selSlot = k;
                proc.audition (k);
                refreshAlternatives();
            }
            active = {};
            break;
        }
        case None: default:
            selSlot = -1;
            refreshAlternatives();
            break;
    }
    repaint();
}

void ChordDeckEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = toBase (e.position);
    if (active.kind == Slider)
    {
        const auto& d = slds[(size_t) active.index];
        const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
        setSliderValue (active.index, dragStartVal + (p.x - dragStartX) / d.r.getWidth() * (d.hi - d.lo) * fine);
        repaint();
    }
    else if (active.kind == Button && btns[(size_t) active.index].kind == 1 && ! midiDragging && e.getDistanceFromDragStart() > 4)
    {
        startMidiDrag();
    }
}

void ChordDeckEditor::mouseUp (const juce::MouseEvent& e)
{
    active = {};
    hover = findTarget (toBase (e.position));
    repaint();
}

void ChordDeckEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto t = findTarget (toBase (e.position));
    if (t.kind == Slider)
    {
        const auto& d = slds[(size_t) t.index];
        proc.setParam (d.id, d.def);
        active = {};
        repaint();
    }
}

void ChordDeckEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (std::abs (w.deltaY) < 1.0e-4f) return;
    const float dir = w.deltaY > 0 ? 1.0f : -1.0f;
    const auto t = findTarget (toBase (e.position));
    if (t.kind == Slider)
    {
        const auto& d = slds[(size_t) t.index];
        setSliderValue (t.index, proc.param (d.id) + dir * d.wheel);
        repaint();
    }
}

//==============================================================================
bool ChordDeckEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("mid;midi")) return true;
    return false;
}

void ChordDeckEditor::filesDropped (const juce::StringArray& files, int, int)
{
    fileHover = false;
    for (auto& f : files)
    {
        juce::String err;
        if (proc.loadMidiFile (juce::File (f), err)) { flash ("MELODY LOADED"); break; }
        flash (err, true);
    }
    repaint();
}

void ChordDeckEditor::chooseMidiFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a melody (.mid)", juce::File(), "*.mid;*.midi");
    juce::Component::SafePointer<ChordDeckEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr) return;
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              juce::String err;
                              if (safe->proc.loadMidiFile (f, err)) safe->flash ("MELODY LOADED");
                              else safe->flash (err, true);
                          });
}

void ChordDeckEditor::startMidiDrag()
{
    midiDragging = true;
    const auto file = proc.tempMidiFile (dragContent);
    if (! file.existsAsFile())
    {
        midiDragging = false;
        return;
    }
    juce::Component::SafePointer<ChordDeckEditor> safe (this);
    juce::DragAndDropContainer::performExternalDragDropOfFiles (
        juce::StringArray { file.getFullPathName() }, false, this,
        [safe]
        {
            if (safe != nullptr)
            {
                safe->midiDragging = false;
                safe->active = {};
                safe->repaint();
            }
        });
}
