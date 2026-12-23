// Voice Mic — эффект на канал микшера с микрофоном. Пропускает звук без изменений
// и по команде из Voice Synth или Melody Helper записывает голос в общий буфер.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Link.h"

namespace
{
juce::String u (const char* s) { return juce::String::fromUTF8 (s); }
}

class MicProcessor : public juce::AudioProcessor
{
public:
    MicProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        link.open();
    }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        return in == out && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
    }

    void prepareToPlay (double sr, int) override { rate = sr; }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        auto* h = link.header;
        if (h == nullptr) return;
        const int n = buffer.getNumSamples();
        const int ch = juce::jmin (2, buffer.getNumChannels());
        h->heartbeat.fetch_add (1);
        float pk = 0.0f;
        for (int c = 0; c < ch; ++c) pk = juce::jmax (pk, buffer.getMagnitude (c, 0, n));
        h->level.store (juce::jmax (pk, h->level.load() * 0.85f));
        if (h->armed.load() == 0 || ch == 0) return;
        const juce::int64 c0 = link.available();
        if (c0 == 0)
        {
            h->sampleRate.store (rate);
            double ppq = -1.0, bpm = 0.0;
            bool playing = false;
            if (auto* ph = getPlayHead())
                if (auto pos = ph->getPosition())
                {
                    if (auto p = pos->getPpqPosition()) ppq = *p;
                    if (auto b = pos->getBpm()) bpm = *b;
                    playing = pos->getIsPlaying();
                }
            h->startPpq.store (ppq);
            h->bpm.store (bpm);
            h->playing.store (playing ? 1 : 0);
        }
        const int m = (int) juce::jmin<juce::int64> (n, vlink::kCapacity - c0);
        if (m <= 0) return;
        for (int i = 0; i < m; ++i)
        {
            float s = 0.0f;
            for (int c = 0; c < ch; ++c) s += buffer.getSample (c, i);
            link.data[c0 + i] = s / (float) ch;
        }
        h->count.store (c0 + m);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    vlink::Link link;
    double rate = 44100.0;
};

class MicEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MicEditor (MicProcessor& p) : AudioProcessorEditor (&p), proc (p)
    {
        setSize (360, 130);
        startTimerHz (20);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1a1d24));
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions().withHeight (18.0f).withStyle ("Bold")));
        g.drawText ("Voice Mic", 16, 12, 300, 24, juce::Justification::centredLeft);
        auto* h = proc.link.header;
        const bool rec = h != nullptr && h->armed.load() != 0;
        g.setFont (juce::Font (juce::FontOptions().withHeight (13.0f)));
        g.setColour (rec ? juce::Colour (0xffff5a5a) : juce::Colour (0xff8d96a5));
        g.drawText (h == nullptr ? u ("Ошибка: нет общего буфера") : (rec ? (h->owner.load() == vlink::MelodyHelper ? u ("● Идёт запись в Melody Helper") : u ("● Идёт запись в Voice Synth"))
                                                                                 : u ("Готов. Запись — кнопкой в Voice Synth или Melody Helper")),
                    16, 40, 330, 20, juce::Justification::centredLeft);
        const float lvl = h != nullptr ? juce::jlimit (0.0f, 1.0f, h->level.load()) : 0.0f;
        juce::Rectangle<float> bar (16.0f, 74.0f, 328.0f, 12.0f);
        g.setColour (juce::Colour (0xff2a2f39));
        g.fillRoundedRectangle (bar, 6.0f);
        g.setColour (lvl > 0.95f ? juce::Colour (0xffff5a5a) : juce::Colour (0xff35c98f));
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * std::sqrt (lvl)), 6.0f);
        g.setColour (juce::Colour (0xff8d96a5));
        g.drawText (u ("Уровень микрофона"), 16, 94, 300, 18, juce::Justification::centredLeft);
    }

private:
    void timerCallback() override { repaint(); }
    MicProcessor& proc;
};

juce::AudioProcessorEditor* MicProcessor::createEditor() { return new MicEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MicProcessor(); }
