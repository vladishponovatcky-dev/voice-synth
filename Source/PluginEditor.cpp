#include "PluginEditor.h"

namespace
{
juce::String u (const char* s) { return juce::String::fromUTF8 (s); }
juce::String u (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

juce::Colour drumColour (int cls)
{
    return cls == 0 ? Theme::accent : (cls == 1 ? Theme::addCol : Theme::newCol);
}

void sectionTitle (juce::Graphics& g, juce::Rectangle<int> card, const juce::String& t)
{
    g.setColour (Theme::dim);
    g.setFont (Theme::spaced (11.0f));
    g.drawText (t.toUpperCase(), card.getX() + 16, card.getY() + 10, card.getWidth() - 32, 16, juce::Justification::centredLeft);
}
}

// ================= VoiceView =================
void VoiceView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (dragHover ? Theme::accentSoft : Theme::field);
    g.fillRoundedRectangle (r, 10.0f);
    if (proc.isRecording())
    {
        g.setColour (Theme::removeCol);
        g.setFont (Theme::fontBold (16.0f));
        g.drawText (u ("● Запись  ") + juce::String (proc.recordedSeconds(), 1) + u (" с из 20"), r.withTrimmedBottom (r.getHeight() * 0.3f), juce::Justification::centred);
        const float lvl = juce::jlimit (0.0f, 1.0f, proc.micLevel());
        auto bar = juce::Rectangle<float> (r.getCentreX() - 160.0f, r.getCentreY() + 14.0f, 320.0f, 10.0f);
        g.setColour (Theme::faint.withAlpha (0.5f));
        g.fillRoundedRectangle (bar, 5.0f);
        g.setColour (lvl > 0.95f ? Theme::removeCol : Theme::addCol);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * std::sqrt (lvl)), 5.0f);
        return;
    }
    auto snd = proc.getSound();
    const bool busy = proc.isBusy();
    if (snd == nullptr || ! snd->profile.valid || snd->profile.peaks.empty())
    {
        juce::Path border;
        border.addRoundedRectangle (r.reduced (1.5f), 10.0f);
        juce::Path dashed;
        const float dash[] = { 6.0f, 5.0f };
        juce::PathStrokeType (1.3f).createDashedStroke (dashed, border, dash, 2);
        g.setColour (dragHover ? Theme::accent : Theme::faint);
        g.fillPath (dashed);
        g.setColour (Theme::text);
        g.setFont (Theme::fontMed (15.0f));
        g.drawText (busy ? u ("Обработка...") : u ("Нажми «Записать голос» или перетащи сюда файл"), r.withTrimmedBottom (r.getHeight() * 0.25f), juce::Justification::centred);
        g.setColour (Theme::dim);
        g.setFont (Theme::font (13.0f));
        g.drawText (u ("wav, mp3, flac, ogg, aiff · до 20 секунд · или нажми, чтобы выбрать файл"),
                    r.withTrimmedTop (r.getHeight() * 0.35f), juce::Justification::centred);
        return;
    }
    const auto& pk = snd->profile.peaks;
    const auto area = r.reduced (12.0f, 10.0f);
    const float cy = area.getCentreY(), hh = area.getHeight() * 0.5f;
    const float bw = area.getWidth() / (float) pk.size();
    g.setGradientFill (juce::ColourGradient (Theme::accent.withAlpha (busy ? 0.35f : 0.95f), area.getX(), cy, juce::Colour (0xff1f5fd6).withAlpha (busy ? 0.3f : 0.8f), area.getX(), area.getY(), true));
    for (size_t i = 0; i < pk.size(); ++i)
    {
        const float h = juce::jmax (1.0f, pk[i] * hh);
        g.fillRect (area.getX() + (float) i * bw, cy - h, juce::jmax (1.0f, bw - 0.3f), h * 2.0f);
    }
    if (snd->profile.type == vs::Drums)
    {
        static const char* lbl[] = { "Б", "М", "Х" };
        for (auto& h : snd->profile.drums.hits)
        {
            const float x = area.getX() + (float) (h.time / snd->profile.seconds) * area.getWidth();
            g.setColour (drumColour (h.cls));
            g.fillRect (x, area.getY(), 2.0f, area.getHeight());
            g.fillRoundedRectangle (x - 1.0f, area.getY(), 18.0f, 16.0f, 4.0f);
            g.setColour (juce::Colours::white);
            g.setFont (Theme::fontBold (11.0f));
            g.drawText (u (lbl[h.cls]), juce::Rectangle<float> (x - 1.0f, area.getY(), 18.0f, 16.0f), juce::Justification::centred);
        }
    }
    if (busy)
    {
        g.setColour (Theme::text);
        g.setFont (Theme::fontMed (15.0f));
        g.drawText (u ("Анализирую..."), r, juce::Justification::centred);
    }
}

// ================= TimbreView =================
void TimbreView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto snd = proc.getSound();
    if (snd == nullptr || ! snd->profile.valid)
    {
        g.setColour (Theme::dim);
        g.setFont (Theme::font (13.0f));
        g.drawFittedText (u ("Здесь появится звук, собранный из голоса. Играй с MIDI-клавиатуры или мышкой по клавишам внизу."),
                          getLocalBounds().reduced (4), juce::Justification::centredLeft, 3);
        return;
    }
    const auto& p = snd->profile;
    if (p.type == vs::Drums)
    {
        struct Col { const char* name; const char* keys; const vs::DrumParams* d; int cls; };
        const Col cols[] = { { "Бочка", "C · томы F G A B", &p.drums.kick, 0 },
                             { "Малый", "D, D#, E", &p.drums.snare, 1 },
                             { "Хэт", "F#, G# · открытый A#", &p.drums.hat, 2 } };
        const float w = r.getWidth() / 3.0f;
        for (int i = 0; i < 3; ++i)
        {
            auto c = juce::Rectangle<float> (r.getX() + w * (float) i, r.getY(), w, r.getHeight()).reduced (4.0f, 2.0f);
            g.setColour (Theme::field);
            g.fillRoundedRectangle (c, 10.0f);
            g.setColour (drumColour (cols[i].cls));
            g.fillRoundedRectangle (c.getX() + 12.0f, c.getY() + 14.0f, 10.0f, 10.0f, 3.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::fontBold (15.0f));
            g.drawText (u (cols[i].name), c.withTrimmedLeft (30.0f).withHeight (38.0f), juce::Justification::centredLeft);
            g.setColour (Theme::dim);
            g.setFont (Theme::font (12.5f));
            g.drawText (u ("Клавиши: ") + u (cols[i].keys), c.withTrimmedLeft (12.0f).withTrimmedTop (38.0f).withHeight (18.0f), juce::Justification::centredLeft);
            const juce::String found = cols[i].d->found > 0 ? u ("Из голоса: ") + juce::String (cols[i].d->found) + u (" уд.")
                                                            : u ("Не напето — звук по умолчанию");
            g.drawText (found, c.withTrimmedLeft (12.0f).withTrimmedTop (58.0f).withHeight (18.0f), juce::Justification::centredLeft);
        }
        return;
    }
    // светящийся круг: кадры тембра голоса как кольца + гармоники справа
    const float d = r.getHeight();
    auto orb = juce::Rectangle<float> (r.getX(), r.getY(), d, d).reduced (4.0f);
    auto hr = juce::Rectangle<float> (orb.getRight() + 18.0f, r.getY() + 6.0f, r.getRight() - orb.getRight() - 18.0f, r.getHeight() - 12.0f);
    {
        const auto c = orb.getCentre();
        const float R = orb.getWidth() * 0.5f;
        // корпус-ободок
        juce::Path rim; rim.addEllipse (orb);
        juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 14, { 0, 5 }).drawForPath (g, rim);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3f47), orb.getX(), orb.getY(), juce::Colour (0xff0c0d10), orb.getRight(), orb.getBottom(), false));
        g.fillEllipse (orb);
        juce::Path glow;
        glow.addCentredArc (c.x, c.y, R - 3.0f, R - 3.0f, 0.0f, -1.1f, 1.1f, true);
        juce::DropShadow (Theme::accent.withAlpha (0.7f), 8, {}).drawForPath (g, glow);
        g.setColour (Theme::accent.withAlpha (0.9f));
        g.strokePath (glow, juce::PathStrokeType (1.6f));
        // экран
        auto scr = orb.reduced (R * 0.13f);
        const float Rs = scr.getWidth() * 0.5f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff10263a), c.x, c.y - Rs * 0.4f, juce::Colour (0xff04070b), c.x, c.y + Rs, true));
        g.fillEllipse (scr);
        if (snd->wt.frames > 0)
        {
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path clip; clip.addEllipse (scr);
            g.reduceClipRegion (clip);
            const int F = snd->wt.frames, pts = 160;
            for (int f = 0; f < F; ++f)
            {
                const float* t = snd->wt.table (f, 0);
                const float k = (float) f / (float) juce::jmax (1, F - 1);
                juce::Path ring;
                for (int i = 0; i <= pts; ++i)
                {
                    const float th = juce::MathConstants<float>::twoPi * (float) i / (float) pts;
                    const float v = t[(i % pts) * vs::Wavetable::N / pts];
                    const float rad = Rs * (0.22f + 0.5f * k) + v * Rs * 0.22f;
                    const float x = c.x + std::cos (th + k * 1.4f) * rad, y = c.y + std::sin (th + k * 1.4f) * rad;
                    if (i == 0) ring.startNewSubPath (x, y); else ring.lineTo (x, y);
                }
                ring.closeSubPath();
                const auto col = juce::Colour (0xff1f5fd6).interpolatedWith (Theme::accent, k).interpolatedWith (juce::Colours::white, k * k * 0.5f);
                g.setColour (col.withAlpha (0.25f + 0.5f * k));
                g.strokePath (ring, juce::PathStrokeType (1.4f + k));
            }
            // блик
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.12f), c.x, scr.getY(), juce::Colours::transparentWhite, c.x, c.y, false));
            g.fillEllipse (scr.withHeight (Rs));
        }
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawEllipse (scr, 1.5f);
    }
    g.setColour (Theme::dim);
    g.setFont (Theme::spaced (10.5f));
    g.drawText (u ("ГАРМОНИКИ"), hr.withHeight (14.0f), juce::Justification::topLeft);
    const auto& tp = p.tone;
    if (! tp.frames.empty())
    {
        const auto& fr = tp.frames[tp.frames.size() / 2];
        const int nb = 32;
        auto ba = hr.withTrimmedTop (20.0f).withTrimmedBottom (4.0f);
        const float bw = ba.getWidth() / (float) nb;
        float mx = 1e-6f;
        for (int k = 0; k < nb; ++k) mx = juce::jmax (mx, fr[(size_t) k]);
        g.setColour (juce::Colour (0xff0f1114));
        g.fillRoundedRectangle (ba.expanded (4.0f), 6.0f);
        for (int k = 0; k < nb; ++k)
        {
            const float h = juce::jmax (1.5f, fr[(size_t) k] / mx * ba.getHeight());
            juce::Rectangle<float> bar (ba.getX() + (float) k * bw + 1.0f, ba.getBottom() - h, bw - 2.0f, h);
            g.setGradientFill (juce::ColourGradient (Theme::accent, bar.getX(), bar.getY(), juce::Colour (0xff1f5fd6), bar.getX(), ba.getBottom(), false));
            g.fillRoundedRectangle (bar, 1.5f);
        }
    }
}

// ================= ExportTile =================
void ExportTile::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool over = isMouseOver (true);
    g.setColour (over ? Theme::accentSoft : Theme::field);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (over ? Theme::accent : Theme::cardBorder);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);
    // значок «волна»
    juce::Path w;
    const float cx = r.getX() + 16.0f, cy = r.getCentreY();
    for (int i = 0; i <= 12; ++i)
    {
        const float x = cx - 7.0f + (float) i * 14.0f / 12.0f;
        const float y = cy + std::sin ((float) i * 1.05f) * 5.0f;
        if (i == 0) w.startNewSubPath (x, y); else w.lineTo (x, y);
    }
    g.setColour (Theme::accent);
    g.strokePath (w, juce::PathStrokeType (1.6f));
    g.setColour (Theme::text);
    g.setFont (Theme::fontMed (12.5f));
    g.drawText (title, r.withTrimmedLeft (28.0f).reduced (2.0f, 0.0f), juce::Justification::centredLeft, true);
}

void ExportTile::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || ! make) return;
    dragging = true;
    const auto f = make();
    if (f.existsAsFile())
    {
        if (onSaved) onSaved (f);
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
}

void ExportTile::mouseUp (const juce::MouseEvent& e)
{
    const bool wasDrag = dragging;
    dragging = false;
    if (wasDrag || e.getDistanceFromDragStart() >= 6 || ! make) return;
    const auto f = make();
    if (f.existsAsFile())
    {
        if (onSaved) onSaved (f);
        f.revealToUser();
    }
}

// ================= Editor =================
VoiceSynthEditor::VoiceSynthEditor (VoiceSynthProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    proc.darkTheme = true; // дизайн «железо» — только тёмный
    Theme::apply (true);
    lnf.refresh();
    setLookAndFeel (&lnf);

    for (int t = 0; t < vs::NumTypes; ++t)
    {
        auto* b = typeButtons.add (new juce::TextButton (u (vs::typeName (t))));
        b->onClick = [this, t] { proc.setSoundType (t); refresh(); };
        addAndMakeVisible (b);
    }
    openBtn.setButtonText (u ("Открыть файл..."));
    Theme::setStyle (openBtn, "soft");
    openBtn.onClick = [this] { openFile(); };
    addAndMakeVisible (openBtn);

    recordBtn.onClick = [this]
    {
        if (proc.isRecording()) proc.stopRecording();
        else proc.startRecording();
        updateRecordButton();
        voiceView.repaint();
    };
    addAndMakeVisible (recordBtn);
    updateRecordButton();

    playBtn.onClick = [this] { proc.preview (proc.previewMode() == VoiceSynthProcessor::PreviewPhrase ? 0 : VoiceSynthProcessor::PreviewPhrase); };
    origBtn.onClick = [this] { proc.preview (proc.previewMode() == VoiceSynthProcessor::PreviewOriginal ? 0 : VoiceSynthProcessor::PreviewOriginal); };
    playBtn.setTooltip (u ("Сыграть напетую мелодию готовым звуком"));
    origBtn.setTooltip (u ("Послушать исходную запись голоса"));
    addAndMakeVisible (playBtn);
    addAndMakeVisible (origBtn);
    updatePreviewButtons();

    for (int i = 0; i < 4; ++i)
    {
        tiles[i].make = [this, i]
        {
            const bool drums = proc.getSoundType() == vs::Drums;
            const int what = drums ? (i == 0 ? 0 : i + 1) : i; // драмы: бит, бочка, малый, хэт; иначе: фраза, нота
            return proc.exportWav (what);
        };
        tiles[i].onSaved = [this] (const juce::File& f) { lastSaved = f.getFileName(); repaint (cardSound); };
        tiles[i].setTooltip (u ("Перетащи в плейлист или Channel rack FL. Клик — сохранить в Документы\\Voice Synth и открыть папку."));
        addAndMakeVisible (tiles[i]);
    }

    Theme::setStyle (themeBtn, "ghost");
    themeBtn.onClick = [this] { proc.darkTheme = ! proc.darkTheme; applyTheme(); };
    addChildComponent (themeBtn); // тема одна, кнопка скрыта

    polyToggle.setButtonText (u ("Полифония"));
    polyToggle.setTooltip (u ("Вкл — можно играть аккорды. Выкл — одна нота с плавным переходом (легато)."));
    polyAttach = std::make_unique<juce::ButtonParameterAttachment> (*proc.poly, polyToggle);
    addAndMakeVisible (polyToggle);

    volSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    volSlider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    volSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volSlider.setPopupDisplayEnabled (true, true, this);
    volSlider.setDoubleClickReturnValue (true, 6.0);
    volSlider.setTooltip (u ("Громкость выхода. Двойной клик — +6 дБ."));
    volAttach = std::make_unique<juce::SliderParameterAttachment> (*proc.volume, volSlider);
    addAndMakeVisible (volSlider);
    volLabel.setText (u ("ВЫХОД"), juce::dontSendNotification);
    volLabel.setFont (Theme::spaced (10.5f));
    volLabel.setJustificationType (juce::Justification::centredRight);
    volLabel.setColour (juce::Label::textColourId, Theme::dim);
    addAndMakeVisible (volLabel);

    voiceView.onClick = [this] { if (! proc.isBusy() && ! proc.isRecording()) openFile(); };
    addAndMakeVisible (voiceView);
    addAndMakeVisible (timbreView);

    keyboard.setAvailableRange (24, 96);
    keyboard.setLowestVisibleKey (36);
    keyboard.setKeyWidth (20.0f);
    keyboard.setWantsKeyboardFocus (false);
    addAndMakeVisible (keyboard);

    // ---- внешний синт ----
    synthBox.onChange = [this] { synthChosen(); };
    addAndMakeVisible (synthBox);
    winBtn.setButtonText (u ("Окно синта"));
    winBtn.onClick = [this] { openSynthWindow(); };
    addAndMakeVisible (winBtn);
    matchBtn.onClick = [this]
    {
        if (proc.match.isRunning()) { proc.match.cancel(); return; }
        startMatch (false);
    };
    matchBtn.setTooltip (u ("Плагин сам крутит ручки синта (фильтр, огибающие, волна, шум), пока звук не станет похож на голос. 1–3 минуты."));
    addAndMakeVisible (matchBtn);
    learnBtn.setButtonText (u ("Изучить синт"));
    learnBtn.setTooltip (u ("Прогнать 600 случайных настроек и запомнить, как они звучат. Потом подбор начинается с ближайших."));
    learnBtn.onClick = [this] { startMatch (true); };
    addAndMakeVisible (learnBtn);
    undoBtn.setButtonText (u ("Вернуть как было"));
    undoBtn.onClick = [this] { proc.match.undo (proc.slot); updateExtButtons(); };
    addAndMakeVisible (undoBtn);
    proc.slot.beforeUnload = [this] { synthWin.reset(); proc.match.cancel(); };
    proc.slot.onChanged = [this] { fillSynthBox(); updateExtButtons(); };
    proc.match.onUpdate = [this] { updateExtButtons(); repaint (cardExt); };
    fillSynthBox();

    clearBtn.setButtonText (u ("Удалить запись"));
    clearBtn.onClick = [this] { proc.clearRecording(); refresh(); };
    addAndMakeVisible (clearBtn);

    proc.addChangeListener (this);
    setSize (840, 800);
    applyTheme();
    startTimerHz (15);
}

VoiceSynthEditor::~VoiceSynthEditor()
{
    proc.slot.beforeUnload = nullptr;
    proc.slot.onChanged = nullptr;
    proc.match.onUpdate = nullptr;
    synthWin.reset();
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void VoiceSynthEditor::applyTheme()
{
    Theme::apply (proc.darkTheme);
    lnf.refresh();
    themeBtn.setButtonText (proc.darkTheme ? u ("Светлая тема") : u ("Тёмная тема"));
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, Theme::dark ? juce::Colour (0xffd9dde4) : juce::Colours::white);
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, Theme::dark ? juce::Colour (0xff15181e) : juce::Colour (0xff2a2f39));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, Theme::cardBorder.darker (0.2f));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, Theme::accent.withAlpha (0.7f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, Theme::accent.withAlpha (0.25f));
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    keyboard.setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, Theme::field);
    keyboard.setColour (juce::MidiKeyboardComponent::upDownButtonArrowColourId, Theme::dim);
    sendLookAndFeelChange();
    refresh();
}

void VoiceSynthEditor::refresh()
{
    const int t = proc.getSoundType();
    for (int i = 0; i < typeButtons.size(); ++i)
    {
        Theme::setStyle (*typeButtons[i], i == t ? "primary" : "soft");
        typeButtons[i]->repaint();
    }
    polyToggle.setEnabled (t != vs::Drums);
    {
        const auto snd = proc.getSound();
        const bool ok = snd != nullptr && snd->profile.valid;
        const bool drums = t == vs::Drums;
        const char* names[2][4] = { { "Фраза", "Нота C5", "", "" }, { "Бит", "Бочка", "Малый", "Хэт" } };
        for (int i = 0; i < 4; ++i)
        {
            tiles[i].title = u (names[drums ? 1 : 0][i]);
            tiles[i].setVisible (ok && tiles[i].title.isNotEmpty() && ! (i == 0 && snd->profile.phrase.empty()));
            tiles[i].repaint();
        }
    }
    updatePreviewButtons();
    updateExtButtons();
    voiceView.repaint();
    timbreView.repaint();
    repaint();
}

void VoiceSynthEditor::startMatch (bool learnOnly)
{
    juce::String err;
    if (! proc.startMatch (learnOnly, err)) extError = err;
    else extError.clear();
    updateExtButtons();
    repaint (cardExt);
}

void VoiceSynthEditor::fillSynthBox()
{
    synthBox.clear (juce::dontSendNotification);
    synthList = SynthLibrary::get().instruments();
    synthBox.addItem (u ("Встроенный (из голоса)"), 1);
    if (! synthList.isEmpty()) synthBox.addSectionHeading (u ("Установленные синты"));
    int sel = 1;
    const auto cur = proc.slot.isActive() ? proc.slot.getDescription() : juce::PluginDescription();
    for (int i = 0; i < synthList.size(); ++i)
    {
        synthBox.addItem (synthList[i].name + (synthList[i].manufacturerName.isNotEmpty() ? "  (" + synthList[i].manufacturerName + ")" : juce::String()), 10 + i);
        if (proc.slot.isActive() && (synthList[i].fileOrIdentifier == cur.fileOrIdentifier && synthList[i].name == cur.name)) sel = 10 + i;
    }
    if (proc.slot.isActive() && sel == 1)
    {
        synthBox.addItem (proc.slot.getName(), 5);
        sel = 5;
    }
    synthBox.addSeparator();
    synthBox.addItem (SynthLibrary::get().isScanning() ? u ("Идёт поиск синтов...") : u ("Найти установленные синты..."), 900);
    synthBox.setSelectedId (sel, juce::dontSendNotification);
}

void VoiceSynthEditor::synthChosen()
{
    const int id = synthBox.getSelectedId();
    if (id == 900)
    {
        extError = u ("Ищу синты в папках VST3... (Serum 2, Pigments и др.)");
        repaint (cardExt);
        juce::Component::SafePointer<VoiceSynthEditor> safe (this);
        SynthLibrary::get().startScan ([safe]
        {
            if (safe == nullptr) return;
            safe->extError = u ("Найдено синтов: ") + juce::String (SynthLibrary::get().instruments().size());
            safe->fillSynthBox();
            safe->repaint (safe->cardExt);
        });
        fillSynthBox();
        return;
    }
    if (id == 1) { proc.slot.unload(); updateExtButtons(); return; }
    if (id >= 10 && id - 10 < synthList.size())
    {
        extError = u ("Загружаю ") + synthList[id - 10].name + "...";
        repaint (cardExt);
        juce::Component::SafePointer<VoiceSynthEditor> safe (this);
        proc.slot.load (synthList[id - 10], [safe] (const juce::String& err)
        {
            if (safe == nullptr) return;
            safe->extError = err.isEmpty() ? juce::String() : u ("Ошибка: ") + err;
            safe->fillSynthBox();
            safe->updateExtButtons();
            if (err.isEmpty())
            {
                safe->openSynthWindow();
                const auto snd = safe->proc.getSound();
                if (snd != nullptr && snd->profile.valid && snd->profile.type != vs::Drums) safe->startMatch (false); // сразу подобрать под голос
            }
        });
    }
}

void VoiceSynthEditor::openSynthWindow()
{
    auto* inst = proc.slot.getInstance();
    if (inst == nullptr) return;
    if (synthWin != nullptr)
    {
        if (synthWin->isMinimised()) synthWin->setMinimised (false);
        else if (synthWin->isActiveWindow()) { synthWin.reset(); updateExtButtons(); return; } // повторное нажатие закрывает
        synthWin->toFront (true);
        return;
    }
    juce::Component::SafePointer<VoiceSynthEditor> safe (this);
    synthWin = std::make_unique<SynthWindow> (*inst, [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->synthWin.reset(); safe->updateExtButtons(); } });
    });
    updateExtButtons();
}

void VoiceSynthEditor::updateExtButtons()
{
    const bool ext = proc.slot.isActive();
    const bool run = proc.match.isRunning();
    const auto snd = proc.getSound();
    const bool voiceOk = snd != nullptr && snd->profile.valid;
    winBtn.setEnabled (ext);
    winBtn.setButtonText (synthWin != nullptr ? u ("Показать синт") : u ("Окно синта"));
    matchBtn.setButtonText (run ? u ("Стоп") : u ("Подобрать под голос"));
    Theme::setStyle (matchBtn, "primary");
    Theme::setIcon (matchBtn, run ? "stop" : "play");
    matchBtn.setEnabled (ext && (run || (voiceOk && snd->profile.type != vs::Drums)));
    learnBtn.setEnabled (ext && ! run && voiceOk);
    undoBtn.setEnabled (ext && ! run && proc.match.canUndo());
    synthBox.setEnabled (! run);
    matchBtn.repaint();
}

void VoiceSynthEditor::updatePreviewButtons()
{
    const int m = proc.previewMode();
    playBtn.setButtonText (m == VoiceSynthProcessor::PreviewPhrase ? u ("Стоп") : u ("Прослушать"));
    Theme::setIcon (playBtn, m == VoiceSynthProcessor::PreviewPhrase ? "stop" : "play");
    Theme::setStyle (playBtn, "primary");
    origBtn.setButtonText (m == VoiceSynthProcessor::PreviewOriginal ? u ("Стоп") : u ("Оригинал"));
    Theme::setIcon (origBtn, m == VoiceSynthProcessor::PreviewOriginal ? "stop" : "play");
    Theme::setStyle (origBtn, "soft");
    const auto snd = proc.getSound();
    const bool ok = snd != nullptr && snd->profile.valid && ! proc.isBusy();
    playBtn.setEnabled (ok && ! snd->profile.phrase.empty());
    origBtn.setEnabled (ok);
    clearBtn.setEnabled (! proc.isBusy() && ! proc.isRecording() && (snd != nullptr || proc.getSourceName().isNotEmpty()));
    playBtn.repaint();
    origBtn.repaint();
    lastPreview = m;
}

void VoiceSynthEditor::updateRecordButton()
{
    const bool rec = proc.isRecording();
    recordBtn.setButtonText (rec ? u ("Стоп") : u ("Записать голос"));
    Theme::setIcon (recordBtn, rec ? "stop" : "play");
    Theme::setStyle (recordBtn, "primary");
    recordBtn.setTooltip (u ("Пишет с канала микшера, где стоит эффект Voice Mic"));
    recordBtn.repaint();
}

void VoiceSynthEditor::timerCallback()
{
    const bool rec = proc.isRecording();
    if (rec && proc.recordedSeconds() >= 20.0) proc.stopRecording();
    const bool b = proc.isBusy();
    const bool m = proc.micConnected();
    if (rec != wasRec) updateRecordButton();
    if (proc.previewMode() != lastPreview || b != wasBusy) updatePreviewButtons();
    if (b || rec || b != wasBusy || rec != wasRec || m != micOk) { voiceView.repaint(); repaint (cardVoice); }
    wasBusy = b;
    wasRec = rec;
    micOk = m;
}

void VoiceSynthEditor::openFile()
{
    chooser = std::make_unique<juce::FileChooser> (u ("Запись голоса"), juce::File(), "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f.existsAsFile()) proc.loadFile (f);
                          });
}

bool VoiceSynthEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;mp3;flac;ogg;aif;aiff")) return true;
    return false;
}

void VoiceSynthEditor::filesDropped (const juce::StringArray& files, int, int)
{
    voiceView.dragHover = false;
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;mp3;flac;ogg;aif;aiff")) { proc.loadFile (juce::File (f)); break; }
    voiceView.repaint();
}

void VoiceSynthEditor::paint (juce::Graphics& g)
{
    // корпус: тёмный металл с лёгкой шлифовкой
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff22252b), 0.0f, 0.0f, juce::Colour (0xff0e0f12), 0.0f, bounds.getBottom(), false));
    g.fillAll();
    {
        juce::Random rnd (7);
        for (int i = 0; i < 260; ++i)
        {
            const float y = rnd.nextFloat() * bounds.getHeight();
            g.setColour (juce::Colours::white.withAlpha (0.008f + rnd.nextFloat() * 0.012f));
            g.drawHorizontalLine ((int) y, 0.0f, bounds.getWidth());
        }
    }
    const juce::Point<float> screws[] = { { 14.0f, 14.0f }, { bounds.getRight() - 14.0f, 14.0f },
                                          { 14.0f, bounds.getBottom() - 14.0f }, { bounds.getRight() - 14.0f, bounds.getBottom() - 14.0f } };
    for (auto pt : screws) Theme::drawScrew (g, pt.x, pt.y);
    g.setColour (Theme::text);
    g.setFont (Theme::fontBold (22.0f).withExtraKerningFactor (0.45f));
    g.drawText ("VOICE SYNTH", 0, 14, getWidth(), 28, juce::Justification::centred);
    g.setColour (Theme::dim);
    g.setFont (Theme::font (12.0f));
    g.drawText (u ("напой звук — играй им с MIDI-клавиатуры  ·  v0.4.2"), 0, 42, getWidth(), 16, juce::Justification::centred);

    for (auto c : { cardType, cardVoice, cardSound, cardExt }) Theme::drawCard (g, c.toFloat());
    sectionTitle (g, cardExt.withWidth (400), u ("4. Синтезатор (Serum 2, Pigments...)"));
    {
        const bool run = proc.match.isRunning();
        juce::String st = extError.isNotEmpty() ? extError : proc.match.status();
        if (st.isEmpty())
            st = proc.slot.isActive() ? u ("Играет ") + proc.slot.getName() + u (". «Подобрать под голос» накрутит его ручки под твой звук. Совет: сначала выбери в нём похожий пресет.")
                                      : u ("Сейчас играет встроенный звук из голоса. Выбери синт из списка, чтобы подобрать звук в нём.");
        g.setColour (run ? Theme::accent : Theme::dim);
        g.setFont (Theme::fontMed (12.5f));
        g.drawText (st, cardExt.getX() + 16, cardExt.getBottom() - 28, cardExt.getWidth() - 32 - (run ? 170 : 0), 20, juce::Justification::centredLeft, true);
        if (run)
        {
            juce::Rectangle<float> bar ((float) cardExt.getRight() - 176.0f, (float) cardExt.getBottom() - 21.0f, 160.0f, 6.0f);
            g.setColour (Theme::faint.withAlpha (0.5f));
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (Theme::accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, proc.match.progress())), 3.0f);
        }
    }
    sectionTitle (g, cardType, u ("1. Что напето"));
    sectionTitle (g, cardVoice.withWidth (260), u ("2. Голос"));
    sectionTitle (g, cardSound, u ("3. Звук"));

    // индикатор микрофона
    {
        const int x = recordBtn.getX() - 190;
        g.setColour (micOk ? Theme::addCol : Theme::faint);
        g.fillEllipse ((float) x, (float) cardVoice.getY() + 15.0f, 8.0f, 8.0f);
        g.setColour (micOk ? Theme::text : Theme::dim);
        g.setFont (Theme::font (12.5f));
        g.drawText (micOk ? u ("Микрофон подключён") : u ("Нет Voice Mic в микшере"), x + 14, cardVoice.getY() + 9, 176, 20, juce::Justification::centredLeft);
    }

    // строка статуса под осциллограммой
    g.setColour (proc.isBusy() ? Theme::accent : Theme::text);
    g.setFont (Theme::fontMed (13.0f));
    g.drawText (proc.getStatus(), cardVoice.getX() + 16, cardVoice.getBottom() - 28, cardVoice.getWidth() - 32 - 410, 20, juce::Justification::centredLeft);

    // огибающая звука
    if (auto snd = proc.getSound(); snd != nullptr && snd->profile.valid && snd->profile.type != vs::Drums)
    {
        const juce::String env = u ("Атака ") + juce::String (juce::roundToInt (snd->attack * 1000.0f)) + u (" мс · спад ")
                               + juce::String (snd->decay, 2) + u (" с · уровень ") + juce::String (juce::roundToInt (snd->sustain * 100.0f))
                               + u ("% · затухание ") + juce::String (snd->release, 2) + u (" с");
        g.setColour (Theme::dim);
        g.setFont (Theme::font (12.5f));
        g.drawText (env, timbreView.getX(), timbreView.getBottom() + 6, timbreView.getWidth(), 18, juce::Justification::centredLeft);
    }
    if (auto snd = proc.getSound(); snd != nullptr && snd->profile.valid)
    {
        g.setColour (Theme::text);
        g.setFont (Theme::fontMed (13.0f));
        g.drawText (u ("В проект:"), cardSound.getX() + 16, cardSound.getBottom() - 40, 80, 28, juce::Justification::centredLeft);
        g.setColour (Theme::dim);
        g.setFont (Theme::font (12.0f));
        g.drawText (lastSaved.isNotEmpty() ? u ("Сохранено: ") + lastSaved : u ("перетащи плитку в FL или кликни, чтобы сохранить WAV"),
                    tiles[3].getRight() + 12, cardSound.getBottom() - 40, cardSound.getRight() - tiles[3].getRight() - 28, 28, juce::Justification::centredLeft);
    }
}

void VoiceSynthEditor::resized()
{
    const int W = getWidth(), pad = 16;
    themeBtn.setBounds (W - pad - 130, 20, 130, 30);
    cardType = { pad, 68, W - 2 * pad, 82 };
    cardVoice = { pad, cardType.getBottom() + 10, W - 2 * pad, 190 };
    cardSound = { pad, cardVoice.getBottom() + 10, W - 2 * pad, 240 };

    {
        auto r = cardType.reduced (16, 0).withTrimmedTop (32).withHeight (36);
        const int n = typeButtons.size(), gap = 6;
        const int bw = (r.getWidth() - gap * (n - 1)) / n;
        for (int i = 0; i < n; ++i) typeButtons[i]->setBounds (r.getX() + i * (bw + gap), r.getY(), bw, r.getHeight());
    }
    openBtn.setBounds (cardVoice.getRight() - 16 - 140, cardVoice.getY() + 6, 140, 26);
    recordBtn.setBounds (openBtn.getX() - 8 - 160, cardVoice.getY() + 6, 160, 26);
    voiceView.setBounds (cardVoice.getX() + 16, cardVoice.getY() + 38, cardVoice.getWidth() - 32, cardVoice.getHeight() - 38 - 34);

    auto right = juce::Rectangle<int> (cardSound.getRight() - 16 - 230, cardSound.getY() + 34, 230, cardSound.getHeight() - 44);
    polyToggle.setBounds (right.getX() + 40, right.getY() + 2, 170, 26);
    volSlider.setBounds (W - 24 - 62, 4, 62, 62);
    volLabel.setBounds (W - 24 - 62 - 70, 26, 66, 16);
    timbreView.setBounds (cardSound.getX() + 16, cardSound.getY() + 34, cardSound.getWidth() - 32 - 250, 140);
    for (int i = 0; i < 4; ++i)
        tiles[i].setBounds (cardSound.getX() + 96 + i * 112, cardSound.getBottom() - 40, 104, 28);
    playBtn.setBounds (cardVoice.getRight() - 16 - 130 - 8 - 110, cardVoice.getBottom() - 30, 130, 24);
    origBtn.setBounds (cardVoice.getRight() - 16 - 110, cardVoice.getBottom() - 30, 110, 24);
    clearBtn.setBounds (playBtn.getX() - 8 - 130, cardVoice.getBottom() - 30, 130, 24);

    cardExt = { pad, cardSound.getBottom() + 10, W - 2 * pad, 92 };
    {
        int x = cardExt.getX() + 16;
        const int y = cardExt.getY() + 32, h = 28;
        synthBox.setBounds (x, y, 220, h); x += 228;
        winBtn.setBounds (x, y, 90, h); x += 98;
        matchBtn.setBounds (x, y, 180, h); x += 188;
        learnBtn.setBounds (x, y, 110, h); x += 118;
        undoBtn.setBounds (x, y, 130, h);
    }
    keyboard.setBounds (pad, cardExt.getBottom() + 12, W - 2 * pad, getHeight() - cardExt.getBottom() - 12 - pad);
}
