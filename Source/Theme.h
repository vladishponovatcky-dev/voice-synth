#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

// Современная спокойная тема: светлая и тёмная, шрифт Inter (OFL), плоские карточки, мягкие тени.
namespace Theme
{
    // ---- палитра (меняется через apply) ----
    inline juce::Colour bg, bgTop, bgBottom, card, cardBorder, field, fieldHover, panel;
    inline juce::Colour accent, accentSoft, accentText, text, dim, faint;
    inline juce::Colour chordTop, chordBottom, removeCol, addCol, moveCol, newCol;
    inline bool dark = false;

    inline void apply (bool isDark)
    {
        dark = isDark;
        if (! isDark)
        {
            bg = juce::Colour (0xfff1f4f9);
            card = juce::Colour (0xffffffff);
            cardBorder = juce::Colour (0xffe3e8ef);
            field = juce::Colour (0xfff4f6fa);
            fieldHover = juce::Colour (0xffe9eef5);
            panel = juce::Colour (0xfff7f9fc);
            accent = juce::Colour (0xff3d7bfa);
            accentSoft = juce::Colour (0xffe6eeff);
            accentText = juce::Colours::white;
            text = juce::Colour (0xff1d2633);
            dim = juce::Colour (0xff7b8798);
            faint = juce::Colour (0xffb7c0cc);
            chordTop = juce::Colour (0xffffffff);
            chordBottom = juce::Colour (0xfff3f6fb);
            removeCol = juce::Colour (0xffef5d5d);
            addCol = juce::Colour (0xff1fb57f);
            moveCol = juce::Colour (0xff3d7bfa);
            newCol = juce::Colour (0xff8b6cf0);
        }
        else
        {
            bg = juce::Colour (0xff111318);
            card = juce::Colour (0xff1a1d24);
            cardBorder = juce::Colour (0xff272b34);
            field = juce::Colour (0xff22262e);
            fieldHover = juce::Colour (0xff2a2f39);
            panel = juce::Colour (0xff15181e);
            accent = juce::Colour (0xff5b93ff);
            accentSoft = juce::Colour (0xff22314f);
            accentText = juce::Colours::white;
            text = juce::Colour (0xffe7eaf0);
            dim = juce::Colour (0xff8d96a5);
            faint = juce::Colour (0xff4a515e);
            chordTop = juce::Colour (0xff252a33);
            chordBottom = juce::Colour (0xff20242c);
            removeCol = juce::Colour (0xfff07272);
            addCol = juce::Colour (0xff35c98f);
            moveCol = juce::Colour (0xff5b93ff);
            newCol = juce::Colour (0xffa08bff);
        }
        bgTop = bg; bgBottom = bg;
    }

    // ---- шрифты ----
    inline juce::Typeface::Ptr regular()
    {
        static auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize);
        return t;
    }
    inline juce::Typeface::Ptr medium()
    {
        static auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize);
        return t;
    }
    inline juce::Typeface::Ptr semibold()
    {
        static auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
        return t;
    }
    inline juce::Font font (float h)     { return juce::Font (juce::FontOptions (regular()).withHeight (h)); }
    inline juce::Font fontMed (float h)  { return juce::Font (juce::FontOptions (medium()).withHeight (h)); }
    inline juce::Font fontBold (float h) { return juce::Font (juce::FontOptions (semibold()).withHeight (h)); }

    // Карточка с мягкой тенью
    inline void drawCard (juce::Graphics& g, juce::Rectangle<float> r, float radius = 12.0f)
    {
        juce::Path p;
        p.addRoundedRectangle (r, radius);
        juce::DropShadow (juce::Colours::black.withAlpha (dark ? 0.35f : 0.06f), 14, { 0, 3 }).drawForPath (g, p);
        g.setColour (card);
        g.fillPath (p);
        g.setColour (cardBorder);
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    // Стиль кнопок задаётся свойством "style": primary / ghost / (по умолчанию) soft. "icon": play / stop / plus / minus
    inline void setStyle (juce::Component& c, const char* style) { c.getProperties().set ("style", style); }
    inline void setIcon (juce::Component& c, const char* icon)   { c.getProperties().set ("icon", icon); }

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel() { refresh(); }

        void refresh()
        {
            setColourScheme ({ bg, card, card, cardBorder, text, accent, accentText, accent, text });
            setColour (juce::TextButton::buttonColourId, field);
            setColour (juce::TextButton::textColourOffId, text);
            setColour (juce::ComboBox::backgroundColourId, field);
            setColour (juce::ComboBox::textColourId, text);
            setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
            setColour (juce::ComboBox::arrowColourId, dim);
            setColour (juce::PopupMenu::backgroundColourId, card);
            setColour (juce::PopupMenu::textColourId, text);
            setColour (juce::PopupMenu::headerTextColourId, dim);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, accentSoft);
            setColour (juce::PopupMenu::highlightedTextColourId, dark ? juce::Colours::white : accent.darker (0.3f));
            setColour (juce::ToggleButton::textColourId, text);
            setColour (juce::ToggleButton::tickColourId, accent);
            setColour (juce::ToggleButton::tickDisabledColourId, faint);
            setColour (juce::Label::textColourId, text);
            setColour (juce::Slider::thumbColourId, accent);
            setColour (juce::Slider::trackColourId, accent);
            setColour (juce::Slider::backgroundColourId, field.contrasting (0.06f));
            setColour (juce::Slider::textBoxTextColourId, dim);
            setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
            setColour (juce::TooltipWindow::backgroundColourId, dark ? juce::Colour (0xff2a2f39) : juce::Colour (0xff1d2633));
            setColour (juce::TooltipWindow::textColourId, juce::Colours::white);
            setColour (juce::TooltipWindow::outlineColourId, juce::Colours::transparentBlack);
            setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            setColour (juce::ScrollBar::thumbColourId, faint);
            setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            setColour (juce::TextEditor::textColourId, text);
            setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.25f));
            setColour (juce::CaretComponent::caretColourId, accent);
            setColour (juce::AlertWindow::backgroundColourId, card);
            setColour (juce::AlertWindow::textColourId, text);
            setColour (juce::AlertWindow::outlineColourId, cardBorder);
        }

        juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
        {
            if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName()
                || f.getTypefaceName() == "<Sans-Serif>" || f.getTypefaceName().isEmpty())
                return f.isBold() ? semibold() : regular();
            return juce::LookAndFeel_V4::getTypefaceForFont (f);
        }

        // ---- кнопки ----
        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const auto style = b.getProperties()["style"].toString();
            const float rad = 8.0f;
            juce::Colour fill;
            if (style == "primary")      fill = accent;
            else if (style == "ghost")   fill = juce::Colours::transparentBlack;
            else                         fill = field;
            if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.5f);
            if (style == "primary")
            {
                if (down) fill = fill.darker (0.15f); else if (over) fill = fill.brighter (0.08f);
                juce::Path p; p.addRoundedRectangle (r, rad);
                juce::DropShadow (accent.withAlpha (0.35f), 8, { 0, 2 }).drawForPath (g, p);
            }
            else if (style == "ghost")
            {
                if (down) fill = fieldHover.darker (0.05f); else if (over) fill = fieldHover;
            }
            else
            {
                if (down) fill = fieldHover.darker (0.06f); else if (over) fill = fieldHover;
            }
            g.setColour (fill);
            g.fillRoundedRectangle (r, rad);
        }

        juce::Font getTextButtonFont (juce::TextButton&, int h) override { return fontMed (juce::jmin (13.5f, h * 0.48f)); }

        void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
        {
            const auto style = b.getProperties()["style"].toString();
            const auto icon = b.getProperties()["icon"].toString();
            juce::Colour c = style == "primary" ? accentText : text;
            if (! b.isEnabled()) c = c.withMultipliedAlpha (0.5f);
            auto r = b.getLocalBounds().toFloat().reduced (8.0f, 0.0f);
            auto f = getTextButtonFont (b, b.getHeight());
            g.setFont (f);
            const auto txt = b.getButtonText();
            const float tw = juce::GlyphArrangement::getStringWidth (f, txt);
            const float iconW = icon.isEmpty() ? 0.0f : (txt.isEmpty() ? 10.0f : 16.0f);
            float x = r.getCentreX() - (tw + iconW) * 0.5f;
            const float cy = r.getCentreY();
            if (icon.isNotEmpty())
            {
                g.setColour (icon == "play" || icon == "stop" ? (style == "primary" ? c : accent) : c);
                juce::Path p;
                if (icon == "play")      p.addTriangle (x, cy - 5.0f, x, cy + 5.0f, x + 8.5f, cy);
                else if (icon == "stop") p.addRoundedRectangle (x, cy - 4.5f, 9.0f, 9.0f, 1.5f);
                else if (icon == "plus") { p.addRectangle (x, cy - 1.0f, 10.0f, 2.0f); p.addRectangle (x + 4.0f, cy - 5.0f, 2.0f, 10.0f); }
                else if (icon == "minus") p.addRectangle (x, cy - 1.0f, 10.0f, 2.0f);
                g.fillPath (p);
                x += iconW;
            }
            g.setColour (c);
            g.drawText (txt, juce::Rectangle<float> (x, r.getY(), tw + 2.0f, r.getHeight()), juce::Justification::centredLeft, false);
        }

        // ---- переключатели (pill switch) ----
        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
        {
            auto r = b.getLocalBounds().toFloat();
            const float h = 18.0f, w = 32.0f;
            juce::Rectangle<float> sw (r.getX() + 2.0f, r.getCentreY() - h * 0.5f, w, h);
            const bool on = b.getToggleState();
            g.setColour (on ? accent : (over ? faint.brighter (0.05f) : faint));
            g.fillRoundedRectangle (sw, h * 0.5f);
            const float d = h - 4.0f;
            const float kx = on ? sw.getRight() - d - 2.0f : sw.getX() + 2.0f;
            g.setColour (juce::Colours::black.withAlpha (0.12f));
            g.fillEllipse (kx, sw.getY() + 2.5f, d, d);
            g.setColour (juce::Colours::white);
            g.fillEllipse (kx, sw.getY() + 2.0f, d, d);
            g.setColour (b.isEnabled() ? text : dim);
            g.setFont (fontMed (13.0f));
            g.drawText (b.getButtonText(), r.withTrimmedLeft (w + 10.0f), juce::Justification::centredLeft, true);
        }

        // ---- выпадающие списки ----
        void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
        {
            juce::Rectangle<float> r (0.0f, 0.0f, (float) w, (float) h);
            g.setColour (box.isMouseOver (true) ? fieldHover : field);
            g.fillRoundedRectangle (r.reduced (1.0f), 8.0f);
            juce::Path p;
            const float ax = (float) w - 15.0f, ay = (float) h * 0.5f;
            p.startNewSubPath (ax - 4.0f, ay - 2.0f);
            p.lineTo (ax, ay + 2.0f);
            p.lineTo (ax + 4.0f, ay - 2.0f);
            g.setColour (dim);
            g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        juce::Font getComboBoxFont (juce::ComboBox&) override { return fontMed (13.0f); }
        void positionComboBoxText (juce::ComboBox& box, juce::Label& l) override
        {
            l.setBounds (10, 1, box.getWidth() - 30, box.getHeight() - 2);
            l.setFont (getComboBoxFont (box));
        }

        // ---- меню ----
        juce::Font getPopupMenuFont() override { return font (14.0f); }
        void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
        {
            g.fillAll (card);
            g.setColour (cardBorder);
            g.drawRect (0, 0, w, h);
        }
        void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name) override
        {
            g.setFont (fontBold (11.5f));
            g.setColour (dim);
            g.drawText (name.toUpperCase(), area.reduced (12, 0).withTrimmedTop (4), juce::Justification::centredLeft, true);
        }

        // ---- слайдеры ----
        void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                               juce::Slider::SliderStyle, juce::Slider& s) override
        {
            const float cy = (float) y + (float) h * 0.5f;
            juce::Rectangle<float> track ((float) x + 2.0f, cy - 2.0f, (float) w - 4.0f, 4.0f);
            g.setColour (field.contrasting (dark ? 0.08f : 0.07f));
            g.fillRoundedRectangle (track, 2.0f);
            g.setColour (s.isEnabled() ? accent : faint);
            g.fillRoundedRectangle (track.withRight (pos), 2.0f);
            const float d = 14.0f;
            juce::Rectangle<float> thumb (pos - d * 0.5f, cy - d * 0.5f, d, d);
            juce::Path tp; tp.addEllipse (thumb);
            juce::DropShadow (juce::Colours::black.withAlpha (0.25f), 4, { 0, 1 }).drawForPath (g, tp);
            g.setColour (juce::Colours::white);
            g.fillEllipse (thumb);
            g.setColour (accent);
            g.drawEllipse (thumb.reduced (0.75f), 1.5f);
        }
        juce::Label* createSliderTextBox (juce::Slider& s) override
        {
            auto* l = juce::LookAndFeel_V4::createSliderTextBox (s);
            l->setFont (fontMed (12.0f));
            l->setColour (juce::Label::textColourId, dim);
            l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
            l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
            return l;
        }

        // ---- скроллбар ----
        void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                            int thumbStart, int thumbSize, bool over, bool) override
        {
            juce::Rectangle<float> t = vertical ? juce::Rectangle<float> ((float) x + (float) w * 0.5f - 2.0f, (float) thumbStart, 4.0f, (float) thumbSize)
                                                : juce::Rectangle<float> ((float) thumbStart, (float) y + (float) h * 0.5f - 2.0f, (float) thumbSize, 4.0f);
            g.setColour (over ? dim : faint);
            g.fillRoundedRectangle (t, 2.0f);
        }

        // ---- подсказки ----
        void drawTooltip (juce::Graphics& g, const juce::String& txt, int w, int h) override
        {
            g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
            g.fillRoundedRectangle (0, 0, (float) w, (float) h, 6.0f);
            g.setColour (juce::Colours::white);
            g.setFont (font (13.0f));
            g.drawFittedText (txt, juce::Rectangle<int> (w, h).reduced (8, 4), juce::Justification::centredLeft, 4);
        }
        juce::Rectangle<int> getTooltipBounds (const juce::String& txt, juce::Point<int> pos, juce::Rectangle<int> parent) override
        {
            const int w = juce::jmin (320, (int) juce::GlyphArrangement::getStringWidth (font (13.0f), txt) + 20);
            const int lines = 1 + (int) juce::GlyphArrangement::getStringWidth (font (13.0f), txt) / 300;
            const int h = 10 + lines * 17;
            return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                         pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h)
                       .constrainedWithin (parent);
        }

        juce::Font getAlertWindowMessageFont() override { return font (14.0f); }
        juce::Font getAlertWindowTitleFont() override { return fontBold (16.0f); }
    };
}
