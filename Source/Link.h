#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

// Связь «Voice Synth Mic» (эффект на канале микшера с микрофоном) -> «Voice Synth» (инструмент).
// FL не подаёт звук в инструменты, поэтому микрофон пишет в общий файл в памяти (temp\VoiceSynthLink.bin),
// а синтезатор управляет записью и забирает её.
namespace vlink
{
constexpr juce::uint32 kMagic = 0x56534c31; // "VSL1"
constexpr juce::int64 kCapacity = 2000000;  // ~41 с при 48 кГц
constexpr size_t kHeaderBytes = 4096;

struct Header
{
    juce::uint32 magic;
    juce::uint32 version;
    std::atomic<juce::int32> armed;     // 1 = идёт запись (ставит синтезатор)
    std::atomic<juce::int32> pad0;
    std::atomic<juce::int64> count;     // записано сэмплов
    std::atomic<juce::int64> heartbeat; // растёт, пока микрофонный плагин работает
    std::atomic<float> level;           // пиковый уровень входа 0..1
    std::atomic<float> pad1;
    std::atomic<double> sampleRate;
};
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
            header->version = 1;
            header->magic = kMagic;
        }
        return true;
    }
    Header* header = nullptr;
    float* data = nullptr;

private:
    std::unique_ptr<juce::MemoryMappedFile> mm;
};
}
