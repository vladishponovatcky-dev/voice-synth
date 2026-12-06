#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Core/Analyzer.h"
#include "Core/Engine.h"
#include "Link.h"
#include "SynthHost.h"
#include "SoundMatch.h"

// Всё, что нужно аудиопотоку после анализа: звук + готовое прослушивание + оригинал
struct Bundle
{
    std::shared_ptr<const vs::Sound> sound;
    vs::Rendered phrase;
    std::vector<float> orig;
    double origRate = 44100.0;
};

class VoiceSynthProcessor : public juce::AudioProcessor, public juce::ChangeBroadcaster
{
public:
    VoiceSynthProcessor();
    ~VoiceSynthProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- для окна (вызывать из UI-потока) ----
    void loadFile (const juce::File& f);
    void setSoundType (int t);
    int getSoundType() const { return soundType.load(); }
    std::shared_ptr<const vs::Sound> getSound() const;
    juce::String getStatus() const;
    juce::String getSourceName() const;
    bool isBusy() const { return busy.load() > 0; }

    // ---- запись с микрофона через «Voice Mic» ----
    void startRecording();
    void stopRecording();
    void clearRecording();
    bool isRecording() const;
    bool micConnected();        // вызывать из UI-таймера
    float micLevel() const;
    double recordedSeconds() const;

    // ---- прослушивание и экспорт ----
    enum { PreviewStop = 0, PreviewPhrase = 1, PreviewOriginal = 2 };
    void preview (int mode) { previewReq.store (mode); }
    int previewMode() const { return previewNow.load(); }
    // what: 0 фраза/бит, 1 нота C5, 2 бочка, 3 малый, 4 хэт. Возвращает файл WAV (или пустой File).
    juce::File exportWav (int what);
    static juce::File exportFolder();

    // ---- внешний синт и подбор под голос ----
    SynthSlot slot;
    SoundMatch match;
    bool startMatch (bool learnOnly, juce::String& error);

    juce::AudioParameterFloat* volume = nullptr;
    juce::AudioParameterBool* poly = nullptr;
    juce::MidiKeyboardState keyboardState;
    bool darkTheme = false;

private:
    void startAnalysis();
    void publish (std::shared_ptr<const Bundle> b, const juce::String& status);
    void setStatus (const juce::String& s);

    juce::ThreadPool pool { 1 };
    std::atomic<int> busy { 0 };
    std::atomic<int> soundType { vs::Lead };
    std::atomic<int> generation { 0 };

    mutable juce::CriticalSection dataLock; // исходник, статус, звук для окна
    std::vector<float> source;
    double sourceRate = 44100.0;
    juce::String sourceName, status;
    std::shared_ptr<const vs::Sound> uiSound;
    std::shared_ptr<const Bundle> uiBundle;

    juce::SpinLock swapLock; // передача звука в аудиопоток без аллокаций
    std::shared_ptr<const Bundle> pending, audioBundle;
    std::atomic<int> previewReq { -1 }, previewNow { 0 };
    double previewPos = 0.0;
    bool previewStopPending = false;
    juce::MidiBuffer extMidi;
    std::atomic<double> hostRate { 44100.0 };
    bool hasPending = false;

    vlink::Link link;
    juce::int64 lastBeat = -1;
    juce::uint32 lastBeatChange = 0;

    vs::Engine engine;
    juce::AudioBuffer<float> work;
    float gainSmooth = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceSynthProcessor)
};
