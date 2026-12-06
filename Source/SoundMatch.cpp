#include "SoundMatch.h"

namespace
{
juce::String u (const char* s) { return juce::String::fromUTF8 (s); }
constexpr double kRate = 44100.0;
constexpr int kBlock = 512;
constexpr int kMaxDb = 4000;
}

SoundMatch::~SoundMatch()
{
    stopTimer();
    worker.reset();
}

// ---------------- рендер ----------------
vs::Rendered SoundMatch::renderNotes (juce::AudioPluginInstance& inst, const std::vector<vs::NoteEv>& notes, double sr, float tail)
{
    vs::Rendered out;
    out.rate = sr;
    const int chans = juce::jmax (2, inst.getTotalNumInputChannels(), inst.getTotalNumOutputChannels());
    const int outs = juce::jmax (1, juce::jmin (2, inst.getTotalNumOutputChannels()));
    juce::AudioBuffer<float> buf (chans, kBlock);
    juce::MidiBuffer midi;

    // сброс хвостов и сглаживания ручек
    midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
    for (int i = 0; i < (int) (0.15 * sr); i += kBlock)
    {
        buf.clear();
        inst.processBlock (buf, midi);
        midi.clear();
    }

    struct Ev { juce::int64 pos; bool on; int note; float vel; };
    std::vector<Ev> ev;
    double end = 0.0;
    for (auto& n : notes)
    {
        ev.push_back ({ (juce::int64) (n.start * sr), true, n.note, n.vel });
        ev.push_back ({ (juce::int64) ((n.start + n.len) * sr), false, n.note, 0.0f });
        end = juce::jmax (end, (double) (n.start + n.len));
    }
    const auto total = (juce::int64) ((end + tail) * sr);
    out.l.assign ((size_t) total, 0.0f);
    out.r.assign ((size_t) total, 0.0f);
    for (juce::int64 i = 0; i < total; i += kBlock)
    {
        const int len = (int) juce::jmin<juce::int64> (kBlock, total - i);
        midi.clear();
        for (auto& e : ev)
            if (e.pos >= i && e.pos < i + len)
                midi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.note, juce::jlimit (0.05f, 1.0f, e.vel))
                                    : juce::MidiMessage::noteOff (1, e.note), (int) (e.pos - i));
        buf.clear();
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), chans, len);
        inst.processBlock (view, midi);
        for (int k = 0; k < len; ++k)
        {
            out.l[(size_t) (i + k)] = view.getSample (0, k);
            out.r[(size_t) (i + k)] = view.getSample (outs > 1 ? 1 : 0, k);
        }
    }
    float pk = 0.0f;
    for (size_t i = 0; i < out.l.size(); ++i) pk = juce::jmax (pk, std::abs (out.l[i]), std::abs (out.r[i]));
    if (pk > 1e-6f && std::isfinite (pk))
    {
        const float g = 0.89f / pk;
        for (size_t i = 0; i < out.l.size(); ++i) { out.l[i] *= g; out.r[i] *= g; }
    }
    return out;
}

std::unique_ptr<juce::AudioPluginInstance> SoundMatch::makeCopy (SynthSlot& s, double sr, juce::String& error)
{
    if (! s.isActive()) { error = u ("Сначала выбери синтезатор"); return {}; }
    auto p = SynthLibrary::get().formats().createPluginInstance (s.getDescription(), sr, kBlock, error);
    if (p == nullptr) { if (error.isEmpty()) error = u ("Не удалось создать копию синта"); return {}; }
    p->enableAllBuses();
    p->setNonRealtime (true);
    p->setRateAndBufferSizeDetails (sr, kBlock);
    p->prepareToPlay (sr, kBlock);
    juce::MemoryBlock st;
    s.getState (st);
    if (st.getSize() > 0) p->setStateInformation (st.getData(), (int) st.getSize());
    return p;
}

// Главные ручки по названию: фильтр, огибающие, позиция волны, шум, унисон...
juce::Array<int> SoundMatch::pickParams (juce::AudioPluginInstance& inst)
{
    static const char* groups[][4] = {
        { "cutoff", "", "", "" }, { "reso", "res ", "", "" }, { "atk", "attack", "", "" }, { "dec", "decay", "", "" },
        { "sus", "sustain", "", "" }, { "rel", "release", "", "" }, { "wtpos", "wt pos", "position", "morph" },
        { "unison", "detune", "spread", "" }, { "noise", "", "", "" }, { "warp", "", "", "" },
        { "drive", "", "", "" }, { "env amt", "env amount", "", "" }, { "level", "", "", "" }, { "macro", "", "", "" } };
    static const char* skip[] = { "lfo", "fx", "reverb", "delay", "chorus", "flanger", "phaser", "eq ", "master", "main vol", "bpm",
                                  "voices", "porta", "glide", "pitch", "coarse", "oct", "semi", "fine", "bypass", "midi", "rate",
                                  "sync", "retrig", "mod wheel", "velocity", "vel ", "tune", "key", "mono", "legato", "comp", "dist", "hyper" };
    juce::Array<int> out;
    const auto& ps = inst.getParameters();
    for (auto& g : groups)
    {
        int inGroup = 0;
        for (int i = 0; i < ps.size() && inGroup < 4 && out.size() < 20; ++i)
        {
            if (out.contains (i)) continue;
            const auto name = ps[i]->getName (64).toLowerCase();
            if (name.isEmpty()) continue;
            bool bad = false;
            for (auto* sk : skip) if (name.contains (sk)) { bad = true; break; }
            if (bad || ! ps[i]->isAutomatable()) continue;
            bool hit = false;
            for (auto* kw : g) if (*kw != 0 && name.contains (kw)) { hit = true; break; }
            if (hit) { out.add (i); ++inGroup; }
        }
    }
    return out;
}

// ---------------- запуск ----------------
bool SoundMatch::start (bool learnOnly, SynthSlot& s, std::shared_ptr<const vs::Sound> target, juce::String& error)
{
    cancel();
    if (target == nullptr || ! target->profile.valid) { error = u ("Сначала запиши или загрузи голос"); return false; }
    if (target->profile.type == vs::Drums && ! learnOnly) { error = u ("Для драмов подбор пока не работает: используй встроенный звук"); return false; }
    worker = makeCopy (s, kRate, error);
    if (worker == nullptr) return false;
    slot = &s;
    learn = learnOnly;
    pluginName = s.getName();
    params = pickParams (*worker);
    if (params.isEmpty())
    {
        worker.reset();
        error = u ("Не нашёл у синта подходящих ручек (фильтр, огибающие...)");
        return false;
    }
    paramNames.clear();
    const auto& ps = worker->getParameters();
    std::vector<float> init;
    for (int i : params) { paramNames.add (ps[i]->getName (64)); init.push_back (ps[i]->getValue()); }

    // цель: наш звук из голоса, одна нота на высоте голоса
    const auto& prof = target->profile;
    const float f0 = prof.type == vs::Drums ? 261.6f : prof.tone.f0;
    note = juce::jlimit (36, 84, (int) std::lround (69.0 + 12.0 * std::log2 (f0 / 440.0)));
    float longest = 0.8f;
    for (auto& n : prof.phrase) longest = juce::jmax (longest, n.len);
    hold = juce::jlimit (0.6f, 1.5f, longest);
    if (prof.type == vs::Pad) hold = 1.5f;
    const auto tr = vs::renderNotes (target, { { 0.0f, hold, note, 0.9f } }, kRate, 0.6f);
    std::vector<float> mono (tr.l.size());
    for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * (tr.l[i] + tr.r[i]);
    targetFp = vs::fingerprint (mono, kRate, hold);

    loadDb();
    std::vector<std::vector<float>> seeds;
    if (! learn && ! dbP.empty())
    {
        std::vector<std::pair<float, size_t>> d;
        for (size_t i = 0; i < dbF.size(); ++i) d.push_back ({ vs::fpDistance (targetFp, dbF[i]), i });
        std::sort (d.begin(), d.end());
        for (size_t i = 0; i < juce::jmin<size_t> (6, d.size()); ++i) seeds.push_back (dbP[d[i].second]);
    }
    matcher.start (init, learn ? 600 : 300, (uint32_t) juce::Time::getMillisecondCounter(), seeds, learn ? 1.01f : 0.3f);
    bestSim = startSim = 0.0f;
    if (! learn)
    {
        undoState.reset();
        s.getState (undoState);
    }
    statusText = learn ? u ("Изучаю синт...") : u ("Подбираю ручки...");
    startTimer (1);
    if (onUpdate) onUpdate();
    return true;
}

void SoundMatch::cancel()
{
    if (worker == nullptr) return;
    stopTimer();
    saveDb();
    worker.reset();
    statusText = u ("Остановлено");
    if (onUpdate) onUpdate();
}

void SoundMatch::undo (SynthSlot& s)
{
    if (undoState.getSize() == 0) return;
    s.setState (undoState);
    undoState.reset();
    statusText = u ("Вернул как было");
    if (onUpdate) onUpdate();
}

void SoundMatch::timerCallback()
{
    if (worker == nullptr) { stopTimer(); return; }
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    std::vector<float> c;
    auto& ps = worker->getParameters();
    while (juce::Time::getMillisecondCounterHiRes() - t0 < 45.0)
    {
        if (! matcher.next (c)) { finish(); return; }
        for (int k = 0; k < params.size(); ++k) ps[params[k]]->setValue (c[(size_t) k]);
        const auto r = renderNotes (*worker, { { 0.0f, hold, note, 0.9f } }, kRate, 0.6f);
        std::vector<float> mono (r.l.size());
        for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * (r.l[i] + r.r[i]);
        const auto fp = vs::fingerprint (mono, kRate, hold);
        const float d = vs::fpDistance (targetFp, fp);
        if (matcher.evaluations() == 0) startSim = vs::similarity (d);
        matcher.report (d);
        dbP.push_back (c);
        dbF.push_back (fp);
    }
    bestSim = vs::similarity (matcher.bestDist());
    statusText = (learn ? u ("Изучаю синт: ") : u ("Подбираю: ")) + juce::String (juce::roundToInt (matcher.progress() * 100.0f))
               + "%" + (learn ? juce::String() : u (" · похожесть ") + juce::String (juce::roundToInt (bestSim)) + "%");
    if (onUpdate) onUpdate();
}

void SoundMatch::finish()
{
    stopTimer();
    saveDb();
    bestSim = vs::similarity (matcher.bestDist());
    if (! learn && slot != nullptr && worker != nullptr)
    {
        auto& ps = worker->getParameters();
        const auto& b = matcher.best();
        for (int k = 0; k < params.size(); ++k) ps[params[k]]->setValue (b[(size_t) k]);
        juce::MemoryBlock st;
        worker->getStateInformation (st);
        slot->setState (st);
        statusText = u ("Готово: похожесть ") + juce::String (juce::roundToInt (startSim)) + u ("% → ") + juce::String (juce::roundToInt (bestSim))
                   + u ("%. Ручек подобрано: ") + juce::String (params.size());
    }
    else statusText = u ("Синт изучен: в базе ") + juce::String ((int) dbP.size()) + u (" отпечатков");
    worker.reset();
    if (onUpdate) onUpdate();
}

// ---------------- база отпечатков ----------------
juce::File SoundMatch::dbFile() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Voice Synth").getChildFile ("db")
               .getChildFile (juce::File::createLegalFileName (pluginName) + ".vsdb");
}

void SoundMatch::loadDb()
{
    dbP.clear();
    dbF.clear();
    juce::FileInputStream in (dbFile());
    if (! in.openedOk() || in.readInt() != 0x56534442) return;
    const int np = in.readInt();
    juce::StringArray names;
    for (int i = 0; i < np && ! in.isExhausted(); ++i) names.add (in.readString());
    const int nf = in.readInt(), ne = in.readInt();
    if (names != paramNames || nf <= 0 || nf > 4096 || ne < 0 || ne > kMaxDb) return; // другие ручки — база не подходит
    for (int e = 0; e < ne && ! in.isExhausted(); ++e)
    {
        std::vector<float> p ((size_t) np), f ((size_t) nf);
        for (auto& v : p) v = in.readFloat();
        for (auto& v : f) v = in.readFloat();
        dbP.push_back (std::move (p));
        dbF.push_back (std::move (f));
    }
}

void SoundMatch::saveDb()
{
    if (dbP.empty() || pluginName.isEmpty()) return;
    if (dbP.size() > (size_t) kMaxDb)
    {
        const auto cut = (long) (dbP.size() - (size_t) kMaxDb);
        dbP.erase (dbP.begin(), dbP.begin() + cut);
        dbF.erase (dbF.begin(), dbF.begin() + cut);
    }
    auto f = dbFile();
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    juce::FileOutputStream out (f);
    if (! out.openedOk()) return;
    out.writeInt (0x56534442);
    out.writeInt (paramNames.size());
    for (auto& n : paramNames) out.writeString (n);
    out.writeInt ((int) dbF[0].size());
    out.writeInt ((int) dbP.size());
    for (size_t e = 0; e < dbP.size(); ++e)
    {
        for (auto v : dbP[e]) out.writeFloat (v);
        for (auto v : dbF[e]) out.writeFloat (v);
    }
}
