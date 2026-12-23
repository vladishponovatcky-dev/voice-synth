#include "SynthHost.h"

// ================= Список синтов =================
SynthLibrary* SynthLibrary::instance = nullptr;

SynthLibrary& SynthLibrary::get()
{
    if (instance == nullptr) instance = new SynthLibrary();   // удаляется при выгрузке JUCE (DeletedAtShutdown)
    return *instance;
}

SynthLibrary::~SynthLibrary()
{
    stopTimer();
    scanner.reset();
    if (instance == this) instance = nullptr;
}

SynthLibrary::SynthLibrary()
{
   #if JUCE_PLUGINHOST_VST3
    fm.addFormat (new juce::VST3PluginFormat());
   #endif
    auto f = listFile();
    // список уже найденных Melody Helper синтов — чтобы не сканировать заново
    const auto mh = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Melody Helper").getChildFile ("synths.xml");
    if (! f.existsAsFile() && mh.existsAsFile()) f = mh;
    if (auto xml = juce::XmlDocument::parse (f)) list.recreateFromXml (*xml);
}

juce::File SynthLibrary::listFile() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Voice Synth").getChildFile ("synths.xml");
}

bool SynthLibrary::findInstalled (const juce::PluginDescription& wanted, juce::PluginDescription& found) const
{
    const auto types = list.getTypes();
    for (auto& t : types)
        if (t.isDuplicateOf (wanted)) { found = t; return true; }
    // тот же синт, но установлен в другую папку
    for (auto& t : types)
        if (t.pluginFormatName == wanted.pluginFormatName && t.name == wanted.name && t.manufacturerName == wanted.manufacturerName
            && ((t.uniqueId != 0 && t.uniqueId == wanted.uniqueId) || (t.deprecatedUid != 0 && t.deprecatedUid == wanted.deprecatedUid)))
        { found = t; return true; }
    const auto path = wanted.fileOrIdentifier;
    if (! juce::File::isAbsolutePath (path) || path.contains ("..")) return false;
    const juce::File file (path);
    for (auto* f : fm.getFormats())
        if (f->getName() == wanted.pluginFormatName)
        {
            const auto folders = f->getDefaultLocationsToSearch();
            for (int i = 0; i < folders.getNumPaths(); ++i)
                if (file.exists() && file.isAChildOf (folders[i])) { found = wanted; return true; }
        }
    return false;
}

juce::File SynthLibrary::pedalFile() const { return listFile().getSiblingFile ("scan_in_progress.txt"); }

void SynthLibrary::save()
{
    listFile().getParentDirectory().createDirectory();
    if (auto xml = list.createXml()) xml->writeTo (listFile());
}

juce::Array<juce::PluginDescription> SynthLibrary::instruments() const
{
    juce::Array<juce::PluginDescription> out;
    for (auto& d : list.getTypes())
        if (d.isInstrument && ! d.name.containsIgnoreCase ("Melody Helper") && ! d.name.containsIgnoreCase ("Voice Mic") && ! d.name.containsIgnoreCase ("Voice Synth"))
            out.add (d);
    std::sort (out.begin(), out.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
    {
        return a.manufacturerName.compareIgnoreCase (b.manufacturerName) != 0 ? a.manufacturerName.compareIgnoreCase (b.manufacturerName) < 0
                                                                               : a.name.compareIgnoreCase (b.name) < 0;
    });
    return out;
}

void SynthLibrary::startScan (std::function<void()> onDone)
{
    if (onDone) doneCallbacks.push_back (std::move (onDone));
    if (scanner != nullptr) return;
    juce::AudioPluginFormat* vst3 = nullptr;
    for (auto* f : fm.getFormats()) if (f->getName() == "VST3") vst3 = f;
    if (vst3 == nullptr)
    {
        for (auto& cb : doneCallbacks) cb();
        doneCallbacks.clear();
        return;
    }
    listFile().getParentDirectory().createDirectory();
    // pedalFile: если синт уронит сканирование, в следующий раз он будет пропущен
    scanner = std::make_unique<juce::PluginDirectoryScanner> (list, *vst3, vst3->getDefaultLocationsToSearch(), true, pedalFile(), false);
    scanProgress = 0.0f;
    startTimer (20);
}

void SynthLibrary::timerCallback()
{
    if (scanner == nullptr) { stopTimer(); return; }
    juce::String next;
    const bool more = scanner->scanNextFile (true, next);
    scanningName = next;
    scanProgress = scanner->getProgress();
    if (! more)
    {
        stopTimer();
        scanner.reset();
        scanningName.clear();
        save();
        auto cbs = std::move (doneCallbacks);
        doneCallbacks.clear();
        for (auto& cb : cbs) cb();
    }
}

// ================= Слот =================
SynthSlot::~SynthSlot()
{
    alive.reset();
    const juce::ScopedLock sl (lock);
    active = false;
    inst.reset();
}

void SynthSlot::prepare (double sampleRate, int blockSize)
{
    sr = sampleRate; bs = blockSize;
    const juce::ScopedLock sl (lock);
    if (inst != nullptr)
    {
        inst->releaseResources();
        inst->setRateAndBufferSizeDetails (sr, bs);
        inst->prepareToPlay (sr, bs);
        tmp.setSize (juce::jmax (2, inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels()), bs * 2);
    }
    midiCopy.ensureSize (4096);
}

void SynthSlot::process (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, int numSamples, juce::AudioPlayHead* head)
{
    if (! active.load()) return;
    const juce::ScopedTryLock sl (lock);
    if (! sl.isLocked() || inst == nullptr) return;
    if (tmp.getNumSamples() < numSamples) return;   // хост дал блок больше обещанного — пропускаем
    juce::AudioBuffer<float> view (tmp.getArrayOfWritePointers(), tmp.getNumChannels(), numSamples);
    view.clear();
    midiCopy.clear();
    // все ноты — на 1-й канал: многие синты слушают только его
    for (const auto meta : midi)
    {
        auto m = meta.getMessage();
        if (m.getChannel() > 0) m.setChannel (1);
        midiCopy.addEvent (m, meta.samplePosition);
    }
    inst->setPlayHead (head);
    inst->processBlock (view, midiCopy);
    const int outs = juce::jmin (2, inst->getTotalNumOutputChannels());
    if (outs <= 0) return;
    for (int ch = 0; ch < out.getNumChannels(); ++ch)
        out.addFrom (ch, 0, view, juce::jmin (ch, outs - 1), 0, numSamples);
}

void SynthSlot::install (std::unique_ptr<juce::AudioPluginInstance> p, const juce::MemoryBlock* state, const juce::PluginDescription* d)
{
    if (d != nullptr) desc = *d;
    if (p != nullptr)
    {
        p->enableAllBuses();
        p->setRateAndBufferSizeDetails (sr, bs);
        p->prepareToPlay (sr, bs);
        if (state != nullptr && state->getSize() > 0) p->setStateInformation (state->getData(), (int) state->getSize());
    }
    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock sl (lock);
        active = false;
        old = std::move (inst);
        inst = std::move (p);
        if (inst != nullptr)
        {
            waiting.reset();
            tmp.setSize (juce::jmax (2, inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels()), juce::jmax (bs * 2, 4096));
            name = inst->getName();
            active = true;
        }
        else name.clear();
    }
    old.reset();   // удаляем вне аудиопотока
    if (onChanged) onChanged();
}

void SynthSlot::load (const juce::PluginDescription& d, std::function<void (const juce::String&)> done)
{
    if (beforeUnload) beforeUnload();
    auto& fm = SynthLibrary::get().formats();
    std::weak_ptr<bool> w = alive;
    fm.createPluginInstanceAsync (d, sr, bs, [this, w, done, d] (std::unique_ptr<juce::AudioPluginInstance> p, const juce::String& err)
    {
        if (w.expired()) return;
        if (p == nullptr) { if (done) done (err.isEmpty() ? juce::String::fromUTF8 ("не удалось загрузить") : err); return; }
        install (std::move (p), nullptr, &d);
        if (done) done ({});
    });
}

void SynthSlot::setState (const juce::MemoryBlock& mb)
{
    const juce::ScopedLock sl (lock);
    if (inst != nullptr && mb.getSize() > 0) inst->setStateInformation (mb.getData(), (int) mb.getSize());
}

void SynthSlot::getState (juce::MemoryBlock& mb)
{
    const juce::ScopedLock sl (lock);
    if (inst != nullptr) inst->getStateInformation (mb);
}

void SynthSlot::unload()
{
    if (beforeUnload) beforeUnload();
    {
        const juce::ScopedLock sl (lock);
        waiting.reset();
    }
    install (nullptr, nullptr);
}

std::unique_ptr<juce::XmlElement> SynthSlot::saveState (const juce::String& tag)
{
    const juce::ScopedLock sl (lock);
    if (inst == nullptr) return waiting != nullptr ? std::make_unique<juce::XmlElement> (*waiting) : nullptr;
    auto e = std::make_unique<juce::XmlElement> (tag);
    e->addChildElement ((desc.fileOrIdentifier.isNotEmpty() ? desc : inst->getPluginDescription()).createXml().release());
    juce::MemoryBlock mb;
    inst->getStateInformation (mb);
    e->setAttribute ("state", mb.toBase64Encoding());
    return e;
}

void SynthSlot::restoreState (const juce::XmlElement& e)
{
    juce::PluginDescription d;
    auto* dx = e.getChildByName ("PLUGIN");
    if (dx == nullptr || ! d.loadFromXml (*dx)) return;
    auto state = std::make_shared<juce::MemoryBlock>();
    state->fromBase64Encoding (e.getStringAttribute ("state"));
    {
        // пока синт не загрузился (или если его нет на компьютере), его настройки остаются в проекте
        const juce::ScopedLock sl (lock);
        waiting = std::make_unique<juce::XmlElement> (e);
    }
    std::weak_ptr<bool> w = alive;
    auto doLoad = [this, w, d, state]
    {
        if (w.expired()) return;
        if (beforeUnload) beforeUnload();
        juce::PluginDescription local;
        const bool allowed = SynthLibrary::get().findInstalled (d, local);
        juce::String err;
        std::unique_ptr<juce::AudioPluginInstance> p;
        if (allowed) p = SynthLibrary::get().formats().createPluginInstance (local, sr, bs, err);
        install (std::move (p), state.get(), &local);
        if (! allowed && juce::File::isAbsolutePath (d.fileOrIdentifier))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("Синт из проекта не запущен"),
                juce::String::fromUTF8 ("Проект просит запустить «") + d.name.substring (0, 80) + juce::String::fromUTF8 ("» из файла\n") + d.fileOrIdentifier.substring (0, 200)
                + juce::String::fromUTF8 ("\n\nСреди синтов, найденных на этом компьютере, его нет. Если это твой синт, нажми «Найти установленные синты» "
                                          "и открой проект ещё раз. Настройки синта в проекте сохранены."));
    };
    if (juce::MessageManager::getInstance()->isThisTheMessageThread()) doLoad();
    else juce::MessageManager::callAsync (doLoad);
}

// ================= Окно синта =================
SynthWindow::SynthWindow (juce::AudioPluginInstance& p, std::function<void()> onClose)
    : juce::DocumentWindow (p.getName(), juce::Colour (0xff22252b), juce::DocumentWindow::minimiseButton | juce::DocumentWindow::closeButton),
      closeFn (std::move (onClose))
{
    setUsingNativeTitleBar (true);
    if (auto* ed = p.createEditorIfNeeded()) setContentOwned (ed, true);
    else
    {
        auto* gen = new juce::GenericAudioProcessorEditor (p);
        gen->setSize (500, 400);
        setContentOwned (gen, true);
    }
    // обычное окно: не «поверх всех», можно свернуть и закрыть; заголовок всегда на экране
    setAlwaysOnTop (false);
    setResizable (false, false);
    auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                    ? juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea
                    : juce::Rectangle<int> (0, 0, 1280, 720);
    auto b = getBounds().withCentre (area.getCentre());
    b.setX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - b.getWidth()), b.getX()));
    b.setY (juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - b.getHeight()), b.getY()));
    setBounds (b);
    setVisible (true);
    toFront (true);
}
