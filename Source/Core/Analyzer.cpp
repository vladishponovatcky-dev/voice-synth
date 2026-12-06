#include "Analyzer.h"
#include "Fft.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace vs
{
const char* typeName (int t)
{
    static const char* names[] = { u8"Драмы", u8"Бас", u8"Клавиши", u8"Лид", u8"Пэд", u8"Плак", u8"Как спето" };
    return (t >= 0 && t < NumTypes) ? names[t] : "";
}

std::string noteName (float hz)
{
    if (hz <= 0.0f) return "-";
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int m = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0));
    return std::string (n[((m % 12) + 12) % 12]) + std::to_string (m / 12 - 1);
}

Pitch yin (const float* x, int n, double sr, float fmin, float fmax)
{
    const int tauMax = std::min ((int) (sr / fmin), n / 2);
    const int tauMin = std::max (2, (int) (sr / fmax));
    if (tauMax <= tauMin + 2) return {};
    const int W = n - tauMax;
    std::vector<float> d ((size_t) tauMax + 2, 0.0f), c ((size_t) tauMax + 2, 1.0f);
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        double s = 0.0;
        const float* a = x;
        const float* b = x + tau;
        for (int j = 0; j < W; ++j) { const float v = a[j] - b[j]; s += v * v; }
        d[(size_t) tau] = (float) s;
    }
    double run = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        run += d[(size_t) tau];
        c[(size_t) tau] = run > 1e-12 ? (float) (d[(size_t) tau] * tau / run) : 1.0f;
    }
    int best = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (c[(size_t) tau] < 0.15f)
        {
            while (tau + 1 <= tauMax && c[(size_t) tau + 1] < c[(size_t) tau]) ++tau;
            best = tau;
            break;
        }
    if (best < 0)
    {
        best = tauMin;
        for (int tau = tauMin; tau <= tauMax; ++tau)
            if (c[(size_t) tau] < c[(size_t) best]) best = tau;
    }
    float t = (float) best;
    if (best > 1 && best < tauMax)
    {
        const float a = c[(size_t) best - 1], b = c[(size_t) best], e = c[(size_t) best + 1];
        const float den = a - 2.0f * b + e;
        if (std::abs (den) > 1e-9f) t += std::clamp (0.5f * (a - e) / den, -1.0f, 1.0f);
    }
    return { (float) (sr / t), std::clamp (1.0f - c[(size_t) best], 0.0f, 1.0f) };
}

namespace
{
float median (std::vector<float> v)
{
    if (v.empty()) return 0.0f;
    std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
    return v[v.size() / 2];
}

struct PitchFrame { float t, hz, conf; bool active, voiced; float amp; };

std::string fmt (const char* f, double a)
{
    char b[64];
    std::snprintf (b, sizeof b, f, a);
    return b;
}

// ---------- тональный анализ ----------
void analyseTone (const std::vector<float>& x, double sr, const std::vector<float>& rms, int eh, float pk, Profile& p)
{
    const int n = (int) x.size();
    auto& tp = p.tone;

    // активная зона по огибающей
    int s = 0, e = (int) rms.size() - 1;
    while (s < e && rms[(size_t) s] < 0.03f * pk) ++s;
    while (e > s && rms[(size_t) e] < 0.03f * pk) --e;

    // трек высоты
    const int W = nextPow2 ((int) (sr * 0.0464));
    const int hop = W / 2;
    const float fmin = p.type == Bass ? 40.0f : 65.0f;
    const float fmax = p.type == Bass ? 700.0f : 1400.0f;
    std::vector<PitchFrame> tr;
    std::vector<float> vhz;
    int activeCnt = 0;
    for (int st = 0; st + W <= n; st += hop)
    {
        PitchFrame f { (float) ((st + W / 2) / sr), 0.0f, 0.0f, false, false, 0.0f };
        double ss = 0.0;
        for (int j = 0; j < W; ++j) ss += x[(size_t) (st + j)] * x[(size_t) (st + j)];
        const float r = (float) std::sqrt (ss / W);
        f.amp = r;
        f.active = r > 0.06f * pk;
        if (f.active)
        {
            ++activeCnt;
            const auto y = yin (&x[(size_t) st], W, sr, fmin, fmax);
            f.hz = y.hz;
            f.conf = y.conf;
            f.voiced = y.conf > 0.75f && y.hz > 0.0f;
            if (f.voiced) vhz.push_back (f.hz);
        }
        tr.push_back (f);
    }
    float f0 = median (vhz);
    if (f0 <= 0.0f) f0 = 220.0f;
    // правка октавных ошибок
    vhz.clear();
    for (auto& f : tr)
        if (f.voiced)
        {
            while (f.hz > f0 * 1.8f) f.hz *= 0.5f;
            while (f.hz < f0 * 0.55f) f.hz *= 2.0f;
            vhz.push_back (f.hz);
        }
    if (! vhz.empty()) f0 = median (vhz);
    tp.f0 = f0;

    // напетая мелодия -> ноты
    {
        const float hopSec = (float) hop / (float) sr;
        std::vector<int> mid (tr.size(), -1);
        for (size_t i = 0; i < tr.size(); ++i)
            if (tr[i].voiced) mid[i] = (int) std::lround (69.0 + 12.0 * std::log2 (tr[i].hz / 440.0));
        auto sm = mid; // медианный фильтр 5 по звонким кадрам
        for (size_t i = 0; i < tr.size(); ++i)
        {
            if (mid[i] < 0) continue;
            std::vector<int> w;
            for (int k = -2; k <= 2; ++k)
            {
                const long j = (long) i + k;
                if (j >= 0 && j < (long) tr.size() && mid[(size_t) j] >= 0) w.push_back (mid[(size_t) j]);
            }
            std::nth_element (w.begin(), w.begin() + (long) w.size() / 2, w.end());
            sm[i] = w[w.size() / 2];
        }
        float gpk = 1e-9f;
        for (auto& f : tr) gpk = std::max (gpk, f.amp);
        int cur = -1, gap = 0;
        size_t st = 0;
        float segPk = 0.0f;
        auto close = [&] (size_t endFrame)
        {
            const float len = (float) (endFrame - st) * hopSec;
            if (cur >= 0 && len >= 0.06f)
                p.phrase.push_back ({ std::max (0.0f, tr[st].t - hopSec * 0.5f), len, cur, std::clamp (0.35f + 0.65f * segPk / gpk, 0.1f, 1.0f) });
            cur = -1;
        };
        for (size_t i = 0; i < tr.size(); ++i)
        {
            const int m = sm[i];
            if (m < 0)
            {
                if (cur >= 0 && ++gap >= 2) close (i - (size_t) gap + 1);
                continue;
            }
            if (cur >= 0 && gap > 0 && gap < 2) gap = 0;
            if (cur >= 0 && m != cur)
            {
                bool stable = true; // новая высота держится 3 кадра
                for (size_t k = i; k < std::min (tr.size(), i + 3); ++k) if (sm[k] != m) stable = false;
                if (! stable) continue;
                close (i);
            }
            if (cur < 0) { cur = m; st = i; segPk = 0.0f; gap = 0; }
            segPk = std::max (segPk, tr[i].amp);
        }
        if (cur >= 0) close (tr.size() - (size_t) gap);
    }
    tp.voiced = activeCnt > 0 ? (float) vhz.size() / (float) activeCnt : 0.0f;

    // промежуток для кадров тембра
    float tS = (float) (s * eh / sr), tE = (float) ((e + 1) * eh / sr);
    {
        float a = -1.0f, b = -1.0f;
        for (auto& f : tr) if (f.voiced) { if (a < 0.0f) a = f.t; b = f.t; }
        if (a >= 0.0f && b - a > 0.08f) { tS = a; tE = b; }
    }
    if (tE - tS < 0.05f) tE = tS + 0.05f;
    tp.framesSec = tE - tS;

    auto localHz = [&] (float t)
    {
        const PitchFrame* best = nullptr;
        for (auto& f : tr)
            if (f.voiced && (best == nullptr || std::abs (f.t - t) < std::abs (best->t - t))) best = &f;
        return (best != nullptr && std::abs (best->t - t) < 0.06f) ? best->hz : f0;
    };

    const int N = nextPow2 ((int) (sr * 0.093));
    std::vector<float> spec;
    double residSum = 0.0, residCentW = 0.0, residCentSum = 0.0;
    int residCnt = 0;
    tp.frames.assign (kFrames, {});
    for (int fr = 0; fr < kFrames; ++fr)
    {
        auto& amps = tp.frames[(size_t) fr];
        amps.fill (0.0f);
        const float tc = tS + ((float) fr + 0.5f) / (float) kFrames * (tE - tS);
        const float dt = (tE - tS) / (float) kFrames / 3.0f;
        for (int w = -1; w <= 1; ++w)
        {
            const float t = tc + (float) w * dt;
            const int start = std::clamp ((int) (t * sr) - N / 2, 0, std::max (0, n - N));
            const int len = std::min (N, n - start);
            if (len < N / 4) continue;
            powerSpectrum (&x[(size_t) start], len, N, spec);
            const float hz = localHz (t);
            const float binHz = (float) sr / (float) N;
            const float spacing = hz / binHz;
            const int rad = std::max (1, (int) std::min (std::max (2.0f, 0.0f), 0.35f * spacing));
            double total = 0.0, harm = 0.0;
            const int b0 = std::max (1, (int) (0.5f * spacing)), b1 = std::min ((int) spec.size() - 1, (int) (0.45 * sr / binHz));
            for (int b = b0; b <= b1; ++b) total += spec[(size_t) b];
            std::vector<char> isHarm (spec.size(), 0);
            for (int k = 1; k <= kHarm; ++k)
            {
                const float fk = hz * (float) k;
                if (fk >= sr * 0.45) break;
                const int c = (int) std::lround (fk / binHz);
                const int r = std::max (rad, (int) std::min (0.03f * (float) c, 0.4f * spacing));
                int bi = c;
                for (int b = std::max (1, c - r); b <= std::min ((int) spec.size() - 1, c + r); ++b)
                    if (spec[(size_t) b] > spec[(size_t) bi]) bi = b;
                amps[(size_t) k - 1] += std::sqrt (spec[(size_t) bi]);
                const int hw = std::max (2, (int) (0.3f * spacing));
                for (int b = std::max (b0, bi - hw); b <= std::min (b1, bi + hw); ++b)
                    if (! isHarm[(size_t) b]) { isHarm[(size_t) b] = 1; harm += spec[(size_t) b]; }
            }
            if (total > 1e-12)
            {
                residSum += std::clamp ((total - harm) / total, 0.0, 1.0);
                ++residCnt;
                for (int b = b0; b <= b1; ++b)
                    if (! isHarm[(size_t) b]) { residCentSum += spec[(size_t) b] * b * binHz; residCentW += spec[(size_t) b]; }
            }
        }
        // нормировка кадра (энергия = 1), обнуление мусора
        float mx = 0.0f;
        for (auto a : amps) mx = std::max (mx, a);
        double e2 = 0.0;
        for (auto& a : amps) { if (a < mx * 0.003f) a = 0.0f; e2 += (double) a * a; }
        if (e2 > 1e-20) for (auto& a : amps) a = (float) (a / std::sqrt (e2));
        else amps[0] = 1.0f;
    }
    // сгладить соседние кадры
    {
        auto src = tp.frames;
        for (int fr = 0; fr < kFrames; ++fr)
            for (int k = 0; k < kHarm; ++k)
            {
                const float a = src[(size_t) std::max (0, fr - 1)][(size_t) k], b = src[(size_t) fr][(size_t) k],
                            c = src[(size_t) std::min (kFrames - 1, fr + 1)][(size_t) k];
                tp.frames[(size_t) fr][(size_t) k] = 0.25f * a + 0.5f * b + 0.25f * c;
            }
    }

    const float rv = residCnt > 0 ? (float) (residSum / residCnt) : 1.0f;
    tp.noise = std::clamp (0.6f * rv + 0.8f * (1.0f - tp.voiced) - 0.05f, 0.0f, 1.0f);
    tp.noiseHz = residCentW > 0.0 ? std::clamp ((float) (residCentSum / residCentW), 300.0f, 12000.0f) : 3000.0f;
    if (tp.voiced < 0.15f) // шёпот/шум: тон почти синус, основное — шум
    {
        for (auto& f : tp.frames) { f.fill (0.0f); f[0] = 1.0f; }
        tp.noise = std::max (tp.noise, 0.85f);
    }

    // огибающая громкости: если напето несколько нот — по самой длинной
    const float hopSec = (float) (eh / sr);
    if (p.phrase.size() >= 2)
    {
        const NoteEv* lg = &p.phrase[0];
        for (auto& n : p.phrase) if (n.len > lg->len) lg = &n;
        const int ns = std::clamp ((int) ((lg->start - 0.03f) / hopSec), 0, (int) rms.size() - 1);
        const int ne = std::clamp ((int) ((lg->start + lg->len + 0.1f) / hopSec), ns, (int) rms.size() - 1);
        int a = ns, b = ne;
        float lp = 0.0f;
        for (int i = ns; i <= ne; ++i) lp = std::max (lp, rms[(size_t) i]);
        while (a < b && rms[(size_t) a] < 0.05f * lp) ++a;
        while (b > a && rms[(size_t) b] < 0.05f * lp) --b;
        if (b - a > 4) { s = a; e = b; }
    }
    int pi = s;
    for (int i = s; i <= e; ++i) if (rms[(size_t) i] > rms[(size_t) pi]) pi = i;
    const float peak = rms[(size_t) pi];
    int ai = s;
    while (ai < pi && rms[(size_t) ai] < 0.9f * peak) ++ai;
    tp.attack = std::clamp ((float) (ai - s) * hopSec, 0.002f, 2.0f);
    std::vector<float> mid;
    const int len = e - s + 1;
    for (int i = s + (int) (len * 0.4); i <= s + (int) (len * 0.8); ++i) mid.push_back (rms[(size_t) i]);
    tp.sustain = std::clamp (median (mid) / peak, 0.0f, 1.0f);
    const float susAbs = tp.sustain * peak;
    int di = pi;
    while (di < e && rms[(size_t) di] > susAbs + 0.1f * (peak - susAbs)) ++di;
    tp.decay = std::clamp ((float) (di - pi) * hopSec, 0.01f, 3.0f);
    int ri = e;
    while (ri > pi && rms[(size_t) ri] < 0.7f * susAbs) --ri;
    tp.release = std::clamp ((float) (e - ri) * hopSec, 0.02f, 3.0f);

    // вибрато: самый длинный звонкий участок
    tp.vibCents = 0.0f;
    {
        size_t bs = 0, bl = 0;
        for (size_t i = 0; i < tr.size();)
        {
            if (! tr[i].voiced) { ++i; continue; }
            size_t j = i;
            while (j < tr.size() && tr[j].voiced) ++j;
            if (j - i > bl) { bl = j - i; bs = i; }
            i = j;
        }
        const float frameSec = (float) hop / (float) sr;
        if ((float) bl * frameSec >= 0.5f)
        {
            std::vector<float> c;
            for (size_t i = bs; i < bs + bl; ++i) c.push_back (1200.0f * std::log2 (tr[i].hz / f0));
            const int win = std::max (3, (int) (0.3f / frameSec));
            std::vector<float> dtr (c.size());
            for (size_t i = 0; i < c.size(); ++i)
            {
                const int a = std::max (0, (int) i - win / 2), b = std::min ((int) c.size() - 1, (int) i + win / 2);
                float m = 0.0f;
                for (int k = a; k <= b; ++k) m += c[(size_t) k];
                dtr[i] = c[i] - m / (float) (b - a + 1);
            }
            double v = 0.0;
            int zc = 0;
            for (size_t i = 0; i < dtr.size(); ++i)
            {
                v += dtr[i] * dtr[i];
                if (i > 0 && (dtr[i - 1] < 0.0f) != (dtr[i] < 0.0f)) ++zc;
            }
            const float depth = (float) std::sqrt (v / (double) dtr.size()) * 1.414f;
            const float rate = (float) zc / (2.0f * (float) bl * frameSec);
            if (depth > 4.0f && rate >= 3.0f && rate <= 9.0f)
            {
                tp.vibCents = std::min (depth, 50.0f);
                tp.vibRate = rate;
            }
        }
    }

    p.summary = u8"Нота " + noteName (f0) + " (" + fmt ("%.0f", f0) + u8" Гц) · звонкость " + fmt ("%.0f", tp.voiced * 100.0)
              + u8"% · шум " + fmt ("%.0f", tp.noise * 100.0) + u8"% · атака " + fmt ("%.0f", tp.attack * 1000.0) + u8" мс"
              + (tp.vibCents > 0.0f ? u8" · вибрато " + fmt ("%.0f", tp.vibCents) + u8" ц" : std::string());
}

// ---------- драмы ----------
struct HitFeat { float centroid, low, high, decay, p1, p2; int cls; };

void analyseDrums (const std::vector<float>& x, double sr, const std::vector<float>& rms, int eh, float pk, Profile& p)
{
    const int n = (int) x.size();
    const int nE = (int) rms.size();
    std::vector<int> on;
    int last = -1000000;
    const int minGap = (int) (0.07 * sr / eh) + 1;
    for (int i = 1; i < nE; ++i)
    {
        float m = rms[(size_t) i - 1];
        for (int k = std::max (0, i - 8); k < i; ++k) m = std::min (m, rms[(size_t) k]);
        if (rms[(size_t) i] > 0.08f * pk && rms[(size_t) i] > 1.8f * m + 0.02f * pk && i - last >= minGap)
        {
            on.push_back (std::max (0, i - 1));
            last = i;
            if (on.size() >= 64) break;
        }
    }
    if (on.empty())
    {
        int s = 0;
        while (s < nE - 1 && rms[(size_t) s] < 0.05f * pk) ++s;
        on.push_back (s);
    }

    std::vector<HitFeat> hits;
    std::vector<float> spec;
    const int N = nextPow2 ((int) (sr * 0.046));
    for (size_t h = 0; h < on.size(); ++h)
    {
        const int oi = on[h];
        const int s = oi * eh;
        const int eI = h + 1 < on.size() ? on[h + 1] : std::min (nE - 1, oi + (int) (1.0 * sr / eh));
        const int end = std::min (n, eI * eh);
        if (end - s < (int) (0.01 * sr)) continue;
        int pI = oi;
        for (int i = oi; i <= std::min (eI, oi + (int) (0.05 * sr / eh)); ++i) if (rms[(size_t) i] > rms[(size_t) pI]) pI = i;
        int dI = pI;
        while (dI < eI && rms[(size_t) dI] > 0.1f * rms[(size_t) pI]) ++dI;
        HitFeat f {};
        f.decay = (float) ((dI - pI) * eh / sr);
        powerSpectrum (&x[(size_t) s], std::min (N, end - s), N, spec);
        const float binHz = (float) sr / (float) N;
        double tot = 0.0, cen = 0.0, lo = 0.0, hi = 0.0;
        for (size_t b = 1; b < spec.size(); ++b)
        {
            const float hz = (float) b * binHz;
            tot += spec[b];
            cen += spec[b] * hz;
            if (hz < 200.0f) lo += spec[b];
            if (hz > 5000.0f) hi += spec[b];
        }
        if (tot <= 1e-12) continue;
        f.centroid = (float) (cen / tot);
        f.low = (float) (lo / tot);
        f.high = (float) (hi / tot);
        const int pw = (int) (0.06 * sr);
        f.p1 = f.p2 = 0.0f;
        if (s + pw <= end) { auto y = yin (&x[(size_t) s], pw, sr, 40.0f, 400.0f); if (y.conf > 0.6f) f.p1 = y.hz; }
        const int s2 = s + (int) (0.05 * sr);
        if (s2 + pw <= end) { auto y = yin (&x[(size_t) s2], pw, sr, 30.0f, 400.0f); if (y.conf > 0.6f) f.p2 = y.hz; }
        if (f.low > 0.35f || (f.centroid < 700.0f && f.high < 0.1f)) f.cls = 0;
        else if (f.centroid > 3500.0f || f.high > 0.4f) f.cls = 2;
        else f.cls = 1;
        hits.push_back (f);
        p.drums.hits.push_back ({ (float) (s / sr), f.cls });
        static const int drumNote[3] = { 36, 38, 42 };
        p.phrase.push_back ({ (float) (s / sr), 0.15f, drumNote[f.cls], std::clamp (0.3f + 0.7f * rms[(size_t) pI] / pk, 0.1f, 1.0f) });
    }

    auto avg = [&] (int cls, auto get, float def)
    {
        double sum = 0.0;
        int c = 0;
        for (auto& h : hits) if (h.cls == cls) { const float v = get (h); if (v > 0.0f) { sum += v; ++c; } }
        return c > 0 ? (float) (sum / c) : def;
    };
    auto count = [&] (int cls) { int c = 0; for (auto& h : hits) if (h.cls == cls) ++c; return c; };

    auto& k = p.drums.kick;
    k.found = count (0);
    {
        const float p1 = avg (0, [] (const HitFeat& h) { return h.p1; }, 0.0f);
        const float p2 = avg (0, [] (const HitFeat& h) { return h.p2; }, 0.0f);
        const float dec = avg (0, [] (const HitFeat& h) { return h.decay; }, 0.3f);
        const float cen = avg (0, [] (const HitFeat& h) { return h.centroid; }, 400.0f);
        const float hi = avg (0, [] (const HitFeat& h) { return h.high + 0.0001f; }, 0.05f);
        k.f1 = p1 > 0.0f ? std::clamp (p1 * 1.5f, 90.0f, 300.0f) : std::clamp (cen * 0.4f, 110.0f, 220.0f);
        k.f2 = p2 > 0.0f ? std::clamp (p2 * 0.6f, 35.0f, 80.0f) : 50.0f;
        k.pitchDecay = std::clamp (dec * 0.25f, 0.02f, 0.08f);
        k.decay = std::clamp (dec * 1.2f, 0.15f, 0.9f);
        k.tone = 1.0f;
        k.noise = std::clamp (hi * 2.0f, 0.02f, 0.3f);
        k.noiseHz = std::clamp (cen * 2.0f, 1000.0f, 6000.0f);
        k.noiseQ = 0.8f;
        k.noiseDecay = 0.012f;
    }
    auto& sn = p.drums.snare;
    sn.found = count (1);
    {
        const float p1 = avg (1, [] (const HitFeat& h) { return h.p1; }, 0.0f);
        const float dec = avg (1, [] (const HitFeat& h) { return h.decay; }, 0.18f);
        const float cen = avg (1, [] (const HitFeat& h) { return h.centroid; }, 2500.0f);
        const float lo = avg (1, [] (const HitFeat& h) { return h.low + 0.0001f; }, 0.1f);
        sn.f1 = p1 > 0.0f ? std::clamp (p1, 150.0f, 320.0f) : 190.0f;
        sn.f2 = sn.f1 * 0.8f;
        sn.pitchDecay = 0.03f;
        sn.decay = std::clamp (dec * 0.6f, 0.05f, 0.25f);
        sn.tone = std::clamp (0.25f + lo * 2.0f, 0.2f, 0.7f);
        sn.noise = 0.8f;
        sn.noiseHz = std::clamp (cen, 1200.0f, 7000.0f);
        sn.noiseQ = 0.8f;
        sn.noiseDecay = std::clamp (dec, 0.08f, 0.4f);
    }
    auto& ht = p.drums.hat;
    ht.found = count (2);
    {
        const float dec = avg (2, [] (const HitFeat& h) { return h.decay; }, 0.06f);
        const float cen = avg (2, [] (const HitFeat& h) { return h.centroid; }, 7000.0f);
        ht.noiseHz = std::clamp (cen * 0.8f, 5000.0f, 12000.0f);
        ht.decay = std::clamp (dec, 0.03f, 0.25f);
        ht.noiseDecay = ht.decay;
        ht.noise = 1.0f;
        ht.tone = 0.5f;
    }
    p.summary = u8"Ударов: " + std::to_string (hits.size()) + u8" · бочка " + std::to_string (k.found) + u8" · малый "
              + std::to_string (sn.found) + u8" · хэт " + std::to_string (ht.found);
}
} // namespace

Profile analyse (const std::vector<float>& in, double sr, int type)
{
    Profile p;
    p.type = type;
    if (sr < 8000.0 || in.size() < (size_t) (sr * 0.05)) { p.summary = u8"Слишком короткая запись"; return p; }

    std::vector<float> x (in);
    const double mean = std::accumulate (x.begin(), x.end(), 0.0) / (double) x.size();
    float mx = 0.0f;
    for (auto& v : x) { v -= (float) mean; mx = std::max (mx, std::abs (v)); }
    if (mx < 1e-5f) { p.summary = u8"Тишина — нечего анализировать"; return p; }
    for (auto& v : x) v *= 0.9f / mx;
    p.seconds = (double) x.size() / sr;

    const int eh = std::max (1, (int) (sr * 0.0058));
    const int nE = (int) x.size() / eh;
    std::vector<float> rms ((size_t) std::max (1, nE));
    float pk = 0.0f;
    for (int i = 0; i < nE; ++i)
    {
        double s = 0.0;
        const int a = i * eh, b = std::min ((int) x.size(), a + 2 * eh);
        for (int j = a; j < b; ++j) s += x[(size_t) j] * x[(size_t) j];
        rms[(size_t) i] = (float) std::sqrt (s / std::max (1, b - a));
        pk = std::max (pk, rms[(size_t) i]);
    }
    const int np = 512;
    p.peaks.assign (np, 0.0f);
    for (size_t i = 0; i < x.size(); ++i)
    {
        auto& v = p.peaks[std::min ((size_t) np - 1, i * np / x.size())];
        v = std::max (v, std::abs (x[i]) / 0.9f);
    }

    if (type == Drums) analyseDrums (x, sr, rms, eh, pk, p);
    else analyseTone (x, sr, rms, eh, pk, p);
    p.valid = true;
    return p;
}
}
