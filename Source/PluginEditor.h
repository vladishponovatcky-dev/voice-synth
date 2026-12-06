#pragma once
#include "PluginProcessor.h"
#include "Theme.h"

// Осциллограмма голоса + удары драмов
class VoiceView : public juce::Component
{
public:
    explicit VoiceView (VoiceSynthProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override { if (onClick) onClick(); }
    bool dragHover = false;
    std::function<void()> onClick;

private:
    VoiceSynthProcessor& proc;
};

// Гармоники и форма волны / карта ударных
class TimbreView : public juce::Component
{
public:
    explicit TimbreView (VoiceSynthProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;

private:
    VoiceSynthProcessor& proc;
};

// Плитка экспорта: перетащи в FL (плейлист/Channel rack) или клик = сохранить и показать в папке
class ExportTile : public juce::Component, public juce::SettableTooltipClient
{
public:
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    juce::String title;
    std::function<juce::File()> make;
    std::function<void (const juce::File&)> onSaved;

private:
    bool dragging = false;
};

class VoiceSynthEditor : public juce::AudioProcessorEditor,
                         public juce::FileDragAndDropTarget,
                         private juce::ChangeListener,
                         private juce::Timer
{
public:
    explicit VoiceSynthEditor (VoiceSynthProcessor&);
    ~VoiceSynthEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { voiceView.dragHover = true; voiceView.repaint(); }
    void fileDragExit (const juce::StringArray&) override { voiceView.dragHover = false; voiceView.repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void refresh();
    void openFile();
    void applyTheme();

    VoiceSynthProcessor& proc;
    Theme::LookAndFeel lnf;
    juce::OwnedArray<juce::TextButton> typeButtons;
    juce::TextButton openBtn, themeBtn, recordBtn, playBtn, origBtn, clearBtn, winBtn, matchBtn, learnBtn, undoBtn;
    juce::ComboBox synthBox;
    std::unique_ptr<SynthWindow> synthWin;
    juce::Array<juce::PluginDescription> synthList;
    ExportTile tiles[4];
    juce::ToggleButton polyToggle;
    juce::Slider volSlider;
    juce::Label volLabel;
    VoiceView voiceView { proc };
    TimbreView timbreView { proc };
    juce::MidiKeyboardComponent keyboard;
    std::unique_ptr<juce::SliderParameterAttachment> volAttach;
    std::unique_ptr<juce::ButtonParameterAttachment> polyAttach;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> cardType, cardVoice, cardSound, cardExt;
    void fillSynthBox();
    void synthChosen();
    void openSynthWindow();
    void updateExtButtons();
    void startMatch (bool learnOnly);
    bool wasBusy = false, micOk = false, wasRec = false;
    void updateRecordButton();
    void updatePreviewButtons();
    int lastPreview = -1;
    juce::String lastSaved, extError;
    juce::TooltipWindow tooltipWindow { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceSynthEditor)
};
