#include "PluginEditor.h"

namespace
{
    using namespace theme;
    bool isBlackKey (int note) { const int n = note % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }

    juce::Font spaced (float size, bool bold, float kerning)
    {
        juce::Font f (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
        f.setExtraKerningFactor (kerning);
        return f;
    }
}

//==============================================================================
StepGrid::StepGrid (AcidForgeProcessor& p) : proc (p)
{
    setSize (totalWidth(), totalHeight());
    startTimerHz (30);
}

bool StepGrid::locate (juce::Point<int> pt, int& step, int& row, int& extra) const
{
    if (pt.x < labelW || pt.x >= labelW + 16 * colW || pt.y < headerH) return false;
    step = section * 16 + (pt.x - labelW) / colW;
    int y = pt.y - headerH;
    if (y < noteRows * rowH) { row = y / rowH; extra = -1; return true; }
    y -= noteRows * rowH;
    extra = y / extraRowH;
    row = -1;
    return extra < numExtra;
}

void StepGrid::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    const auto& p = proc.currentPattern();
    const int playing = proc.seq.isRunning() ? proc.seq.uiStep.load() : -1;
    const int noteTop = headerH, extraTop = headerH + noteRows * rowH;

    // ---- note lanes + piano keys
    for (int r = 0; r < noteRows; ++r)
    {
        const int note = viewBase + (noteRows - 1 - r), y = noteTop + r * rowH;
        const bool black = isBlackKey (note);
        g.setColour (black ? juce::Colour (0xff131821) : juce::Colour (0xff1a202b));
        g.fillRect (labelW, y, 16 * colW, rowH);

        g.setColour (juce::Colour (0xffe1e5ec));                      // white key body
        g.fillRect (14, y, labelW - 16, rowH - 1);
        if (black) { g.setColour (juce::Colour (0xff1b1f27)); g.fillRect (14, y, (labelW - 16) * 6 / 10, rowH - 1); }
        if (note % 12 == 0)
        {
            g.setColour (juce::Colour (0xff505866));
            g.setFont (juce::Font (juce::FontOptions (8.5f)));
            g.drawText ("C" + juce::String (note / 12 - 1), 14, y, labelW - 18, rowH, juce::Justification::centredRight);
            g.setColour (border);
            g.drawHorizontalLine (y + rowH - 1, (float) labelW, (float) (labelW + 16 * colW));
        }
    }

    static const char* extraNames[numExtra] { "ACC", "SLD", "ENV", "ACT", "GATE %", "SLIDE ms", "FILT CV" };
    g.setFont (juce::Font (juce::FontOptions (9.5f)));
    for (int i = 0; i < numExtra; ++i)
    {
        g.setColour (i % 2 ? juce::Colour (0xff141922) : juce::Colour (0xff18202a));
        g.fillRect (labelW, extraTop + i * extraRowH, 16 * colW, extraRowH);
        g.setColour (dim);
        g.drawText (extraNames[i], 0, extraTop + i * extraRowH, labelW - 4, extraRowH, juce::Justification::centredRight);
    }

    static const char* gateTxt[4]  { "10", "30", "50", "90" };
    static const char* slideTxt[4] { "30", "100", "250", "1000" };

    for (int c = 0; c < 16; ++c)
    {
        const int st = section * 16 + c, x = labelW + c * colW;
        const auto& s = p.steps[st];
        const bool beyond = st >= p.length;
        const bool isPlaying = st == playing;

        // ---- step LED + number
        juce::Colour led = s.type == avl::StepType::Note ? amber.withAlpha (0.50f)
                         : s.type == avl::StepType::Tie  ? blue.withAlpha (0.55f) : ledOff;
        if (isPlaying) led = amber;
        if (beyond)    led = led.withAlpha (0.18f);
        const float cx = (float) x + colW * 0.5f;
        if (isPlaying) { g.setColour (amber.withAlpha (0.25f)); g.fillEllipse (cx - 8.0f, 0.0f, 16.0f, 16.0f); }
        g.setColour (juce::Colour (0xff07090c));  g.fillEllipse (cx - 5.0f, 3.0f, 10.0f, 10.0f);
        g.setColour (led);                        g.fillEllipse (cx - 3.5f, 4.5f, 7.0f, 7.0f);
        g.setColour (isPlaying ? amber : (beyond ? dim.withAlpha (0.4f) : dim));
        g.setFont (juce::Font (juce::FontOptions (9.5f)));
        g.drawText (juce::String (st + 1), x, 14, colW, 11, juce::Justification::centred);

        // ---- note / tie
        if (s.type == avl::StepType::Note)
        {
            const int rowIdx = juce::jlimit (0, noteRows - 1, noteRows - 1 - ((int) s.note - viewBase));
            const bool inView = (int) s.note >= viewBase && (int) s.note < viewBase + noteRows;
            g.setColour ((s.accent ? amber : teal).withAlpha (s.active ? 1.0f : 0.35f));
            const auto cell = juce::Rectangle<int> (x + 2, noteTop + rowIdx * rowH + 1, colW - 4, rowH - 2);
            if (inView) g.fillRoundedRectangle (cell.toFloat(), 2.0f); else g.drawRect (cell);
            if (s.slide) { g.setColour (juce::Colours::white); g.fillRect (cell.getRight() - 7, cell.getCentreY() - 1, 7, 2); }
        }
        else if (s.type == avl::StepType::Tie)
        {
            for (int j = st - 1; j >= 0; --j)
                if (p.steps[j].type == avl::StepType::Note)
                {
                    const int rowIdx = juce::jlimit (0, noteRows - 1, noteRows - 1 - ((int) p.steps[j].note - viewBase));
                    g.setColour (blue.withAlpha (s.active ? 0.9f : 0.3f));
                    g.fillRect (x, noteTop + rowIdx * rowH + 3, colW, rowH - 6);
                    break;
                }
        }

        // ---- flags and per-step values
        auto flag = [&] (int row, bool on, juce::Colour col)
        {
            const float fy = (float) (extraTop + row * extraRowH + extraRowH / 2);
            g.setColour (juce::Colour (0xff07090c)); g.fillEllipse (cx - 5.0f, fy - 5.0f, 10.0f, 10.0f);
            g.setColour (on ? col : ledOff);         g.fillEllipse (cx - 3.5f, fy - 3.5f, 7.0f, 7.0f);
        };
        flag (0, s.accent != 0, amber);  flag (1, s.slide != 0, juce::Colours::white);
        flag (2, s.modEnv != 0, violet); flag (3, s.active != 0, teal);

        g.setColour (text);
        g.drawText (gateTxt[s.gateIdx & 3],   x, extraTop + 4 * extraRowH, colW, extraRowH, juce::Justification::centred);
        g.drawText (slideTxt[s.slideIdx & 3], x, extraTop + 5 * extraRowH, colW, extraRowH, juce::Justification::centred);
        g.setColour (s.filterCv == 0 ? dim : (s.filterCv > 0 ? amber : blue));
        g.drawText (juce::String (s.filterCv), x, extraTop + 6 * extraRowH, colW, extraRowH, juce::Justification::centred);

        if (beyond)    { g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (x, headerH, colW, totalHeight() - headerH); }
        if (isPlaying) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (x, headerH, colW, totalHeight() - headerH); }
        g.setColour (juce::Colour (0xff0b0e13));
        g.drawVerticalLine (x, (float) headerH, (float) totalHeight());
        if (c % 4 == 0) { g.setColour (border); g.drawVerticalLine (x, (float) headerH, (float) totalHeight()); }
    }
}

void StepGrid::mouseDown (const juce::MouseEvent& e)
{
    dragStep = -1;
    int st = 0, row = 0, ex = 0;
    if (! locate (e.getPosition(), st, row, ex)) return;
    auto& s = proc.currentPattern().steps[st];

    if (ex < 0)
    {
        const int note = viewBase + (noteRows - 1 - row);
        if (e.mods.isPopupMenu())
            s.type = (s.type == avl::StepType::Tie) ? avl::StepType::Rest : avl::StepType::Tie;
        else if (s.type == avl::StepType::Note && (int) s.note == note)
            s.type = avl::StepType::Rest;
        else { s.type = avl::StepType::Note; s.note = (uint8_t) juce::jlimit (0, 127, note); }
    }
    else switch (ex)
    {
        case 0: s.accent  ^= 1; break;
        case 1: s.slide   ^= 1; break;
        case 2: s.modEnv  ^= 1; break;
        case 3: s.active  ^= 1; break;
        case 4: s.gateIdx  = (uint8_t) ((s.gateIdx + 1) & 3); break;
        case 5: s.slideIdx = (uint8_t) ((s.slideIdx + 1) & 3); break;
        case 6: dragStep = st; dragStartCv = s.filterCv; break;
        default: break;
    }
    repaint();
}

void StepGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStep < 0) return;
    proc.currentPattern().steps[dragStep].filterCv = (int8_t) juce::jlimit (-64, 48, dragStartCv - e.getDistanceFromDragStartY() / 3);
    repaint();
}

void StepGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    int st = 0, row = 0, ex = 0;
    if (locate (e.getPosition(), st, row, ex) && ex == 6) { proc.currentPattern().steps[st].filterCv = 0; repaint(); }
}

//==============================================================================
void AcidForgeEditor::addKnob (Knob& k, const char* id, const char* text)
{
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 58, 14);
    addAndMakeVisible (k.slider);
    k.label.setText (text, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (spaced (10.0f, true, 0.08f));
    k.label.setColour (juce::Label::textColourId, theme::text);
    addAndMakeVisible (k.label);
    k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.slider);
}

void AcidForgeEditor::addCombo (Combo& c, const char* id, const char* text)
{
    if (auto* cp = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
        c.box.addItemList (cp->choices, 1);
    addAndMakeVisible (c.box);
    c.label.setText (text, juce::dontSendNotification);
    c.label.setFont (spaced (9.5f, true, 0.08f));
    addAndMakeVisible (c.label);
    c.att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, c.box);
}

void AcidForgeEditor::addToggle (Toggle& t, const char* id, const char* text)
{
    t.button.setButtonText (text);
    addAndMakeVisible (t.button);
    t.att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, t.button);
}

AcidForgeEditor::AcidForgeEditor (AcidForgeProcessor& p) : AudioProcessorEditor (&p), proc (p), grid (p)
{
    setLookAndFeel (&laf);

    addKnob (tune, "tune", "TUNE");       addKnob (sub, "sub", "SUB");
    addKnob (cutoff, "cutoff", "CUTOFF"); addKnob (res, "res", "RESO"); addKnob (tracking, "tracking", "TRACK");
    addKnob (envMod, "envMod", "ENV MOD"); addKnob (envDecay, "envDecay", "ENV DEC");
    addKnob (accDecay, "accDecay", "ACC DEC"); addKnob (accent, "accent", "ACCENT");
    addKnob (vcaDecay, "vcaDecay", "VCA DEC");
    addKnob (modAtt, "modAtt", "ATTACK"); addKnob (modDec, "modDec", "DECAY");
    addKnob (modVcf, "modVcf", "VCF DEPTH"); addKnob (modVca, "modVca", "VCA DEPTH");
    addKnob (volume, "volume", "VOLUME");

    addCombo (mainWave, "mainWave", "MAIN WAVE"); addCombo (subWave, "subWave", "SUB WAVE"); addCombo (subOct, "subOct", "SUB OCT");
    addToggle (fullRange, "fullRange", "Full range (FR)"); addToggle (extCutoff, "extCutoff", "Extended cutoff");
    addCombo (seqMode, "seqMode", "SEQUENCER"); addCombo (bank, "bank", "BANK"); addCombo (patt, "patt", "PATTERN"); addCombo (track, "track", "TRACK");
    addToggle (run, "run", "Run"); addToggle (rtAcc, "rtAcc", "RT Acc"); addToggle (rtSld, "rtSld", "RT Sld");
    addToggle (rtEnv, "rtEnv", "RT Env"); addToggle (rtMute, "rtMute", "RT Mute");

    tempo.setTextValueSuffix (" bpm");
    tempo.setColour (juce::Slider::textBoxTextColourId, theme::text);
    addAndMakeVisible (tempo);
    tempoAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "tempo", tempo);
    tempoLabel.setText ("TEMPO  (standalone only; hosts use their own)", juce::dontSendNotification);
    tempoLabel.setFont (spaced (9.5f, true, 0.08f));
    addAndMakeVisible (tempoLabel);

    // pattern-level controls
    patLabel.setText ("PATTERN", juce::dontSendNotification);
    patLabel.setFont (spaced (11.0f, true, 0.15f));
    patLabel.setColour (juce::Label::textColourId, theme::amber);
    addAndMakeVisible (patLabel);
    for (int i = 1; i <= 64; ++i) lengthBox.addItem ("Length " + juce::String (i), i);
    const char* sigs[8] { "Step 1/32", "Step 1/16", "Step 1/8", "Step 1/4", "Step 1/32 T", "Step 1/16 T", "Step 1/8 T", "Step 1/4 T" };
    for (int i = 0; i < 8; ++i) timeSigBox.addItem (sigs[i], i + 1);
    for (int i = 0; i < 8; ++i) shuffleBox.addItem ("Shuffle " + juce::String (i), i + 1);
    const char* dirs[4] { "Forward", "Reverse", "Pendulum", "Random" };
    for (int i = 0; i < 4; ++i) dirBox.addItem (dirs[i], i + 1);
    transposeSlider.setRange (-24, 24, 1);
    transposeSlider.setTextValueSuffix (" st");
    for (auto* c : { &lengthBox, &timeSigBox, &shuffleBox, &dirBox }) addAndMakeVisible (*c);
    addAndMakeVisible (transposeSlider);

    lengthBox.onChange  = [this] { pat().length    = lengthBox.getSelectedId(); grid.repaint(); };
    timeSigBox.onChange = [this] { pat().timeSig   = timeSigBox.getSelectedId() - 1; };
    shuffleBox.onChange = [this] { pat().shuffle   = shuffleBox.getSelectedId() - 1; };
    dirBox.onChange     = [this] { pat().direction = dirBox.getSelectedId() - 1; };
    transposeSlider.onValueChange = [this] { pat().transpose = (int) transposeSlider.getValue(); };

    for (int i = 0; i < 4; ++i)
    {
        secBtn[i].setButtonText ("Steps " + juce::String (i * 16 + 1) + "-" + juce::String (i * 16 + 16));
        secBtn[i].setClickingTogglesState (true);
        secBtn[i].setRadioGroupId (101);
        secBtn[i].onClick = [this, i] { grid.setSection (i); };
        addAndMakeVisible (secBtn[i]);
    }
    secBtn[0].setToggleState (true, juce::dontSendNotification);
    octDown.onClick = [this] { grid.shiftView (-12); };
    octUp.onClick   = [this] { grid.shiftView (12); };
    clearBtn.onClick = [this] { pat().clear(); refreshPatternControls(); grid.repaint(); };
    copyBtn.onClick  = [this] { proc.copyBuffer = pat(); proc.copyValid = true; };
    pasteBtn.onClick = [this] { if (proc.copyValid) { pat() = proc.copyBuffer; refreshPatternControls(); grid.repaint(); } };
    rotLBtn.onClick  = [this] { pat().rotate (-1); grid.repaint(); };
    rotRBtn.onClick  = [this] { pat().rotate (1);  grid.repaint(); };
    randBtn.onClick  = [this] { pat().randomize ((uint32_t) juce::Random::getSystemRandom().nextInt()); grid.repaint(); };
    for (auto* b : { &octDown, &octUp, &clearBtn, &copyBtn, &pasteBtn, &rotLBtn, &rotRBtn, &randBtn }) addAndMakeVisible (*b);

    hint.setText ("Click: note  |  right-click: tie  |  ACC / SLD / ENV / ACT: click to toggle  |  GATE, SLIDE: click to cycle  |  FILT CV: drag, double-click = 0  |  MIDI: note 0 or CC#80 = mod env, CC#74 = cutoff",
                  juce::dontSendNotification);
    hint.setFont (juce::Font (juce::FontOptions (10.0f)));
    hint.setColour (juce::Label::textColourId, theme::dim);
    addAndMakeVisible (hint);
    addAndMakeVisible (grid);

    setSize (1000, 736);
    refreshPatternControls();
    startTimer (150);
}

AcidForgeEditor::~AcidForgeEditor() { setLookAndFeel (nullptr); }

void AcidForgeEditor::refreshPatternControls()
{
    const auto& p = pat();
    shownBank = proc.currentBank(); shownPatt = proc.currentPatternIndex();
    lengthBox.setSelectedId (juce::jlimit (1, 64, (int) p.length), juce::dontSendNotification);
    timeSigBox.setSelectedId (juce::jlimit (0, 7, (int) p.timeSig) + 1, juce::dontSendNotification);
    shuffleBox.setSelectedId (juce::jlimit (0, 7, (int) p.shuffle) + 1, juce::dontSendNotification);
    dirBox.setSelectedId (juce::jlimit (0, 3, (int) p.direction) + 1, juce::dontSendNotification);
    transposeSlider.setValue (p.transpose, juce::dontSendNotification);
}

void AcidForgeEditor::timerCallback()
{
    if (shownBank != proc.currentBank() || shownPatt != proc.currentPatternIndex())
    {
        refreshPatternControls();
        grid.repaint();
    }
}

void AcidForgeEditor::paint (juce::Graphics& g)
{
    // chassis
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff141a23), 0.0f, 0.0f, theme::bg, 0.0f, (float) getHeight(), false));
    g.fillAll();

    // header: own mark (diamond + saw wave) and wordmark
    const float mx = 34.0f, my = 24.0f;
    juce::Path diamond;
    diamond.startNewSubPath (mx, my - 14.0f); diamond.lineTo (mx + 14.0f, my);
    diamond.lineTo (mx, my + 14.0f);          diamond.lineTo (mx - 14.0f, my); diamond.closeSubPath();
    g.setColour (theme::amber);
    g.strokePath (diamond, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered));
    juce::Path saw;
    saw.startNewSubPath (mx - 8.0f, my + 5.0f); saw.lineTo (mx, my - 5.0f);
    saw.lineTo (mx, my + 5.0f);                 saw.lineTo (mx + 8.0f, my - 5.0f);
    g.setColour (theme::teal);
    g.strokePath (saw, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour (theme::text);
    g.setFont (spaced (22.0f, true, 0.22f));
    g.drawText ("ACIDFORGE", 62, 6, 260, 26, juce::Justification::left);
    g.setColour (theme::dim);
    g.setFont (spaced (9.5f, false, 0.2f));
    g.drawText ("BASS SYNTHESIZER  /  STEP SEQUENCER", 64, 30, 320, 12, juce::Justification::left);
    g.setColour (theme::border);
    g.drawHorizontalLine (46, 12.0f, (float) getWidth() - 12.0f);

    // knob plates
    for (auto& gr : groups)
    {
        const auto r = gr.first.toFloat();
        g.setGradientFill (juce::ColourGradient (theme::plateTop, 0.0f, r.getY(), theme::plate, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (theme::border);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (theme::amber);
        g.fillRect (r.getX() + 8.0f, r.getY() + 9.0f, 3.0f, 8.0f);
        g.setColour (theme::dim);
        g.setFont (spaced (9.5f, true, 0.18f));
        g.drawText (gr.second, (int) r.getX() + 15, (int) r.getY() + 6, 140, 14, juce::Justification::left);
    }

    // control strip backing
    const auto strip = juce::Rectangle<float> (8.0f, 176.0f, (float) getWidth() - 16.0f, 146.0f);
    g.setColour (theme::plate.withAlpha (0.65f));
    g.fillRoundedRectangle (strip, 6.0f);
    g.setColour (theme::border);
    g.drawRoundedRectangle (strip, 6.0f, 1.0f);
}

void AcidForgeEditor::resized()
{
    groups.clear();
    int x = 12;
    const int y = 76;
    auto place = [&] (std::initializer_list<Knob*> ks, const char* title)
    {
        const int x0 = x;
        for (auto* k : ks) { k->label.setBounds (x, y, 62, 14); k->slider.setBounds (x, y + 14, 62, 76); x += 62; }
        groups.push_back ({ juce::Rectangle<int> (x0 - 4, 52, x - x0 + 8, 118), title });
        x += 10;
    };
    place ({ &tune, &sub }, "OSCILLATOR");
    place ({ &cutoff, &res, &tracking }, "FILTER");
    place ({ &envMod, &envDecay, &accDecay, &accent }, "FILTER ENV");
    place ({ &vcaDecay }, "AMP");
    place ({ &modAtt, &modDec, &modVcf, &modVca }, "MOD ENVELOPE");
    place ({ &volume }, "OUT");

    auto combo = [] (Combo& c, int x0, int y0, int w) { c.label.setBounds (x0, y0, w, 14); c.box.setBounds (x0, y0 + 14, w, 22); };

    int cx = 18, ry = 182;
    combo (mainWave, cx, ry, 90); cx += 98;
    combo (subWave,  cx, ry, 90); cx += 98;
    combo (subOct,   cx, ry, 60); cx += 80;
    fullRange.button.setBounds (cx, ry + 14, 130, 22);  cx += 138;
    extCutoff.button.setBounds (cx, ry + 14, 140, 22);

    cx = 18; ry = 224;
    combo (seqMode, cx, ry, 130); cx += 138;
    combo (bank,    cx, ry, 50);  cx += 58;
    combo (patt,    cx, ry, 62);  cx += 70;
    combo (track,   cx, ry, 62);  cx += 78;
    tempoLabel.setBounds (cx, ry, 280, 14); tempo.setBounds (cx, ry + 14, 210, 22); cx += 222;
    run.button.setBounds (cx, ry + 14, 56, 22); cx += 62;
    rtAcc.button.setBounds (cx, ry + 14, 72, 22);  cx += 74;
    rtSld.button.setBounds (cx, ry + 14, 72, 22);  cx += 74;
    rtEnv.button.setBounds (cx, ry + 14, 72, 22);  cx += 74;
    rtMute.button.setBounds (cx, ry + 14, 80, 22);

    cx = 18; ry = 266;
    patLabel.setBounds (cx, ry, 76, 24);  cx += 80;
    lengthBox.setBounds  (cx, ry, 96, 24); cx += 102;
    timeSigBox.setBounds (cx, ry, 100, 24); cx += 106;
    shuffleBox.setBounds (cx, ry, 96, 24); cx += 102;
    dirBox.setBounds     (cx, ry, 96, 24); cx += 102;
    transposeSlider.setBounds (cx, ry, 120, 24); cx += 130;
    for (auto* b : { &clearBtn, &copyBtn, &pasteBtn, &rotLBtn, &rotRBtn, &randBtn })
    { const bool small = (b == &rotLBtn || b == &rotRBtn); b->setBounds (cx, ry, small ? 30 : 60, 24); cx += small ? 34 : 64; }

    cx = 18; ry = 294;
    for (int i = 0; i < 4; ++i) { secBtn[i].setBounds (cx, ry, 96, 22); cx += 100; }
    cx += 10;
    octDown.setBounds (cx, ry, 56, 22); octUp.setBounds (cx + 60, ry, 56, 22);

    grid.setTopLeftPosition (12, 330);
    hint.setBounds (12, 330 + StepGrid::totalHeight() + 2, getWidth() - 24, 18);
}
