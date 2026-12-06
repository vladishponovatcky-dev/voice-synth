#pragma once
// Ядро Voice Synth: чистый C++17, без JUCE (тестируется отдельно).
#include <array>
#include <string>
#include <vector>

namespace vs
{
enum SoundType { Drums = 0, Bass, Keys, Lead, Pad, Pluck, Raw, NumTypes };

constexpr int kHarm = 64;    // гармоник в анализе
constexpr int kFrames = 16;  // кадров тембра во времени

// Тональный звук (всё, кроме драмов)
struct ToneProfile
{
    float f0 = 220.0f;      // основная высота голоса, Гц
    float voiced = 0.0f;    // доля звонких кадров 0..1
    float noise = 0.0f;     // доля шума 0..1
    float noiseHz = 3000.0f;
    float attack = 0.01f, decay = 0.2f, sustain = 0.8f, release = 0.2f; // сек / уровень
    float vibCents = 0.0f, vibRate = 5.0f;
    float framesSec = 1.0f; // за сколько секунд проходятся кадры тембра
    std::vector<std::array<float, kHarm>> frames; // амплитуды гармоник по кадрам
};

struct DrumParams
{
    int found = 0;              // сколько ударов этого типа нашлось
    float f1 = 160.0f, f2 = 50.0f, pitchDecay = 0.04f, decay = 0.4f;
    float tone = 1.0f, noise = 0.1f, noiseHz = 3000.0f, noiseQ = 0.7f, noiseDecay = 0.05f;
};

struct DrumHit { float time; int cls; }; // cls: 0 бочка, 1 малый, 2 хэт

struct DrumProfile
{
    DrumParams kick, snare, hat;
    std::vector<DrumHit> hits;
};

struct NoteEv { float start, len; int note; float vel; }; // ноты, напетые в записи

struct Profile
{
    bool valid = false;
    int type = Raw;
    double seconds = 0.0;
    ToneProfile tone;
    DrumProfile drums;
    std::vector<float> peaks; // огибающая для рисования, 0..1
    std::vector<NoteEv> phrase; // что было напето (для «Прослушать» и экспорта)
    std::string summary;      // UTF-8
};

const char* typeName (int t);
std::string noteName (float hz);
}
