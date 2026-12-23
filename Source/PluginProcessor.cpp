#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr double kMaxSeconds = 20.0;
juce::String u8str (const char* s) { return juce::String::fromUTF8 (s); }
}

VoiceSynthProcessor::VoiceSynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    addParameter (volume = new juce::AudioParameterFloat (juce::ParameterID { "volume", 1 }, juce::String::fromUTF8 ("Громкость"),
                                                          juce::NormalisableRange<float> (-40.0f, 18.0f, 0.1f), 6.0f,
                                                          juce::AudioParameterFloatAttributes().withLabel ("dB")));
    addParameter (poly = new juce::AudioParameterBool (juce::ParameterID { "poly", 1 }, juce::String::fromUTF8 ("Полифония"), false));
    status = juce::String::fromUTF8 ("Выбери тип и перетащи запись голоса");
}

VoiceSynthProcessor::~VoiceSynthProcessor()
{
    ++generation;
    pool.removeAllJobs (true, 10000);
    if (isRecording()) link.header->armed.store (0);
}

bool VoiceSynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void VoiceSynthProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    work.setSize (2, juce::jmax (samplesPerBlock, 4096));
    engine.prepare (sampleRate);
    hostRate.store (sampleRate);
    slot.prepare (sampleRate, samplesPerBlock);
    extMidi.ensureSize (8192);
    if (audioBundle) engine.setSound (audioBundle->sound);
    gainSmooth = juce::Decibels::decibelsToGain (volume->get(), -40.0f);
}

void VoiceSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    {
        const juce::SpinLock::ScopedTryLockType l (swapLock);
        if (l.isLocked() && hasPending)
        {
            std::swap (pending, audioBundle); // старый звук освободится не в аудиопотоке
            hasPending = false;
            engine.setSound (audioBundle->sound);
            previewNow.store (0);
        }
    }
    engine.setPoly (poly->get());
    if (const int req = previewReq.exchange (-1); req >= 0)
    {
        if (previewNow.load() == PreviewPhrase) previewStopPending = true;
        previewNow.store (req);
        previewPos = 0.0;
    }
    const double outRate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    keyboardState.processNextMidiBuffer (midi, 0, n, true);

    const float target = volume->get() <= -39.9f ? 0.0f : juce::Decibels::decibelsToGain (volume->get());
    const bool stereo = buffer.getNumChannels() > 1;

    // ---- внешний синт (Serum, Pigments...) вместо встроенного движка ----
    if (slot.isActive())
    {
        extMidi.clear();
        extMidi.addEvents (midi, 0, n, 0);
        if (previewStopPending) { extMidi.addEvent (juce::MidiMessage::allNotesOff (1), 0); previewStopPending = false; }
        const int pm = previewNow.load();
        if (pm == PreviewPhrase && audioBundle != nullptr && audioBundle->sound != nullptr)
        {
            const auto a = (juce::int64) previewPos, b = a + n;
            double lastEnd = 0.0;
            for (auto& e : audioBundle->sound->profile.phrase)
            {
                const auto on = (juce::int64) (e.start * outRate), off = (juce::int64) ((e.start + e.len) * outRate);
                if (on >= a && on < b) extMidi.addEvent (juce::MidiMessage::noteOn (1, e.note, juce::jlimit (0.05f, 1.0f, e.vel)), (int) (on - a));
                if (off >= a && off < b) extMidi.addEvent (juce::MidiMessage::noteOff (1, e.note), (int) (off - a));
                lastEnd = juce::jmax (lastEnd, (double) (e.start + e.len));
            }
            previewPos += n;
            if (previewPos > (lastEnd + 2.0) * outRate) previewNow.store (0);
        }
        slot.process (buffer, extMidi, n, getPlayHead());
        if (pm == PreviewOriginal && audioBundle != nullptr)
        {
            const auto& bd = *audioBundle;
            const double step = bd.origRate / outRate;
            for (int i = 0; i < n; ++i)
            {
                const size_t k = (size_t) previewPos;
                if (k + 1 >= bd.orig.size()) { previewNow.store (0); break; }
                const float fr = (float) (previewPos - (double) k);
                const float v = 0.9f * (bd.orig[k] + (bd.orig[k + 1] - bd.orig[k]) * fr);
                for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.addSample (c, i, v);
                previewPos += step;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            gainSmooth += 0.002f * (target - gainSmooth);
            for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.setSample (c, i, buffer.getSample (c, i) * gainSmooth);
        }
        return;
    }
    auto renderRange = [&] (int a, int b)
    {
        while (a < b)
        {
            const int len = juce::jmin (b - a, work.getNumSamples());
            float* L = work.getWritePointer (0);
            float* R = work.getWritePointer (1);
            juce::FloatVectorOperations::clear (L, len);
            juce::FloatVectorOperations::clear (R, len);
            engine.render (L, R, len);
            if (const int pm = previewNow.load(); pm != 0 && audioBundle != nullptr)
            {
                const auto& bd = *audioBundle;
                const bool ph = pm == PreviewPhrase;
                const size_t total = ph ? bd.phrase.l.size() : bd.orig.size();
                const double step = (ph ? bd.phrase.rate : bd.origRate) / outRate;
                for (int i = 0; i < len; ++i)
                {
                    const size_t k = (size_t) previewPos;
                    if (k + 1 >= total) { previewNow.store (0); break; }
                    const float fr = (float) (previewPos - (double) k);
                    if (ph)
                    {
                        L[i] += bd.phrase.l[k] + (bd.phrase.l[k + 1] - bd.phrase.l[k]) * fr;
                        R[i] += bd.phrase.r[k] + (bd.phrase.r[k + 1] - bd.phrase.r[k]) * fr;
                    }
                    else
                    {
                        const float v = 0.9f * (bd.orig[k] + (bd.orig[k + 1] - bd.orig[k]) * fr);
                        L[i] += v;
                        R[i] += v;
                    }
                    previewPos += step;
                }
            }
            float* outL = buffer.getWritePointer (0, a);
            float* outR = stereo ? buffer.getWritePointer (1, a) : nullptr;
            for (int i = 0; i < len; ++i)
            {
                gainSmooth += 0.002f * (target - gainSmooth);
                const float l = std::tanh (L[i] * gainSmooth), r = std::tanh (R[i] * gainSmooth);
                if (outR != nullptr) { outL[i] = l; outR[i] = r; }
                else outL[i] = 0.5f * (l + r);
            }
            a += len;
        }
    };

    int pos = 0;
    for (const auto meta : midi)
    {
        const int sp = juce::jlimit (0, n, meta.samplePosition);
        renderRange (pos, sp);
        pos = sp;
        const auto m = meta.getMessage();
        if (m.isNoteOn()) engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
        else if (m.isPitchWheel()) engine.pitchBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
        else if (m.isSustainPedalOn()) engine.sustainPedal (true);
        else if (m.isSustainPedalOff()) engine.sustainPedal (false);
        else if (m.isAllSoundOff()) engine.allNotesOff (true);
        else if (m.isAllNotesOff()) engine.allNotesOff (false);
    }
    renderRange (pos, n);
}

// ---------------- загрузка и анализ ----------------
void VoiceSynthProcessor::setStatus (const juce::String& s)
{
    const juce::ScopedLock l (dataLock);
    status = s;
}

juce::String VoiceSynthProcessor::getStatus() const { const juce::ScopedLock l (dataLock); return status; }
juce::String VoiceSynthProcessor::getSourceName() const { const juce::ScopedLock l (dataLock); return sourceName; }
std::shared_ptr<const vs::Sound> VoiceSynthProcessor::getSound() const { const juce::ScopedLock l (dataLock); return uiSound; }

void VoiceSynthProcessor::loadFile (const juce::File& f)
{
    ++busy;
    setStatus (juce::String::fromUTF8 ("Загружаю ") + f.getFileName() + "...");
    sendChangeMessage();
    pool.addJob ([this, f]
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate < 8000.0)
        {
            setStatus (juce::String::fromUTF8 ("Не удалось открыть файл. Подходят wav, mp3, flac, ogg, aiff."));
            --busy;
            sendChangeMessage();
            return;
        }
        const int len = (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * kMaxSeconds));
        const int ch = (int) juce::jlimit (1u, 2u, r->numChannels);
        juce::AudioBuffer<float> b (ch, len);
        r->read (&b, 0, len, 0, true, ch > 1);
        std::vector<float> mono ((size_t) len);
        for (int i = 0; i < len; ++i)
        {
            float s = 0.0f;
            for (int c = 0; c < ch; ++c) s += b.getSample (c, i);
            mono[(size_t) i] = s / (float) ch;
        }
        {
            const juce::ScopedLock l (dataLock);
            source = std::move (mono);
            sourceRate = r->sampleRate;
            sourceName = f.getFileName();
        }
        startAnalysis();
        --busy;
        sendChangeMessage();
    });
}

void VoiceSynthProcessor::setSoundType (int t)
{
    t = juce::jlimit (0, (int) vs::NumTypes - 1, t);
    soundType = t;
    *poly = vs::styleFor (t).poly;
    bool has;
    {
        const juce::ScopedLock l (dataLock);
        has = ! source.empty();
    }
    if (has) startAnalysis();
    else sendChangeMessage();
}

void VoiceSynthProcessor::startAnalysis()
{
    const int gen = ++generation;
    ++busy;
    setStatus (juce::String::fromUTF8 ("Анализирую голос..."));
    sendChangeMessage();
    pool.addJob ([this, gen]
    {
        std::vector<float> x;
        double sr;
        {
            const juce::ScopedLock l (dataLock);
            x = source;
            sr = sourceRate;
        }
        if (! x.empty() && gen == generation.load())
        {
            const auto p = vs::analyse (x, sr, soundType.load());
            auto b = std::make_shared<Bundle>();
            b->sound = vs::Sound::build (p);
            if (gen == generation.load()) b->phrase = vs::renderNotes (b->sound, p.phrase, hostRate.load());
            b->orig = std::move (x);
            b->origRate = sr;
            if (gen == generation.load())
                publish (b, juce::String::fromUTF8 (p.summary.c_str())
                              + (p.phrase.empty() ? juce::String() : u8str (" · нот: ") + juce::String ((int) p.phrase.size())));
        }
        --busy;
        sendChangeMessage();
    });
}

void VoiceSynthProcessor::publish (std::shared_ptr<const Bundle> s, const juce::String& st)
{
    {
        const juce::ScopedLock l (dataLock);
        uiSound = s->sound;
        uiBundle = s;
        status = st;
    }
    std::shared_ptr<const Bundle> old;
    {
        const juce::SpinLock::ScopedLockType l (swapLock);
        old = std::move (pending); // освобождаем вне блокировки
        pending = std::move (s);
        hasPending = true;
    }
}

// ---------------- запись с микрофона ----------------
void VoiceSynthProcessor::startRecording()
{
    if (! link.open()) { setStatus (u8str ("Не удалось открыть связь с микрофоном")); sendChangeMessage(); return; }
    link.header->armed.store (0);
    link.header->count.store (0);
    link.header->owner.store (vlink::VoiceSynth);
    link.header->armed.store (1);
    setStatus (u8str ("Запись... пой, потом нажми «Стоп»"));
    sendChangeMessage();
}

bool VoiceSynthProcessor::isRecording() const { return link.header != nullptr && link.header->armed.load() != 0 && link.header->owner.load() == vlink::VoiceSynth; }
float VoiceSynthProcessor::micLevel() const { return link.header != nullptr ? link.header->level.load() : 0.0f; }

double VoiceSynthProcessor::recordedSeconds() const
{
    if (link.header == nullptr) return 0.0;
    return (double) link.available() / link.rate();
}

bool VoiceSynthProcessor::micConnected()
{
    if (! link.open()) return false;
    const auto b = link.header->heartbeat.load();
    const auto now = juce::Time::getMillisecondCounter();
    if (lastBeat < 0) { lastBeat = b; return false; }
    if (b != lastBeat) { lastBeat = b; lastBeatChange = now; }
    return lastBeatChange != 0 && now - lastBeatChange < 700;
}

void VoiceSynthProcessor::stopRecording()
{
    if (! isRecording()) return;
    link.header->armed.store (0);
    const double sr = link.rate();
    const auto cnt = (size_t) link.available();
    std::vector<float> x (link.data, link.data + cnt);
    // обрезать тишину по краям
    float pk = 0.0f;
    for (auto v : x) pk = juce::jmax (pk, std::abs (v));
    if (pk < 0.0003f || x.size() < (size_t) (sr * 0.1))
    {
        setStatus (x.size() < (size_t) (sr * 0.1)
                       ? u8str ("Ничего не записалось: Voice Mic не получил звук (он должен стоять на канале микшера с микрофоном)")
                       : u8str ("Запись тихая (") + juce::String (juce::Decibels::gainToDecibels (pk), 0)
                             + u8str (" дБ): проверь вход микрофона на канале микшера"));
        sendChangeMessage();
        return;
    }
    size_t a = 0, b = x.size();
    while (a < b && std::abs (x[a]) < 0.03f * pk) ++a;
    while (b > a && std::abs (x[b - 1]) < 0.03f * pk) --b;
    const size_t padN = (size_t) (sr * 0.05);
    a = a > padN ? a - padN : 0;
    b = juce::jmin (x.size(), b + padN);
    std::vector<float> trimmed (x.begin() + (long) a, x.begin() + (long) b);
    if (trimmed.size() > (size_t) (sr * kMaxSeconds)) trimmed.resize ((size_t) (sr * kMaxSeconds));
    {
        const juce::ScopedLock l (dataLock);
        source = std::move (trimmed);
        sourceRate = sr;
        sourceName = u8str ("Запись с микрофона");
    }
    startAnalysis();
}

bool VoiceSynthProcessor::startMatch (bool learnOnly, juce::String& error)
{
    return match.start (learnOnly, slot, getSound(), error);
}

void VoiceSynthProcessor::clearRecording()
{
    ++generation; // отменить идущий анализ
    {
        const juce::ScopedLock l (dataLock);
        source.clear();
        sourceName.clear();
    }
    publish (std::make_shared<Bundle>(), juce::String::fromUTF8 ("Запись удалена. Нажми «Записать голос» или перетащи файл"));
    sendChangeMessage();
}

// ---------------- экспорт WAV ----------------
juce::File VoiceSynthProcessor::exportFolder()
{
    auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Voice Synth");
    d.createDirectory();
    return d;
}

juce::File VoiceSynthProcessor::exportWav (int what)
{
    std::shared_ptr<const Bundle> b;
    {
        const juce::ScopedLock l (dataLock);
        b = uiBundle;
    }
    if (b == nullptr || b->sound == nullptr || ! b->sound->profile.valid) return {};
    const auto& prof = b->sound->profile;
    const bool drums = prof.type == vs::Drums;
    std::vector<vs::NoteEv> notes;
    juce::String part;
    switch (what)
    {
        case 0: notes = prof.phrase; part = drums ? u8str ("бит") : u8str ("фраза"); break;
        case 1: notes = { { 0.0f, 1.5f, 60, 0.9f } }; part = u8str ("нота_C5"); break;
        case 2: notes = { { 0.0f, 0.2f, 36, 1.0f } }; part = u8str ("бочка"); break;
        case 3: notes = { { 0.0f, 0.2f, 38, 1.0f } }; part = u8str ("малый"); break;
        default: notes = { { 0.0f, 0.2f, 42, 1.0f } }; part = u8str ("хэт"); break;
    }
    if (notes.empty()) return {};
    vs::Rendered r;
    juce::String extName;
    if (slot.isActive())
    {
        juce::String err;
        if (auto copy = SoundMatch::makeCopy (slot, 44100.0, err))
        {
            r = SoundMatch::renderNotes (*copy, notes, 44100.0, 2.0f);
            extName = juce::File::createLegalFileName (slot.getName()) + "_";
            // обрезать тишину в хвосте
            size_t last = r.l.size();
            while (last > 0 && std::abs (r.l[last - 1]) < 1e-4f && std::abs (r.r[last - 1]) < 1e-4f) --last;
            r.l.resize (last);
            r.r.resize (last);
        }
    }
    else r = vs::renderNotes (b->sound, notes, 44100.0, drums ? 0.5f : 1.5f);
    if (r.l.empty()) return {};
    const auto bytes = vs::wavBytes (r);
    const auto name = extName + u8str (vs::typeName (prof.type)) + "_" + part + "_" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".wav";
    auto f = exportFolder().getChildFile (name.replaceCharacter (' ', '_'));
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (! os.openedOk()) return {};
    os.write (bytes.data(), bytes.size());
    os.flush();
    return f;
}

// ---------------- состояние проекта ----------------
void VoiceSynthProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement x ("VoiceSynth");
    x.setAttribute ("version", 1);
    x.setAttribute ("type", soundType.load());
    x.setAttribute ("dark", darkTheme);
    x.setAttribute ("volume", (double) volume->get());
    x.setAttribute ("poly", poly->get());
    if (auto ext = slot.saveState ("EXTSYNTH")) x.addChildElement (ext.release());
    {
        const juce::ScopedLock l (dataLock);
        if (! source.empty())
        {
            x.setAttribute ("name", sourceName);
            x.setAttribute ("rate", sourceRate);
            juce::MemoryOutputStream mo;
            {
                juce::GZIPCompressorOutputStream gz (mo, 9);
                for (float v : source)
                {
                    const auto s = (juce::int16) juce::jlimit (-32767, 32767, (int) std::lround (v * 32767.0f));
                    gz.writeShort (s);
                }
            }
            x.createNewChildElement ("audio")->addTextElement (mo.getMemoryBlock().toBase64Encoding());
        }
    }
    copyXmlToBinary (x, dest);
}

void VoiceSynthProcessor::setStateInformation (const void* data, int size)
{
    auto x = getXmlFromBinary (data, size);
    if (x == nullptr || ! x->hasTagName ("VoiceSynth")) return;
    soundType = juce::jlimit (0, (int) vs::NumTypes - 1, x->getIntAttribute ("type", vs::Lead));
    darkTheme = x->getBoolAttribute ("dark", false);
    *volume = (float) x->getDoubleAttribute ("volume", 6.0);
    *poly = x->getBoolAttribute ("poly", false);
    if (auto* ext = x->getChildByName ("EXTSYNTH")) slot.restoreState (*ext);
    if (auto* a = x->getChildByName ("audio"))
    {
        juce::MemoryBlock packed;
        if (packed.fromBase64Encoding (a->getAllSubText()))
        {
            juce::MemoryInputStream mis (packed, false);
            juce::GZIPDecompressorInputStream gz (mis);
            std::vector<float> s;
            // запись не бывает длиннее 20 секунд: маленький архив не сможет развернуться на всю память
            const size_t most = (size_t) (kMaxSeconds * 192000.0);
            while (! gz.isExhausted() && s.size() < most)
            {
                const auto v = gz.readShort();
                s.push_back ((float) v / 32767.0f);
            }
            if (! s.empty())
            {
                {
                    const juce::ScopedLock l (dataLock);
                    source = std::move (s);
                    sourceRate = juce::jlimit (8000.0, 192000.0, x->getDoubleAttribute ("rate", 44100.0));
                    sourceName = x->getStringAttribute ("name");
                }
                startAnalysis();
                return;
            }
        }
    }
    sendChangeMessage();
}

juce::AudioProcessorEditor* VoiceSynthProcessor::createEditor() { return new VoiceSynthEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VoiceSynthProcessor(); }
