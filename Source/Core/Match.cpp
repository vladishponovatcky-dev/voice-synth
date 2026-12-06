#include "Match.h"
#include "Fft.h"
#include <algorithm>
#include <cmath>

namespace vs
{
namespace
{
constexpr int kEnv = 64, kSlices = 6, kBands = 28;
}

std::vector<float> fingerprint (const std::vector<float>& x, double sr, float holdSec)
{
    std::vector<float> fp ((size_t) (kEnv + kSlices * kBands + kSlices), 0.0f);
    const int n = (int) x.size();
    if (n < 64 || sr <= 0.0) return fp;
    const float total = holdSec + 0.5f;

    // огибающая громкости (дБ от максимума, 0..1)
    std::vector<float> env (kEnv, 0.0f);
    const int win = std::max (16, (int) (sr * 0.01));
    float mx = 1e-12f;
    for (int k = 0; k < kEnv; ++k)
    {
        const int c = (int) ((double) k / (kEnv - 1) * total * sr);
        double s = 0.0;
        int cnt = 0;
        for (int i = std::max (0, c - win); i < std::min (n, c + win); ++i) { s += (double) x[(size_t) i] * x[(size_t) i]; ++cnt; }
        env[(size_t) k] = cnt > 0 ? (float) std::sqrt (s / cnt) : 0.0f;
        mx = std::max (mx, env[(size_t) k]);
    }
    for (int k = 0; k < kEnv; ++k)
        fp[(size_t) k] = mx > 1e-6f ? std::max (0.0f, 1.0f + 20.0f * std::log10 (std::max (env[(size_t) k] / mx, 1e-6f)) / 60.0f) : 0.0f;

    // спектр по времени в 28 логарифмических полосах
    const int N = nextPow2 ((int) (sr * 0.093));
    std::vector<float> spec;
    const float binHz = (float) sr / (float) N;
    for (int sl = 0; sl < kSlices; ++sl)
    {
        const float t = holdSec * ((float) sl + 0.5f) / (float) kSlices;
        const int start = std::clamp ((int) (t * sr) - N / 2, 0, std::max (0, n - N));
        const int len = std::min (N, n - start);
        float* out = &fp[(size_t) (kEnv + sl * kBands)];
        if (len < N / 4) continue;
        powerSpectrum (&x[(size_t) start], len, N, spec);
        std::vector<double> band (kBands, 1e-20);
        double sumLog = 0.0, sumLin = 0.0;
        int nb = 0;
        for (size_t b = 1; b < spec.size(); ++b)
        {
            const float hz = (float) b * binHz;
            if (hz < 40.0f || hz > 16000.0f) continue;
            const int k = std::clamp ((int) (std::log (hz / 40.0f) / std::log (16000.0f / 40.0f) * kBands), 0, kBands - 1);
            band[(size_t) k] += spec[b];
            sumLog += std::log (spec[b] + 1e-20);
            sumLin += spec[b];
            ++nb;
        }
        double bmax = 1e-20;
        for (auto v : band) bmax = std::max (bmax, v);
        for (int k = 0; k < kBands; ++k)
            out[k] = bmax > 1e-16 ? std::max (0.0f, 1.0f + (float) (10.0 * std::log10 (band[(size_t) k] / bmax)) / 60.0f) : 0.0f;
        // шумность (спектральная плоскость 0..1)
        if (nb > 0 && sumLin > 1e-20)
            fp[(size_t) (kEnv + kSlices * kBands + sl)] = (float) std::clamp (std::exp (sumLog / nb) / (sumLin / nb), 0.0, 1.0);
    }
    return fp;
}

float fpDistance (const std::vector<float>& a, const std::vector<float>& b)
{
    if (a.size() != b.size() || a.empty()) return 1e9f;
    double e = 0.0, s = 0.0, f = 0.0;
    for (int k = 0; k < kEnv; ++k) e += std::abs (a[(size_t) k] - b[(size_t) k]);
    for (int k = kEnv; k < kEnv + kSlices * kBands; ++k) s += std::abs (a[(size_t) k] - b[(size_t) k]);
    for (int k = kEnv + kSlices * kBands; k < (int) a.size(); ++k) f += std::abs (std::sqrt (a[(size_t) k]) - std::sqrt (b[(size_t) k]));
    return (float) (1.0 * e / kEnv + 2.0 * s / (kSlices * kBands) + 1.0 * f / kSlices) / 4.0f;
}

void Matcher::start (const std::vector<float>& init, int b, uint32_t seed, const std::vector<std::vector<float>>& seeds, float globalShare)
{
    bestP = cur = init;
    bestD = 1e9f;
    budget = std::max (1, b);
    done = issued = 0;
    global = globalShare;
    seedList.clear();
    for (auto& s : seeds) if (s.size() == init.size()) seedList.push_back (s);
    rng.seed (seed);
}

bool Matcher::next (std::vector<float>& c)
{
    if (issued >= budget) return false;
    const int k = issued++;
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    const size_t P = bestP.size();
    if (k == 0) c = bestP; // исходный патч
    else if (k <= (int) seedList.size()) c = seedList[(size_t) k - 1];
    else if ((float) k < global * (float) budget)
    {
        c = bestP; // обзор: каждая ручка с вероятностью 1/2 — случайная
        for (size_t i = 0; i < P; ++i) if (u (rng) < 0.5f) c[i] = u (rng);
    }
    else
    {
        // доводка: 1–3 ручки, шаг уменьшается к концу
        const float frac = (float) k / (float) budget;
        const float sigma = 0.2f * (1.0f - frac) + 0.02f;
        std::normal_distribution<float> nd (0.0f, sigma);
        c = bestP;
        const int m = 1 + (int) (u (rng) * 3.0f);
        for (int j = 0; j < m && P > 0; ++j)
        {
            const size_t i = std::min (P - 1, (size_t) (u (rng) * (float) P));
            c[i] = std::clamp (c[i] + nd (rng), 0.0f, 1.0f);
        }
    }
    cur = c;
    return true;
}

void Matcher::report (float d)
{
    ++done;
    if (d < bestD) { bestD = d; bestP = cur; }
}
}
