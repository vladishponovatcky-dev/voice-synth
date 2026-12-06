#pragma once
// Подбор ручек чужого синта под голос: «отпечаток» звука + поиск (без JUCE, тестируется отдельно).
#include <cstdint>
#include <random>
#include <vector>

namespace vs
{
// Отпечаток одной ноты: огибающая громкости, спектр по времени, шумность.
// x — моно, нота нажата в 0 и отпущена в holdSec.
std::vector<float> fingerprint (const std::vector<float>& x, double sr, float holdSec);
float fpDistance (const std::vector<float>& a, const std::vector<float>& b);
inline float similarity (float dist) { return 100.0f / (1.0f + 6.0f * dist); } // для показа, %

// Поиск: сначала семена из базы, затем случайный обзор, затем доводка вокруг лучшего.
class Matcher
{
public:
    void start (const std::vector<float>& init, int budget, uint32_t seed,
                const std::vector<std::vector<float>>& seeds, float globalShare = 0.3f);
    bool next (std::vector<float>& candidate); // false — бюджет исчерпан
    void report (float dist);                  // результат последнего candidate
    const std::vector<float>& best() const { return bestP; }
    float bestDist() const { return bestD; }
    float progress() const { return budget > 0 ? (float) done / (float) budget : 1.0f; }
    int evaluations() const { return done; }

private:
    std::vector<float> bestP, cur;
    std::vector<std::vector<float>> seedList;
    float bestD = 1e9f;
    int budget = 0, done = 0, issued = 0;
    float global = 0.3f;
    std::mt19937 rng;
};
}
