#include "Engine.h"
#include <algorithm>
#include <cmath>

namespace vs
{
namespace { constexpr double kTwoPi = 6.283185307179586; }

Style styleFor (int type)
{
    Style s;
    switch (type)
    {
        case Bass:  s.sub = 0.4f; s.lp = 2500.0f; s.noiseMul = 0.25f; s.poly = false; s.glide = 0.03f; s.vib = 0.0f; break;
        case Keys:  s.noiseMul = 0.4f; s.vib = 0.0f; break;
        case Lead:  s.unison = 2; s.detune = 10.0f; s.noiseMul = 0.6f; s.poly = false; s.glide = 0.06f; break;
        case Pad:   s.unison = 5; s.detune = 18.0f; s.lp = 7000.0f; s.noiseMul = 0.8f; s.vib = 0.5f; break;
        case Pluck: s.noiseMul = 0.4f; s.vib = 0.0f; s.frameSec = 0.3f; break;
        case Raw:   s.poly = false; s.glide = 0.03f; break;
        default: break;
    }
    return s;
}

// ---------------- Wavetable ----------------
void Wavetable::build (const ToneProfile& tp)
{
    frames = std::max (1, (int) tp.frames.size());
    data.assign ((size_t) frames * L * (N + 1), 0.0f);
    std::vector<double> sinTab (N);
    for (int i = 0; i < N; ++i) sinTab[(size_t) i] = std::sin (kTwoPi * i / N);
    float peak = 1e-9f;
    for (int f = 0; f < frames; ++f)
        for (int l = 0; l < L; ++l)
        {
            float* t = data.data() + ((size_t) f * L + (size_t) l) * (N + 1);
            const int H = kHarm >> l;
            for (int k = 1; k <= H; ++k)
            {
                const float a = tp.frames.empty() ? (k == 1 ? 1.0f : 0.0f) : tp.frames[(size_t) f][(size_t) k - 1];
                if (a <= 0.0f) continue;
                // фазы по Ньюману — меньше пиков, громкость ровнее
                const int ph = (int) ((long long) k * k * N / (2 * kHarm) % N);
                for (int i = 0; i < N; ++i) t[i] += a * (float) sinTab[(size_t) ((i * (long long) k + ph) % N)];
            }
            t[N] = t[0];
            if (l == 0) for (int i = 0; i < N; ++i) peak = std::max (peak, std::abs (t[i]));
        }
    const float g = 0.9f / peak;
    for (auto& v : data) v *= g;
}

std::shared_ptr<Sound> Sound::build (const Profile& p)
{
    auto s = std::make_shared<Sound>();
    s->profile = p;
    s->style = styleFor (p.type);
    if (p.type == Drums || ! p.valid) return s;
    const auto& t = p.tone;
    float a = t.attack, d = t.decay, su = t.sustain, r = t.release;
    switch (p.type)
    {
        case Bass:  a = std::min (a, 0.03f); su = std::max (su, 0.6f); r = std::min (r, 0.15f); break;
        case Keys:  a = 0.003f; su = 0.0f; d = std::clamp (d * 3.0f + t.framesSec * 0.5f, 0.8f, 4.0f); r = 0.25f; s->style.frameSec = d; break;
        case Lead:  a = std::min (a, 0.08f); su = std::max (su, 0.5f); r = std::min (r, 0.3f); break;
        case Pad:   a = std::clamp (std::max (a, 0.5f), 0.5f, 2.0f); su = std::max (su, 0.7f); r = std::max (r, 1.2f); break;
        case Pluck: a = 0.002f; d = std::clamp (d, 0.15f, 0.6f); su = 0.0f; r = 0.15f; break;
        default:    su = std::max (su, 0.3f); break;
    }
    s->attack = a; s->decay = d; s->sustain = su; s->release = r;
    s->noise = t.noise * s->style.noiseMul * 0.5f;
    s->wt.build (t);
    return s;
}

// ---------------- Env ----------------
float Engine::Env::next()
{
    switch (stage)
    {
        case 1: v += aInc; if (v >= 1.0f) { v = 1.0f; stage = 2; } break;
        case 2:
            v = sus + (v - sus) * dCoef;
            if (v - sus < 1e-4f) { v = sus; stage = sus <= 1e-4f ? 0 : 3; }
            break;
        case 4: v *= rCoef; if (v < 1e-4f) { v = 0.0f; stage = 0; } break;
        default: break;
    }
    return v;
}

// ---------------- Engine ----------------
void Engine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    allNotesOff (true);
}

void Engine::setSound (std::shared_ptr<const Sound> s)
{
    allNotesOff (true);
    snd = std::move (s);
}

void Engine::setPoly (bool on)
{
    if (on == poly) return;
    poly = on;
    allNotesOff (false);
}

void Engine::allNotesOff (bool hard)
{
    stack.clear();
    for (auto& v : voices)
    {
        v.held = v.pedalHeld = false;
        if (hard) { v.active = false; v.env.stage = 0; v.env.v = 0.0f; }
        else if (v.active) { v.kill = std::min (v.kill, 1.0f); v.killStep = (float) (1.0 / (0.01 * sr)); }
    }
}

float Engine::noise()
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float) (rng & 0xffffff) / 8388608.0f - 1.0f;
}

int Engine::activeVoices() const
{
    int c = 0;
    for (auto& v : voices) if (v.active) ++c;
    return c;
}

Engine::Voice* Engine::findVoice (int note)
{
    for (auto& v : voices) if (v.active && v.note == note && v.drum < 0) return &v;
    for (auto& v : voices) if (! v.active) return &v;
    Voice* best = nullptr;
    for (auto& v : voices) // сначала отпущенные, потом самые старые
        if (best == nullptr || (! v.held && best->held) || (v.held == best->held && v.age < best->age)) best = &v;
    return best;
}

void Engine::startTone (Voice& v, int note, float vel, bool retrig)
{
    const auto& s = *snd;
    const double hz = 440.0 * std::pow (2.0, (note - 69) / 12.0);
    v.note = note;
    v.target = hz;
    v.held = true;
    v.pedalHeld = false;
    if (! retrig && v.active) return; // легато: только скольжение
    const bool wasActive = v.active && v.kill >= 1.0f;
    v.active = true;
    v.drum = -1;
    v.kill = 1.0f; v.killStep = 0.0f;
    v.vel = vel;
    v.freq = hz;
    v.t = 0.0;
    v.age = ++counter;
    if (! wasActive) { v.env.v = 0.0f; v.nf = v.lpL = v.lpR = {}; for (auto& p : v.ph) p = 0.0; v.subPh = 0.0; v.lfoPh = 0.0; }
    v.env.stage = 1;
    v.env.aInc = (float) (1.0 / (std::max (0.001f, s.attack) * sr));
    v.env.dCoef = (float) std::exp (-4.6 / (std::max (0.005f, s.decay) * sr));
    v.env.rCoef = (float) std::exp (-4.6 / (std::max (0.005f, s.release) * sr));
    v.env.sus = s.sustain;
    v.uni = std::clamp (s.style.unison, 1, 8);
    for (int u = 0; u < v.uni; ++u)
    {
        const float x = v.uni > 1 ? (float) u / (float) (v.uni - 1) : 0.5f;
        v.dr[u] = (float) std::pow (2.0, s.style.detune * (x - 0.5f) / 1200.0);
        const float pan = v.uni > 1 ? (x * 2.0f - 1.0f) * 0.7f : 0.0f;
        v.pl[u] = std::sqrt (0.5f * (1.0f - pan));
        v.pr[u] = std::sqrt (0.5f * (1.0f + pan));
        if (! wasActive) v.ph[u] = (double) ((u * 0.37) - std::floor (u * 0.37));
    }
    const float nq = 0.7f;
    v.ng = (float) std::tan (3.14159265 * std::min (s.profile.tone.noiseHz, (float) (sr * 0.45)) / sr);
    v.nk = 1.0f / nq;
    v.lg = s.style.lp > 0.0f ? (float) std::tan (3.14159265 * std::min (s.style.lp, (float) (sr * 0.45)) / sr) : 0.0f;
    v.gc = s.style.glide > 0.0f ? (float) std::exp (-1.0 / (s.style.glide * sr / 3.0)) : 0.0f;
    v.gain = 0.5f / std::sqrt ((float) v.uni) * (0.3f + 0.7f * vel);
}

void Engine::startDrum (Voice& v, int note, float vel)
{
    const int pc = ((note % 12) + 12) % 12;
    int d = 0;
    float scale = 1.0f;
    switch (pc)
    {
        case 2: case 3: case 4: d = 1; break;
        case 6: case 8: d = 2; break;
        case 10: d = 3; break;
        case 5: scale = 1.6f; break;
        case 7: scale = 2.0f; break;
        case 9: scale = 2.5f; break;
        case 11: scale = 3.0f; break;
        default: break;
    }
    if (d == 2) // закрытый хэт глушит открытый
        for (auto& o : voices) if (o.active && o.drum == 3) o.killStep = (float) (1.0 / (0.005 * sr));
    v = Voice();
    v.active = true;
    v.note = note;
    v.drum = d;
    v.drumScale = scale;
    v.vel = vel;
    v.age = ++counter;
    v.gain = 0.3f + 0.7f * vel;
}

void Engine::noteOn (int note, float vel)
{
    if (! snd || ! snd->profile.valid) return;
    if (snd->profile.type == Drums)
    {
        Voice* v = nullptr;
        for (auto& o : voices) if (! o.active) { v = &o; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& o : voices) if (o.age < v->age) v = &o; }
        startDrum (*v, note, vel);
        return;
    }
    if (poly)
    {
        if (auto* v = findVoice (note)) startTone (*v, note, vel, true);
        return;
    }
    stack.erase (std::remove (stack.begin(), stack.end(), note), stack.end());
    const bool legato = ! stack.empty() && voices[0].active;
    stack.push_back (note);
    startTone (voices[0], note, vel, ! legato);
    if (! legato) voices[0].freq = voices[0].target;
}

void Engine::noteOff (int note)
{
    if (! snd || snd->profile.type == Drums) return;
    if (! poly)
    {
        stack.erase (std::remove (stack.begin(), stack.end(), note), stack.end());
        auto& v = voices[0];
        if (! v.active || v.note != note) return;
        if (! stack.empty())
        {
            v.note = stack.back();
            v.target = 440.0 * std::pow (2.0, (v.note - 69) / 12.0);
            return;
        }
        v.held = false;
        if (pedal) v.pedalHeld = true; else v.env.stage = 4;
        return;
    }
    for (auto& v : voices)
        if (v.active && v.note == note && v.held && v.drum < 0)
        {
            v.held = false;
            if (pedal) v.pedalHeld = true; else v.env.stage = 4;
        }
}

void Engine::sustainPedal (bool down)
{
    pedal = down;
    if (down) return;
    for (auto& v : voices)
        if (v.active && v.pedalHeld && ! v.held) { v.pedalHeld = false; v.env.stage = 4; }
}

void Engine::renderTone (Voice& v, float& l, float& r)
{
    const auto& s = *snd;
    const auto& tp = s.profile.tone;
    if (v.gc > 0.0f) v.freq = v.target + (v.freq - v.target) * v.gc;
    else v.freq = v.target;
    double f = v.freq * std::pow (2.0, bend / 12.0);
    const float vd = tp.vibCents * s.style.vib;
    if (vd > 0.0f)
    {
        v.lfoPh += tp.vibRate / sr;
        if (v.lfoPh >= 1.0) v.lfoPh -= 1.0;
        const float ramp = (float) std::min (1.0, v.t / 0.3);
        f *= std::exp2 (vd * ramp * std::sin (kTwoPi * v.lfoPh) / 1200.0);
    }
    // уровень таблицы (антиалиасинг)
    const double allowed = sr * 0.45 / f;
    int lev = 0;
    while (lev < Wavetable::L - 1 && (double) (kHarm >> lev) > allowed) ++lev;
    const int F = s.wt.frames;
    const float fs = s.style.frameSec > 0.0f ? s.style.frameSec : tp.framesSec;
    const float pos = (float) std::min (1.0, v.t / std::max (0.01f, fs)) * (float) (F - 1);
    const int f0i = (int) pos, f1i = std::min (F - 1, f0i + 1);
    const float fr = pos - (float) f0i;
    const float* ta = s.wt.table (f0i, lev);
    const float* tb = s.wt.table (f1i, lev);
    float sl = 0.0f, srr = 0.0f;
    for (int u = 0; u < v.uni; ++u)
    {
        v.ph[u] += f * v.dr[u] / sr;
        v.ph[u] -= std::floor (v.ph[u]);
        const double x = v.ph[u] * Wavetable::N;
        const int i = (int) x;
        const float a = (float) (x - i);
        const float va = ta[i] + (ta[i + 1] - ta[i]) * a;
        const float vb = tb[i] + (tb[i + 1] - tb[i]) * a;
        const float smp = va + (vb - va) * fr;
        sl += smp * v.pl[u];
        srr += smp * v.pr[u];
    }
    if (v.uni == 1) { sl *= 1.414f; srr *= 1.414f; }
    float mono = 0.0f;
    if (s.style.sub > 0.0f)
    {
        v.subPh += f / sr;
        v.subPh -= std::floor (v.subPh);
        mono += s.style.sub * (float) std::sin (kTwoPi * v.subPh);
    }
    if (s.noise > 0.0f) mono += s.noise * 2.0f * v.nf.process (noise(), v.ng, v.nk, 1);
    sl += mono; srr += mono;
    if (v.lg > 0.0f) { sl = v.lpL.process (sl, v.lg, 1.2f, 0); srr = v.lpR.process (srr, v.lg, 1.2f, 0); }
    const float e = v.env.next() * v.gain;
    l += sl * e;
    r += srr * e;
    if (v.env.stage == 0) v.active = false;
}

void Engine::renderDrum (Voice& v, float& l, float& r)
{
    const auto& dp = snd->profile.drums;
    const float t = (float) v.t;
    float out = 0.0f, endT = 1.0f;
    if (v.drum == 0 || v.drum == 1)
    {
        const auto& p = v.drum == 0 ? dp.kick : dp.snare;
        const float pd = v.drumScale > 1.0f ? p.pitchDecay * 1.5f : p.pitchDecay;
        const double f = (p.f2 + (p.f1 - p.f2) * std::exp (-t / pd)) * v.drumScale;
        v.ph[0] += f / sr;
        v.ph[0] -= std::floor (v.ph[0]);
        const float dec = v.drumScale > 1.0f ? p.decay * 0.8f : p.decay;
        out = p.tone * (float) std::sin (kTwoPi * v.ph[0]) * std::exp (-t / dec);
        const float g = (float) std::tan (3.14159265 * std::min (p.noiseHz, (float) (sr * 0.45)) / sr);
        out += p.noise * 1.5f * v.nf.process (noise(), g, 1.0f / p.noiseQ, 1) * std::exp (-t / p.noiseDecay);
        endT = 6.0f * std::max (dec, p.noiseDecay);
    }
    else
    {
        const auto& p = dp.hat;
        const float dec = v.drum == 3 ? std::max (0.3f, p.decay * 4.0f) : p.decay;
        static const float ratios[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
        float metal = 0.0f;
        for (int k = 0; k < 6; ++k)
        {
            v.ph[k] += ratios[k] * (p.noiseHz / 7000.0f) * 1.5 / sr;
            v.ph[k] -= std::floor (v.ph[k]);
            metal += v.ph[k] < 0.5 ? 1.0f : -1.0f;
        }
        const float x = p.tone * metal / 6.0f + p.noise * noise();
        const float g = (float) std::tan (3.14159265 * std::min (p.noiseHz, (float) (sr * 0.45)) / sr);
        out = 0.6f * v.nf.process (v.nf2.process (x, g, 1.4f, 2), g, 1.4f, 2) * std::exp (-t / dec);
        endT = 6.0f * dec;
    }
    out *= v.gain * 0.8f;
    l += out;
    r += out;
    if (t > endT) v.active = false;
}

void Engine::render (float* left, float* right, int n)
{
    if (! snd || ! snd->profile.valid) return;
    const bool drums = snd->profile.type == Drums;
    const double dt = 1.0 / sr;
    for (auto& v : voices)
    {
        if (! v.active) continue;
        for (int i = 0; i < n && v.active; ++i)
        {
            float l = 0.0f, r = 0.0f;
            if (drums) renderDrum (v, l, r); else renderTone (v, l, r);
            if (v.killStep > 0.0f)
            {
                v.kill -= v.killStep;
                if (v.kill <= 0.0f) { v.active = false; v.kill = 1.0f; v.killStep = 0.0f; v.env.stage = 0; break; }
                l *= v.kill; r *= v.kill;
            }
            left[i] += l;
            right[i] += r;
            v.t += dt;
        }
    }
}
}

namespace vs
{
Rendered renderNotes (std::shared_ptr<const Sound> s, const std::vector<NoteEv>& notes, double sr, float tail)
{
    Rendered out;
    out.rate = sr;
    if (! s || ! s->profile.valid || notes.empty()) return out;
    struct Ev { double t; bool on; int note; float vel; };
    std::vector<Ev> ev;
    double end = 0.0;
    for (auto& n : notes)
    {
        ev.push_back ({ n.start, true, n.note, n.vel });
        ev.push_back ({ n.start + n.len, false, n.note, 0.0f });
        end = std::max (end, (double) (n.start + n.len));
    }
    std::stable_sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t || (a.t == b.t && ! a.on && b.on); });
    Engine e;
    e.prepare (sr);
    e.setSound (s);
    e.setPoly (s->profile.type == Drums ? true : s->style.poly);
    const float rel = s->profile.type == Drums ? 1.0f : s->release * 1.5f;
    const size_t total = (size_t) ((end + tail + rel) * sr);
    out.l.assign (total, 0.0f);
    out.r.assign (total, 0.0f);
    const int blk = 32;
    size_t ei = 0;
    for (size_t i = 0; i < total; i += blk)
    {
        const double t = (double) i / sr;
        while (ei < ev.size() && ev[ei].t <= t)
        {
            if (ev[ei].on) e.noteOn (ev[ei].note, ev[ei].vel); else e.noteOff (ev[ei].note);
            ++ei;
        }
        e.render (&out.l[i], &out.r[i], (int) std::min<size_t> (blk, total - i));
    }
    float pk = 0.0f;
    for (size_t i = 0; i < total; ++i) pk = std::max (pk, std::max (std::abs (out.l[i]), std::abs (out.r[i])));
    if (pk < 1e-6f) { out.l.clear(); out.r.clear(); return out; }
    size_t last = total;
    while (last > 0 && std::abs (out.l[last - 1]) < pk * 1e-4f && std::abs (out.r[last - 1]) < pk * 1e-4f) --last;
    out.l.resize (last);
    out.r.resize (last);
    const float g = 0.89f / pk;
    for (size_t i = 0; i < last; ++i) { out.l[i] *= g; out.r[i] *= g; }
    return out;
}

std::vector<unsigned char> wavBytes (const Rendered& r)
{
    const uint32_t n = (uint32_t) r.l.size(), rate = (uint32_t) (r.rate + 0.5);
    const uint32_t dataBytes = n * 2 * 3;
    std::vector<unsigned char> b;
    b.reserve (44 + dataBytes);
    auto u32 = [&] (uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back ((unsigned char) (v >> (8 * i))); };
    auto u16 = [&] (uint16_t v) { b.push_back ((unsigned char) v); b.push_back ((unsigned char) (v >> 8)); };
    auto tag = [&] (const char* t) { for (int i = 0; i < 4; ++i) b.push_back ((unsigned char) t[i]); };
    tag ("RIFF"); u32 (36 + dataBytes); tag ("WAVE");
    tag ("fmt "); u32 (16); u16 (1); u16 (2); u32 (rate); u32 (rate * 6); u16 (6); u16 (24);
    tag ("data"); u32 (dataBytes);
    for (uint32_t i = 0; i < n; ++i)
        for (float v : { r.l[i], r.r[i] })
        {
            const int32_t s = (int32_t) std::lround (std::clamp (v, -1.0f, 1.0f) * 8388607.0f);
            b.push_back ((unsigned char) s); b.push_back ((unsigned char) (s >> 8)); b.push_back ((unsigned char) (s >> 16));
        }
    return b;
}
}
