#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Core/Engine.h"
#include "Core/Match.h"
#include "SynthHost.h"

// Подбор ручек загруженного синта (Serum 2, Pigments, ...) под звук из голоса.
// Работает в потоке сообщений по кусочкам (таймер), на отдельной копии синта, живой синт не трогает до конца.
class SoundMatch : private juce::Timer
{
public:
    ~SoundMatch() override;

    // learnOnly: «Изучить синт» — только наполнить базу отпечатков случайными настройками
    bool start (bool learnOnly, SynthSlot& slot, std::shared_ptr<const vs::Sound> target, juce::String& error);
    void cancel();
    bool isRunning() const { return worker != nullptr; }
    float progress() const { return matcher.progress(); }
    float bestSimilarity() const { return bestSim; }
    float startSimilarity() const { return startSim; }
    bool canUndo() const { return undoState.getSize() > 0; }
    void undo (SynthSlot& slot);
    juce::String status() const { return statusText; }
    std::function<void()> onUpdate;

    // офлайн-рендер нот через копию синта (для подбора и экспорта WAV), нормирован к 0.89
    static vs::Rendered renderNotes (juce::AudioPluginInstance& inst, const std::vector<vs::NoteEv>& notes, double sr, float tail);
    static std::unique_ptr<juce::AudioPluginInstance> makeCopy (SynthSlot& slot, double sr, juce::String& error);
    static juce::Array<int> pickParams (juce::AudioPluginInstance& inst);

private:
    void timerCallback() override;
    void finish();
    juce::File dbFile() const;
    void loadDb();
    void saveDb();

    std::unique_ptr<juce::AudioPluginInstance> worker;
    SynthSlot* slot = nullptr;
    vs::Matcher matcher;
    std::vector<float> targetFp;
    juce::Array<int> params;
    juce::StringArray paramNames;
    int note = 60;
    float hold = 1.0f;
    bool learn = false;
    float bestSim = 0.0f, startSim = 0.0f;
    juce::String statusText, pluginName;
    juce::MemoryBlock undoState;
    std::vector<std::vector<float>> dbP, dbF; // база: ручки и отпечатки
};
