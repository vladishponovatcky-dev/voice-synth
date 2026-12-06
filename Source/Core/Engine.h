#pragma once
#include "Types.h"
#include <cstdint>
#include <memory>
#include <vector>

namespace vs
{
// Характер звука по выбранному типу
struct Style
{
    int unison = 1;
    float detune = 0.0f;   // центы между крайними голосами
    float sub = 0.0f;      // подмес синуса
    float lp = 0.0f;       // срез ФНЧ, Гц (0 = выкл)
    float noiseMul = 1.0f;
    bool poly = true;      // полифония по умолчанию
    float glide = 0.0f;    // сек, в моно-режиме
    float vib = 1.0f;      // множитель вибрато из голоса
    float frameSec = -1.0f;// своя длительность прохода тембра (-1 = как в голосе)
};
Style styleFor (int type);

// Таблица волн: кадры × уровни (антиалиасинг по октавам)
struct Wavetable
{
    static constexpr int N = 2048, L = 7; // уровни: 64,32,16,8,4,2,1 гармоник
    int frames = 0;
    std::vector<float> data;
    void build (const ToneProfile& tp);
    const float* table (int f, int l) const { return data.data() + ((size_t) f * L + (size_t) l) * (N + 1); }
};

// Готовый к игре звук (неизменяемый после build)
struct Sound
{
    Profile profile;
    Style style;
    Wavetable wt;
    float attack = 0.01f, decay = 0.2f, sustain = 0.8f, release = 0.2f, noise = 0.0f;
    static std::shared_ptr<Sound> build (const Profile& p);
};

// Офлайн-рендер нот готовым звуком (прослушивание и экспорт WAV)
struct Rendered { std::vector<float> l, r; double rate = 44100.0; };
Rendered renderNotes (std::shared_ptr<const Sound> s, const std::vector<NoteEv>& notes, double sr, float tail = 1.5f);
std::vector<unsigned char> wavBytes (const Rendered& r); // 24 бит стерео

class Engine
{
public:
    void prepare (double sampleRate);
    void setSound (std::shared_ptr<const Sound> s); // вызывать из аудиопотока
    void setPoly (bool on);
    void noteOn (int note, float velocity);
    void noteOff (int note);
    void allNotesOff (bool hard);
    void pitchBend (float semitones) { bend = semitones; }
    void sustainPedal (bool down);
    void render (float* left, float* right, int n); // прибавляет к буферам
    int activeVoices() const;

private:
    struct Svf
    {
        float ic1 = 0.0f, ic2 = 0.0f;
        // mode: 0 lp, 1 bp, 2 hp
        float process (float x, float g, float k, int mode)
        {
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            return mode == 0 ? v2 : (mode == 1 ? v1 : x - k * v1 - v2);
        }
    };
    struct Env
    {
        int stage = 0; // 0 off, 1 A, 2 D, 3 S, 4 R
        float v = 0.0f, aInc = 1.0f, dCoef = 0.0f, rCoef = 0.0f, sus = 1.0f;
        float next();
    };
    struct Voice
    {
        bool active = false;
        int note = -1;
        bool held = false, pedalHeld = false;
        float vel = 1.0f;
        double freq = 440.0, target = 440.0;
        double ph[8] {}, subPh = 0.0, lfoPh = 0.0;
        double t = 0.0;
        uint64_t age = 0;
        Env env;
        Svf nf, lpL, lpR, nf2;
        int drum = -1;          // для драмов: 0 бочка/том, 1 малый, 2 хэт, 3 открытый хэт
        float drumScale = 1.0f; // высота тома
        float kill = 1.0f, killStep = 0.0f;
        int uni = 1;
        float dr[8] {}, pl[8] {}, pr[8] {};
        float ng = 0.1f, nk = 1.4f, lg = 0.5f, gc = 0.0f, gain = 0.3f;
    };

    void startTone (Voice& v, int note, float vel, bool retrig);
    void startDrum (Voice& v, int note, float vel);
    float noise();
    void renderTone (Voice& v, float& l, float& r);
    void renderDrum (Voice& v, float& l, float& r);
    Voice* findVoice (int note);

    std::shared_ptr<const Sound> snd;
    double sr = 44100.0;
    std::vector<Voice> voices = std::vector<Voice> (16);
    std::vector<int> stack; // моно: зажатые ноты
    bool poly = true, pedal = false;
    float bend = 0.0f;
    uint64_t counter = 0;
    uint32_t rng = 0x12345678u;
};
}
