#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <functional>

// Загрузка чужих синтов (VST3) внутрь Voice Synth (код из Melody Helper): список установленных + слот с одним синтом.

// Общий список установленных синтов (один на все копии плагина), сохраняется в файл.
class SynthLibrary : private juce::Timer, public juce::DeletedAtShutdown
{
public:
    static SynthLibrary& get();
    juce::AudioPluginFormatManager& formats() { return fm; }
    juce::Array<juce::PluginDescription> instruments() const;   // только синты, без наших плагинов
    bool isScanning() const { return scanner != nullptr; }
    float progress() const { return scanProgress; }
    juce::String currentFile() const { return scanningName; }
    void startScan (std::function<void()> onDone);
    juce::KnownPluginList& known() { return list; }
    // Проект мог прислать кто угодно, а синт — это программа: какой файл в проекте записан, тот и запустится.
    // Поэтому разрешаем только синты, найденные на этом компьютере, и системную папку VST3.
    bool findInstalled (const juce::PluginDescription& wanted, juce::PluginDescription& found) const;

    ~SynthLibrary() override;
private:
    SynthLibrary();
    static SynthLibrary* instance;
    juce::AudioPluginFormatManager fm;
    juce::KnownPluginList list;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
    std::vector<std::function<void()>> doneCallbacks;
    float scanProgress = 0.0f;
    juce::String scanningName;
    juce::File listFile() const;
    juce::File pedalFile() const;
    void save();
    void timerCallback() override;
};

// Один слот: синт для мелодии или для аккордов
class SynthSlot
{
public:
    ~SynthSlot();
    void prepare (double sampleRate, int blockSize);
    bool isActive() const { return active.load(); }
    // аудиопоток: midi → синт, звук прибавляется к out
    void process (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, int numSamples, juce::AudioPlayHead* head);

    // поток сообщений
    void load (const juce::PluginDescription& d, std::function<void (const juce::String& error)> done);
    void unload();
    juce::String getName() const { return name; }
    juce::AudioPluginInstance* getInstance() { return inst.get(); }
    std::unique_ptr<juce::XmlElement> saveState (const juce::String& tag);
    void restoreState (const juce::XmlElement& e);
    juce::PluginDescription getDescription() const { return desc; }
    void setState (const juce::MemoryBlock& mb);
    void getState (juce::MemoryBlock& mb); // поток сообщений: заменить патч (результат подбора)
    std::function<void()> onChanged;   // загружен/выгружен другой синт (окно обновит список)
    std::function<void()> beforeUnload; // закрыть окно синта до его удаления

private:
    juce::CriticalSection lock;
    std::unique_ptr<juce::AudioPluginInstance> inst;
    juce::AudioBuffer<float> tmp;
    juce::MidiBuffer midiCopy;
    std::atomic<bool> active { false };
    double sr = 44100.0; int bs = 512;
    juce::String name;
    std::unique_ptr<juce::XmlElement> waiting;   // синт из проекта, который не удалось загрузить: его настройки не теряем
    juce::PluginDescription desc;      // как синт был найден (для сохранения в проекте)
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    void install (std::unique_ptr<juce::AudioPluginInstance> p, const juce::MemoryBlock* state, const juce::PluginDescription* d = nullptr);
};

// Окно синта поверх Voice Synth
class SynthWindow : public juce::DocumentWindow
{
public:
    SynthWindow (juce::AudioPluginInstance& p, std::function<void()> onClose);
    void closeButtonPressed() override { if (closeFn) closeFn(); }
private:
    std::function<void()> closeFn;
};
