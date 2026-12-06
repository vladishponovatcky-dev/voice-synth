// Тесты ядра без JUCE: g++ -O2 -std=c++17 -I Source Tests/test_core.cpp Source/Core/*.cpp
#include "Core/Analyzer.h"
#include "Core/Engine.h"
#include "Core/Match.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>

using namespace vs;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf ("FAIL: " __VA_ARGS__); std::printf ("\n"); } else { std::printf ("ok: " __VA_ARGS__); std::printf ("\n"); } } while (0)

static const double SR = 44100.0;
static const double PI2 = 6.283185307179586;

static std::vector<float> voice (float hz, float sec, float vibCents, float att)
{
    std::mt19937 g (1);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    std::vector<float> x ((size_t) (sec * SR));
    double ph = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = i / SR;
        const double f = hz * std::pow (2.0, vibCents * std::sin (PI2 * 5.5 * t) / 1200.0);
        ph += f / SR;
        double s = 0.0;
        for (int k = 1; k <= 30; ++k)
        {
            const double fk = f * k;
            const double formant = std::exp (-std::pow ((fk - 700.0) / 400.0, 2.0)) + 0.5 * std::exp (-std::pow ((fk - 1200.0) / 300.0, 2.0));
            s += (1.0 / k + formant) * std::sin (PI2 * ph * k);
        }
        double env = std::min (1.0, t / att);
        if (t > sec - 0.2) env *= std::max (0.0, (sec - t) / 0.2);
        x[i] = (float) (0.2 * s * env + 0.01 * nd (g) * env);
    }
    return x;
}

static void stats (const std::vector<float>& l, float& rms, float& peak, bool& finite)
{
    double s = 0.0;
    peak = 0.0f;
    finite = true;
    for (auto v : l) { if (! std::isfinite (v)) finite = false; s += v * v; peak = std::max (peak, std::abs (v)); }
    rms = (float) std::sqrt (s / std::max<size_t> (1, l.size()));
}

static std::vector<float> play (const std::shared_ptr<Sound>& snd, std::vector<int> notes, float sec, bool poly, int* maxActive = nullptr)
{
    Engine e;
    e.prepare (SR);
    e.setSound (snd);
    e.setPoly (poly);
    for (int n : notes) e.noteOn (n, 0.8f);
    std::vector<float> l ((size_t) (sec * SR)), r (l.size());
    const int blk = 256;
    int mx = 0;
    for (size_t i = 0; i < l.size(); i += blk)
    {
        const int n = (int) std::min<size_t> (blk, l.size() - i);
        if (i >= l.size() * 3 / 4 && i < l.size() * 3 / 4 + blk) for (int nn : notes) e.noteOff (nn);
        e.render (&l[i], &r[i], n);
        mx = std::max (mx, e.activeVoices());
    }
    if (maxActive) *maxActive = mx;
    return l;
}

int main()
{
    // 1. Лид из голоса 220 Гц с вибрато
    {
        auto x = voice (220.0f, 1.6f, 25.0f, 0.05f);
        auto t0 = std::chrono::steady_clock::now();
        auto p = analyse (x, SR, Lead);
        auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("summary: %s  (%.0f ms)\n", p.summary.c_str(), ms);
        CHECK (p.valid, "valid");
        CHECK (std::abs (p.tone.f0 - 220.0f) < 4.0f, "f0 %.1f", p.tone.f0);
        CHECK (p.tone.voiced > 0.8f, "voiced %.2f", p.tone.voiced);
        CHECK (p.tone.vibCents > 8.0f && std::abs (p.tone.vibRate - 5.5f) < 1.5f, "vibrato %.1f c @ %.1f Hz", p.tone.vibCents, p.tone.vibRate);
        CHECK (p.tone.attack > 0.02f && p.tone.attack < 0.12f, "attack %.3f", p.tone.attack);
        CHECK (p.tone.noise < 0.4f, "noise %.2f", p.tone.noise);
        // форманта ~700 Гц => 3-я гармоника сильнее 6-й
        const auto& fr = p.tone.frames[8];
        CHECK (fr[2] > fr[5], "harm3 %.3f > harm6 %.3f", fr[2], fr[5]);

        auto snd = Sound::build (p);
        auto out = play (snd, { 57 }, 1.0f, false);
        float rms, peak; bool fin;
        stats (out, rms, peak, fin);
        CHECK (fin && rms > 0.02f && peak < 1.5f, "render rms %.3f peak %.3f", rms, peak);
        auto y = yin (&out[(size_t) (0.4 * SR)], 4096, SR, 60.0f, 1000.0f);
        CHECK (std::abs (y.hz - 220.0f) < 8.0f, "output pitch %.1f", y.hz);
        auto out2 = play (snd, { 69 }, 1.0f, false);
        y = yin (&out2[(size_t) (0.4 * SR)], 4096, SR, 60.0f, 1000.0f);
        CHECK (std::abs (y.hz - 440.0f) < 15.0f, "A4 pitch %.1f", y.hz);
        int act = 0;
        play (snd, { 57, 60, 64 }, 0.5f, false, &act);
        CHECK (act == 1, "mono voices %d", act);
        play (snd, { 57, 60, 64 }, 0.5f, true, &act);
        CHECK (act == 3, "poly voices %d", act);
    }
    // 2. Все тональные типы — без NaN и не тихо, высокая нота без перегруза
    {
        auto x = voice (110.0f, 1.2f, 0.0f, 0.01f);
        for (int t : { Bass, Keys, Lead, Pad, Pluck, Raw })
        {
            auto snd = Sound::build (analyse (x, SR, t));
            auto out = play (snd, { 36, 48, 96 }, 1.0f, true);
            float rms, peak; bool fin;
            stats (out, rms, peak, fin);
            CHECK (fin && rms > 0.01f && peak < 2.0f, "%s rms %.3f peak %.3f f0 %.1f", typeName (t), rms, peak, snd->profile.tone.f0);
        }
    }
    // 3. Драмы: бочка, хэт, малый, бочка
    {
        std::mt19937 g (2);
        std::normal_distribution<float> nd (0.0f, 1.0f);
        std::vector<float> x ((size_t) (2.2 * SR), 0.0f);
        auto kick = [&] (double at)
        {
            double ph = 0.0;
            for (int i = 0; i < (int) (0.4 * SR); ++i)
            {
                const double t = i / SR, f = 50 + 100 * std::exp (-t / 0.04);
                ph += f / SR;
                x[(size_t) (at * SR) + i] += (float) (0.8 * std::sin (PI2 * ph) * std::exp (-t / 0.12));
            }
        };
        auto hat = [&] (double at)
        {
            float prev = 0.0f;
            for (int i = 0; i < (int) (0.15 * SR); ++i)
            {
                const float w = nd (g);
                x[(size_t) (at * SR) + i] += (float) (0.4 * (w - prev) * std::exp (-(i / SR) / 0.03));
                prev = w;
            }
        };
        auto snare = [&] (double at)
        {
            float lp = 0.0f;
            for (int i = 0; i < (int) (0.3 * SR); ++i)
            {
                const double t = i / SR;
                const float w = nd (g);
                lp += 0.3f * (w - lp);
                x[(size_t) (at * SR) + i] += (float) (0.5 * lp * std::exp (-t / 0.08) + 0.3 * std::sin (PI2 * 200 * t) * std::exp (-t / 0.05));
            }
        };
        kick (0.05); hat (0.55); snare (1.05); kick (1.55);
        auto p = analyse (x, SR, Drums);
        std::printf ("summary: %s\n", p.summary.c_str());
        std::string cls;
        for (auto& h : p.drums.hits) cls += std::to_string (h.cls);
        CHECK (cls == "0210", "drum classes %s", cls.c_str());
        auto snd = Sound::build (p);
        for (int n : { 36, 38, 42, 46, 41 })
        {
            auto out = play (snd, { n }, 0.6f, true);
            float rms, peak; bool fin;
            stats (out, rms, peak, fin);
            CHECK (fin && rms > 0.005f && peak < 1.5f, "drum note %d rms %.3f peak %.3f", n, rms, peak);
        }
    }
    // 5. Мелодия из голоса: A3 C4 E4 по 0.4 с с паузами -> 3 ноты, рендер и WAV
    {
        std::vector<float> x;
        for (float hz : { 220.0f, 261.63f, 329.63f })
        {
            auto v = voice (hz, 0.4f, 0.0f, 0.02f);
            x.insert (x.end(), v.begin(), v.end());
            x.insert (x.end(), (size_t) (0.15 * SR), 0.0f);
        }
        auto p = analyse (x, SR, Keys);
        std::string notes;
        for (auto& n : p.phrase) notes += std::to_string (n.note) + " ";
        CHECK (p.phrase.size() == 3 && p.phrase[0].note == 57 && p.phrase[1].note == 60 && p.phrase[2].note == 64, "phrase notes %s", notes.c_str());
        if (! p.phrase.empty()) CHECK (std::abs (p.phrase[1].start - 0.55f) < 0.06f && std::abs (p.phrase[1].len - 0.4f) < 0.12f, "note2 at %.2f len %.2f", p.phrase[1].start, p.phrase[1].len);
        CHECK (p.tone.attack < 0.1f, "multi-note attack %.3f", p.tone.attack);
        auto snd = Sound::build (p);
        auto r = renderNotes (snd, p.phrase, 48000.0);
        float rms, peak; bool fin;
        stats (r.l, rms, peak, fin);
        CHECK (fin && r.l.size() > 48000 && peak > 0.85f && peak < 0.9f, "phrase render %.2f s peak %.2f", r.l.size() / 48000.0, peak);
        auto w = wavBytes (r);
        CHECK (w.size() == 44 + r.l.size() * 6 && w[0] == 'R' && w[8] == 'W', "wav bytes %zu", w.size());
        auto one = renderNotes (snd, { { 0.0f, 1.5f, 60, 0.9f } }, 44100.0);
        CHECK (one.l.size() > 44100, "one-shot %.2f s", one.l.size() / 44100.0);
    }
    // 6. Драмы -> фраза из ударов
    {
        auto x = voice (220.0f, 0.3f, 0.0f, 0.005f);
        auto p = analyse (x, SR, Drums);
        CHECK (! p.phrase.empty(), "drum phrase %zu", p.phrase.size());
    }
    // 7. Подбор ручек: «чужой синт» (пила + ФНЧ + атака/затухание + шум), ищем заданные значения
    {
        auto fake = [] (const std::vector<float>& p, float hold)
        {
            const double cutoff = 100.0 * std::pow (100.0, p[0]);
            const double att = 0.002 + p[1] * 0.8, rel = 0.02 + p[2] * 1.0;
            const float nz = p[3];
            std::mt19937 g (5);
            std::uniform_real_distribution<float> ud (-1.0f, 1.0f);
            std::vector<float> x ((size_t) ((hold + 0.6) * SR));
            double ph = 0.0, ic1 = 0.0, ic2 = 0.0, env = 0.0;
            const double gg = std::tan (3.14159 * std::min (cutoff, SR * 0.45) / SR), k = 1.0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = i / SR;
                ph += 220.0 / SR; ph -= std::floor (ph);
                const double in = (2.0 * ph - 1.0) * (1.0 - nz) + nz * ud (g);
                const double a1 = 1.0 / (1.0 + gg * (gg + k)), a2 = gg * a1, a3 = gg * a2;
                const double v3 = in - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
                if (t < hold) env = std::min (1.0, t / att); else env *= std::exp (-4.6 / (rel * SR));
                x[i] = (float) (0.5 * v2 * env);
            }
            return x;
        };
        const float hold = 1.0f;
        const std::vector<float> target = { 0.65f, 0.3f, 0.25f, 0.1f, 0.5f };
        const auto tfp = fingerprint (fake (target, hold), SR, hold);
        std::vector<float> init = { 0.2f, 0.8f, 0.8f, 0.7f, 0.1f };
        const float d0 = fpDistance (tfp, fingerprint (fake (init, hold), SR, hold));
        Matcher m;
        m.start (init, 300, 7, {});
        std::vector<float> c;
        auto t0 = std::chrono::steady_clock::now();
        while (m.next (c)) m.report (fpDistance (tfp, fingerprint (fake (c, hold), SR, hold)));
        auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        const auto& b = m.best();
        std::printf ("match: d0 %.3f -> %.3f (sim %.0f%% -> %.0f%%), params %.2f %.2f %.2f %.2f, %.0f ms\n", d0, m.bestDist(),
                     similarity (d0), similarity (m.bestDist()), b[0], b[1], b[2], b[3], ms);
        CHECK (m.bestDist() < d0 * 0.25f, "match improves %.3f -> %.3f", d0, m.bestDist());
        CHECK (std::abs (b[0] - 0.65f) < 0.12f && std::abs (b[1] - 0.3f) < 0.15f && std::abs (b[3] - 0.1f) < 0.15f, "match params");
        CHECK (fpDistance (tfp, tfp) < 1e-6f, "self distance 0");
    }
    // 4. Тишина и короткий файл
    {
        CHECK (! analyse (std::vector<float> (44100, 0.0f), SR, Lead).valid, "silence rejected");
        CHECK (! analyse (std::vector<float> (100, 0.1f), SR, Lead).valid, "short rejected");
    }
    std::printf (fails ? "\n%d FAILED\n" : "\nALL OK\n", fails);
    return fails ? 1 : 0;
}
