#include "Device.h"
#include "Effects.h"
#include "Instruments.h"
#include "Celtic.h"
#include "Soundscapes.h"
#include "Ambience.h"
#include "Voidtide.h"
#include "Mastering.h"
#include "Ravenstring.h"
#include "Ivorygrave.h"
#include "Guitar.h"
#include "UserPresets.h"

namespace Devices
{
//==============================================================================
juce::AudioProcessor::BusesProperties Device::busesFor (const Info& i)
{
    const auto stereo = juce::AudioChannelSet::stereo();
    auto buses = BusesProperties().withOutput ("Output", stereo, true);
    if (! i.instrument)   buses = buses.withInput ("Input", stereo, true);
    if (i.sidechain)      buses = buses.withInput ("Sidechain", stereo, true);
    return buses;
}

bool Device::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto stereo = juce::AudioChannelSet::stereo();
    if (layout.getMainOutputChannelSet() != stereo)
        return false;
    if (info.instrument)
        return true;
    if (layout.getMainInputChannelSet() != stereo)
        return false;
    for (int i = 1; i < layout.inputBuses.size(); ++i)
        if (auto& set = layout.inputBuses.getReference (i); ! set.isDisabled() && set != stereo)
            return false;
    return true;
}

void Device::fillInPluginDescription (juce::PluginDescription& d) const   { d = describe (info); }

//==============================================================================
void Device::add (juce::RangedAudioParameter* p)
{
    if (sections.empty())
        section ({});
    sections.back().parameters.push_back (p);
    byId[p->paramID] = p;
    addHostedParameter (std::unique_ptr<HostedParameter> (p));
}

static juce::String textFor (float v, int unit)
{
    auto number = [] (float x, int decimals)
    {
        if (decimals == 0) return juce::String (juce::roundToInt (x));   // String (x, 0) would show them all
        return juce::String (std::abs (x) < 0.5f * std::pow (10.0f, (float) -decimals) ? 0.0f : x, decimals);
    };
    switch (unit)
    {
        case 1:  return number (v, 1) + " dB";
        case 2:  return v >= 1000.0f ? number (v / 1000.0f, 2) + " kHz" : number (v, 0) + " Hz";
        case 3:  return v >= 1000.0f ? number (v / 1000.0f, 2) + " s" : number (v, v < 10.0f ? 1 : 0) + " ms";
        case 4:  return number (v, 0) + " %";
        case 5:  return number (v, 0) + " st";
        case 6:  return number (v, 0) + " ct";
        case 7:  return number (v, 1) + ":1";
        case 8:  return number (v, 2) + " s";
        case 9:  return number (v, 0);
        case 10: return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 4);   // C4 is middle C, as in the piano roll
        case 11: return number (v, 2) + " Hz";
        case 12: return number (v, 1) + " LUFS";
        default: return number (v, 2);
    }
}

static float valueFrom (const juce::String& text, int unit)
{
    const auto t = text.trim().toLowerCase();
    const float v = t.getFloatValue();
    if (unit == 10 && t.isNotEmpty() && juce::CharacterFunctions::isLetter (t[0]))
    {
        // A note name: letter, then sharps or flats, then the octave.
        const int letter = juce::String ("c d ef g a b").indexOfChar (t[0]);
        if (letter < 0)
            return 60.0f;
        int at = 1, shift = 0;
        for (; t[at] == '#' || t[at] == 'b'; ++at)
            shift += t[at] == '#' ? 1 : -1;
        const auto octave = t.substring (at).trim();
        return (float) juce::jlimit (0, 127, letter + shift + 12 * ((octave.isEmpty() ? 4 : octave.getIntValue()) + 1));
    }
    if (unit == 2 && t.contains ("k"))                              return v * 1000.0f;
    if (unit == 3 && t.endsWith ("s") && ! t.endsWith ("ms"))       return v * 1000.0f;
    return v;
}

juce::AudioParameterFloat& Device::knob (const char* id, const char* name, float min, float max, float def, Unit unit, float centre)
{
    juce::NormalisableRange<float> range (min, max);
    if (centre > min && centre < max)
        range.setSkewForCentre (centre);

    if (unit == Unit::count || unit == Unit::note)
        range.interval = 1.0f;

    const int u = (int) unit;
    auto* p = new juce::AudioParameterFloat (juce::ParameterID (id, 1), name, range, def,
                                             juce::AudioParameterFloatAttributes()
                                                 .withStringFromValueFunction ([u] (float v, int) { return textFor (v, u); })
                                                 .withValueFromStringFunction ([u] (const juce::String& t) { return valueFrom (t, u); }));
    add (p);
    return *p;
}

juce::AudioParameterChoice& Device::choice (const char* id, const char* name, juce::StringArray items, int def)
{
    auto* p = new juce::AudioParameterChoice (juce::ParameterID (id, 1), name, std::move (items), def);
    add (p);
    return *p;
}

juce::AudioParameterBool& Device::toggle (const char* id, const char* name, bool def)
{
    auto* p = new juce::AudioParameterBool (juce::ParameterID (id, 1), name, def);
    add (p);
    return *p;
}

//==============================================================================
int Device::getNumPrograms()   { return 1 + (int) presets.size() + UserPresets::count (info.id); }

int Device::getCurrentProgram()
{
    if (ownPreset.isEmpty()) return program;
    const int i = UserPresets::indexOf (info.id, ownPreset);
    return i >= 0 ? 1 + (int) presets.size() + i : 0;   // 0: it was deleted, the settings stay
}

void Device::setCurrentProgram (int index)
{
    if (const int own = index - 1 - (int) presets.size(); own >= 0)
    {
        if (const auto settings = UserPresets::settingsOf (info.id, own))
        {
            apply (*settings);
            setPresetName (UserPresets::nameOf (info.id, own));
        }
        return;
    }
    if (index < 0)
        return;

    program = index;
    ownPreset.clear();
    std::map<juce::String, float> values;
    if (index > 0)
        for (auto& [id, value] : presets[(size_t) index - 1].values)
            values[id] = value;

    for (auto& [id, p] : byId)
    {
        if (id == "view") continue;   // from where you listen is not part of a sound
        const auto v = values.find (id);
        p->setValueNotifyingHost (v != values.end() ? p->convertTo0to1 (v->second) : p->getDefaultValue());
    }
}

const juce::String Device::getProgramName (int index)
{
    if (index == 0)
        return "Default";
    if (juce::isPositiveAndBelow (index - 1, (int) presets.size()))
        return presets[(size_t) index - 1].name;
    return UserPresets::nameOf (info.id, index - 1 - (int) presets.size());
}

std::unique_ptr<juce::XmlElement> Device::getSettings() const
{
    auto xml = std::make_unique<juce::XmlElement> ("AERIONDEVICE");
    xml->setAttribute ("id", info.id);
    for (auto& [id, p] : byId)
        xml->setAttribute ("p_" + id, (double) p->convertFrom0to1 (p->getValue()));
    saveExtra (*xml);
    return xml;
}

void Device::getStateInformation (juce::MemoryBlock& block)
{
    const auto xml = getSettings();
    xml->setAttribute ("program", program);
    if (ownPreset.isNotEmpty()) xml->setAttribute ("preset", ownPreset);
    saveSong (*xml);
    copyXmlToBinary (*xml, block);
}

void Device::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("AERIONDEVICE") || xml->getStringAttribute ("id") != info.id)
        return;

    program = juce::jlimit (0, (int) presets.size(), xml->getIntAttribute ("program"));
    ownPreset = xml->getStringAttribute ("preset");
    apply (*xml);
    loadSong (*xml);
}

void Device::apply (const juce::XmlElement& settings)
{
    for (auto& [id, p] : byId)
    {
        // A setting added in a later version keeps its default. Whatever is
        // in the file is kept within the range.
        const double v = settings.getDoubleAttribute ("p_" + id, p->convertFrom0to1 (p->getDefaultValue()));
        p->setValueNotifyingHost (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, p->convertTo0to1 ((float) v)) : p->getDefaultValue());
    }
    loadExtra (settings);
}

void Device::readPlayHead()
{
    songBpm = 120.0; songPpq = 0.0; songPlaying = false;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            songBpm     = juce::jlimit (20.0, 999.0, pos->getBpm().orFallback (120.0));
            if (pos->getBpm()) hostBpm.store (songBpm, std::memory_order_relaxed);
            songPpq     = pos->getPpqPosition().orFallback (0.0);
            songPlaying = pos->getIsPlaying();
        }
}

void Device::receive (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        noteHits[(size_t) m.getNoteNumber()].fetch_add (1, std::memory_order_relaxed);
        noteDown[(size_t) m.getNoteNumber()].store (true, std::memory_order_relaxed);
    }
    else if (m.isNoteOff())
        noteDown[(size_t) m.getNoteNumber()].store (false, std::memory_order_relaxed);
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        for (auto& d : noteDown) d.store (false, std::memory_order_relaxed);
    handleMidi (m);
}

void Device::writeScope (const float* l, const float* r, int n)
{
    int pos = scopePos.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        scope[(size_t) pos].store (0.5f * (l[i] + r[i]), std::memory_order_relaxed);
        scopeSide[(size_t) pos].store (0.5f * (l[i] - r[i]), std::memory_order_relaxed);
        pos = (pos + 1) & (kScopeSize - 1);
    }
    scopePos.store (pos, std::memory_order_release);
}

void Device::playLoop (std::shared_ptr<const Loop> l)
{
    {
        const juce::SpinLock::ScopedLockType sl (loopLock);
        std::swap (loop, l);
        loopChanged = true;
    }
    // The old one is freed here, not on the audio thread.
}

/** Plays what is due in the next `n` samples. Audio thread. */
void Device::runLoop (int n)
{
    const juce::SpinLock::ScopedTryLockType sl (loopLock);
    if (! sl.isLocked()) return;
    auto release = [this] { for (size_t i = 0; i < loopHeld.size(); ++i) if (std::exchange (loopHeld[i], false)) receive (juce::MidiMessage::noteOff (1, (int) i)); };
    if (std::exchange (loopChanged, false)) { release(); loopAt = 0; loopNext = 0; }
    if (loop == nullptr || loop->events.empty() || loop->beats <= 0) { loopBeat.store (-1.0, std::memory_order_relaxed); return; }

    for (; loopNext < loop->events.size() && loop->events[loopNext].beat <= loopAt; ++loopNext)
    {
        const auto& e = loop->events[loopNext];
        loopHeld[(size_t) (e.note & 127)] = e.velocity > 0;
        receive (e.velocity > 0 ? juce::MidiMessage::noteOn (1, e.note & 127, e.velocity) : juce::MidiMessage::noteOff (1, e.note & 127));
    }
    loopBeat.store (loopAt, std::memory_order_relaxed);
    loopAt += n * loop->bpm / (60.0 * rate);
    if (loopAt >= loop->beats) { release(); loopAt -= loop->beats; loopNext = 0; }
}

void Device::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || total <= 0)
        return;

    readPlayHead();
    if (info.instrument)
        buffer.clear();   // before asking for pointers: JUCE remembers a cleared buffer as silent
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    static constexpr float silence[kRun] = {};
    const bool side = info.sidechain && buffer.getNumChannels() >= 4;
    const auto* sl = side ? buffer.getReadPointer (2) : nullptr;
    const auto* sr = side ? buffer.getReadPointer (3) : nullptr;

    if (scopeShowsInput)
        writeScope (l, r, total);

    if (info.instrument)
    {
        const auto waiting = auditionFifo.read (auditionFifo.getNumReady());
        waiting.forEach ([&] (int i)
        {
            const auto [note, velocity] = auditions[(size_t) i];
            if (note >= kPitchWheel)
                receive (note == kPitchWheel ? juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + (int) (velocity * 8191.0f)))
                                             : juce::MidiMessage::controllerEvent (1, 1, juce::jlimit (0, 127, (int) (velocity * 127.0f))));
            else
            receive (velocity > 0 ? juce::MidiMessage::noteOn (1, note, velocity) : juce::MidiMessage::noteOff (1, note));
        });
    }

    auto event = midi.cbegin();
    for (int at = 0; at < total;)
    {
        int n = juce::jmin (kRun, total - at);
        if (info.instrument)
        {
            for (; event != midi.cend() && (*event).samplePosition <= at; ++event)
                receive ((*event).getMessage());
            if (event != midi.cend())
                n = juce::jmin (n, (*event).samplePosition - at);
            runLoop (n);
        }

        auto peak = [&] { float p = 0; for (int i = at; i < at + n; ++i) p = juce::jmax (p, std::abs (l[i]), std::abs (r[i])); return p; };
        if (! info.instrument) peakIn = juce::jmax (peakIn, peak());
        process (l + at, r + at, side ? sl + at : silence, side ? sr + at : silence, n);
        peakOut = juce::jmax (peakOut, peak());
        if ((momentCount += n) >= (int) rate / kMomentsPerSecond)
        {
            const int m = momentPos.load (std::memory_order_relaxed);
            moments[(size_t) m].in.store (peakIn, std::memory_order_relaxed);
            moments[(size_t) m].out.store (peakOut, std::memory_order_relaxed);
            moments[(size_t) m].reduction.store (gainReductionDb.load (std::memory_order_relaxed), std::memory_order_relaxed);
            momentPos.store ((m + 1) & (kMoments - 1), std::memory_order_release);
            peakIn = peakOut = 0; momentCount = 0;
        }
        at += n;
        songPpq += n * songBpm / (60.0 * rate);
    }

    for (; info.instrument && event != midi.cend(); ++event)   // at or past the end
        receive ((*event).getMessage());

    // One bad sample would stay in every filter and delay after it.
    for (auto* channel : { l, r })
        for (int i = 0; i < total; ++i)
            if (! std::isfinite (channel[i]))
            {
                buffer.clear();
                clear();
                return;
            }

    if (! scopeShowsInput)
        writeScope (l, r, total);
}

//==============================================================================
static const struct { const char* name; double beats; } kSync[] = {
    { "1/32", 0.125 }, { "1/16T", 1.0 / 6.0 }, { "1/16", 0.25 }, { "1/16D", 0.375 }, { "1/8T", 1.0 / 3.0 }, { "1/8", 0.5 },
    { "1/8D", 0.75 },  { "1/4T", 2.0 / 3.0 },  { "1/4", 1.0 },   { "1/4D", 1.5 },    { "1/2", 2.0 },         { "1 bar", 4.0 }
};

juce::StringArray syncNames()
{
    juce::StringArray names;
    for (auto& s : kSync) names.add (s.name);
    return names;
}

double syncBeats (int index)   { return kSync[juce::jlimit (0, (int) std::size (kSync) - 1, index)].beats; }

//==============================================================================
namespace
{
    struct Entry { Device::Info info; std::unique_ptr<Device> (*make)(); };

    template <typename T> Entry entry()   { return { T::describeDevice(), [] () -> std::unique_ptr<Device> { return std::make_unique<T>(); } }; }

    const std::vector<Entry>& entries()
    {
        static const std::vector<Entry> list { entry<Equaliser>(), entry<Compressor>(), entry<Gate>(), entry<DeEsser>(), entry<Limiter>(),
                                               entry<Saturator>(), entry<Delay>(), entry<Reverb>(), entry<Modulation>(), entry<Pump>(),
                                               entry<Utility>(), entry<Synth>(), entry<Sampler>(), entry<Drums>(), entry<Amp>(), entry<Tuner>(), entry<Bass>(), entry<Celtic>(), entry<Soundscapes>(), entry<Ambience>(), entry<Ravenstring>(), entry<Ivorygrave>(), entry<Voidtide>(), entry<Mastering>() };
        return list;
    }

    /** Offers the devices to JUCE and Tracktion as if they were a plugin format. */
    class DeviceFormat final : public juce::AudioPluginFormat
    {
    public:
        juce::String getName() const override                                     { return kFormatName; }
        void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& found, const juce::String& id) override
        {
            for (auto& i : all())
                if (describe (i).fileOrIdentifier == id)
                    found.add (new juce::PluginDescription (describe (i)));
        }
        bool fileMightContainThisPluginType (const juce::String& id) override     { return id.startsWith ("aerion:"); }
        juce::String getNameOfPluginFromIdentifier (const juce::String& id) override
        {
            for (auto& i : all())
                if (describe (i).fileOrIdentifier == id)
                    return i.name;
            return id;
        }
        bool pluginNeedsRescanning (const juce::PluginDescription&) override      { return false; }
        bool doesPluginStillExist (const juce::PluginDescription& d) override     { return getNameOfPluginFromIdentifier (d.fileOrIdentifier) != d.fileOrIdentifier; }
        bool canScanForPlugins() const override                                   { return false; }
        bool isTrivialToScan() const override                                     { return true; }
        juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override   { return {}; }
        juce::FileSearchPath getDefaultLocationsToSearch() override               { return {}; }
        bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override   { return false; }

    private:
        void createPluginInstance (const juce::PluginDescription& d, double sampleRate, int blockSize, PluginCreationCallback done) override
        {
            if (auto device = create (d.fileOrIdentifier.fromFirstOccurrenceOf ("aerion:", false, false)))
            {
                device->setRateAndBufferSizeDetails (sampleRate, blockSize);
                done (std::move (device), {});
            }
            else
            {
                done (nullptr, "This version of Aerion does not have the plugin " + d.name.quoted());
            }
        }
    };
}

const std::vector<Device::Info>& all()
{
    static const std::vector<Device::Info> infos = []
    {
        std::vector<Device::Info> v;
        for (auto& e : entries()) v.push_back (e.info);
        return v;
    }();
    return infos;
}

std::unique_ptr<Device> create (const juce::String& id)
{
    for (auto& e : entries())
        if (id == e.info.id)
            return e.make();
    return {};
}

juce::PluginDescription describe (const Device::Info& i)
{
    juce::PluginDescription d;
    d.name = i.name;
    d.descriptiveName = i.fullName();
    d.pluginFormatName  = kFormatName;
    d.manufacturerName  = "Aetheris Suite";
    d.category          = i.category;
    d.version           = "1";
    d.fileOrIdentifier  = juce::String ("aerion:") + i.id;
    d.uniqueId = d.deprecatedUid = d.fileOrIdentifier.hashCode();
    d.isInstrument      = i.instrument;
    d.numInputChannels  = i.instrument ? 0 : i.sidechain ? 4 : 2;
    d.numOutputChannels = 2;
    return d;
}

void registerFormat (juce::AudioPluginFormatManager& formats)
{
    for (auto* f : formats.getFormats())
        if (f->getName() == kFormatName)
            return;
    formats.addFormat (new DeviceFormat());
}

void addTo (juce::KnownPluginList& list)
{
    // Out with ones from another version, then in with the present ones.
    for (auto& d : list.getTypes())
        if (isDevice (d) && create (d.fileOrIdentifier.fromFirstOccurrenceOf ("aerion:", false, false)) == nullptr)
            list.removeType (d);
    for (auto& i : all())
        list.addType (describe (i));
}
}
