#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

// Общий протокол «Voice Mic» (эффект на канале микшера с микрофоном) -> плагины-получатели
// (Voice Synth, Melody Helper). FL не подаёт звук в инструменты, поэтому Voice Mic пишет в общий
// файл в памяти (temp\VoiceSynthLink.bin). Получатель: owner=свой id, count=0, armed=1 -> ждёт ->
// armed=0 -> читает data[0..count) с частотой sampleRate. Файл одинаковый во всех репозиториях.
// startPpq/bpm/playing — позиция транспорта FL в момент первого записанного сэмпла (для выравнивания по тактам).
namespace vlink
{
constexpr juce::uint32 kMagic = 0x56534c32; // "VSL2"
constexpr juce::int64 kCapacity = 2000000;  // ~41 с при 48 кГц
constexpr size_t kHeaderBytes = 4096;

struct Header
{
    juce::uint32 magic;
    juce::uint32 version;
    std::atomic<juce::int32> armed;     // 1 = идёт запись (ставит синтезатор)
    std::atomic<juce::int32> owner;     // кто записывает: 1 Voice Synth, 2 Melody Helper
    std::atomic<juce::int64> count;     // записано сэмплов
    std::atomic<juce::int64> heartbeat; // растёт, пока микрофонный плагин работает
    std::atomic<float> level;           // пиковый уровень входа 0..1
    std::atomic<float> pad1;
    std::atomic<double> sampleRate;
    std::atomic<double> startPpq;       // позиция в долях на старте записи (-1 = неизвестно)
    std::atomic<double> bpm;            // темп на старте записи (0 = неизвестно)
    std::atomic<juce::int32> playing;   // транспорт FL играл на старте записи
};
enum Owner { VoiceSynth = 1, MelodyHelper = 2 };
static_assert (sizeof (Header) <= kHeaderBytes, "header too big");

class Link
{
public:
    bool open()
    {
        if (header != nullptr) return true;
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("VoiceSynthLink.bin");
        const juce::int64 total = (juce::int64) kHeaderBytes + kCapacity * (juce::int64) sizeof (float);
        if (f.getSize() != total)
        {
            f.deleteFile();
            juce::FileOutputStream os (f);
            if (! os.openedOk()) return false;
            juce::HeapBlock<char> zeros (65536, true);
            for (juce::int64 left = total; left > 0; left -= 65536)
                os.write (zeros, (size_t) juce::jmin<juce::int64> (65536, left));
        }
        mm = std::make_unique<juce::MemoryMappedFile> (f, juce::MemoryMappedFile::readWrite, false);
        if (mm->getData() == nullptr || (juce::int64) mm->getSize() < total) { mm.reset(); return false; }
        auto* base = static_cast<char*> (mm->getData());
        header = reinterpret_cast<Header*> (base);
        data = reinterpret_cast<float*> (base + kHeaderBytes);
        if (header->magic != kMagic)
        {
            header->armed.store (0);
            header->count.store (0);
            header->level.store (0.0f);
            header->sampleRate.store (44100.0);
            header->owner.store (0);
            header->startPpq.store (-1.0);
            header->bpm.store (0.0);
            header->playing.store (0);
            header->version = 2;
            header->magic = kMagic;
        }
        return true;
    }
    // сколько сэмплов можно брать из буфера: файл общий, число в нём может оказаться любым
    juce::int64 available() const
    {
        return header != nullptr ? juce::jlimit<juce::int64> (0, kCapacity, header->count.load()) : 0;
    }
    double rate() const
    {
        const double r = header != nullptr ? header->sampleRate.load() : 0.0;
        return r >= 8000.0 && r <= 768000.0 ? r : 44100.0;
    }
    Header* header = nullptr;
    float* data = nullptr;

private:
    std::unique_ptr<juce::MemoryMappedFile> mm;
};
}
