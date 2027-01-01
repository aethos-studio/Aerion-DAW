#pragma once
#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <map>
#include <memory>
#include <vector>

/** Aerion's own plugins.

    They are ordinary JUCE plugin instances offered by a built-in plugin format
    (DeviceFormat), so the Browser, insert bar, presets, automation, MIDI learn,
    sidechain and project files treat them exactly like a scanned VST3. */
namespace Devices
{
    inline float dbToGain (float db) noexcept     { return std::pow (10.0f, db * 0.05f); }
    inline float gainToDb (float gain) noexcept   { return 20.0f * std::log10 (juce::jmax (gain, 1.0e-6f)); }

    /** The share of the way a one-pole filter goes in one sample, to cover
        63 % of a step in `ms` milliseconds. */
    inline float onePole (float ms, double sampleRate) noexcept
    {
        return ms <= 0.0f ? 1.0f : 1.0f - (float) std::exp (-1000.0 / ((double) ms * sampleRate));
    }

    //==========================================================================
    /** State variable filter (Andrew Simper's trapezoidal form): stays stable
        and quiet while its frequency moves. One per channel. */
    struct Svf
    {
        enum class Type { lowPass, highPass, bandPass, bell, lowShelf, highShelf };

        struct Coefficients
        {
            float a1 = 1, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0;
            double g = 1, k = 1;

            static Coefficients make (Type type, double sampleRate, double freq, double q, double gainDb = 0.0) noexcept
            {
                Coefficients c;
                const double A = std::pow (10.0, gainDb / 40.0);
                double g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (5.0, sampleRate * 0.49, freq) / sampleRate);
                double k = 1.0 / juce::jmax (0.05, q), m0 = 0, m1 = 0, m2 = 0;

                switch (type)
                {
                    case Type::lowPass:    m2 = 1.0; break;
                    case Type::highPass:   m0 = 1.0; m1 = -k; m2 = -1.0; break;
                    case Type::bandPass:   m1 = k; break;
                    case Type::bell:       k /= A; m0 = 1.0; m1 = k * (A * A - 1.0); break;
                    case Type::lowShelf:   g /= std::sqrt (A); m0 = 1.0; m1 = k * (A - 1.0); m2 = A * A - 1.0; break;
                    case Type::highShelf:  g *= std::sqrt (A); m0 = A * A; m1 = k * (1.0 - A) * A; m2 = 1.0 - A * A; break;
                }

                const double a1 = 1.0 / (1.0 + g * (g + k));
                c.a1 = (float) a1;  c.a2 = (float) (g * a1);  c.a3 = (float) (g * g * a1);
                c.m0 = (float) m0;  c.m1 = (float) m1;        c.m2 = (float) m2;
                c.g = g;            c.k = k;
                return c;
            }

            /** Gain at a frequency, for drawing the curve. */
            double magnitudeAt (double freq, double sampleRate) const noexcept
            {
                const double w = std::tan (juce::MathConstants<double>::pi * juce::jmin (freq, sampleRate * 0.499) / sampleRate) / g;
                const std::complex<double> s (0.0, w);
                return std::abs ((double) m0 + ((double) m1 * s + (double) m2) / (s * s + k * s + 1.0));
            }
        };

        float process (float x, const Coefficients& c) noexcept
        {
            const float v3 = x - ic2;
            const float v1 = c.a1 * ic1 + c.a2 * v3;
            const float v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            return c.m0 * x + c.m1 * v1 + c.m2 * v2;
        }

        void reset() noexcept   { ic1 = ic2 = 0.0f; }
        float ic1 = 0, ic2 = 0;
    };

    /** A ring buffer read at a fractional distance behind the write position. */
    struct DelayLine
    {
        void prepare (int maxSamples)
        {
            const int size = juce::nextPowerOfTwo (maxSamples + 4);
            data.assign ((size_t) size, 0.0f);
            mask = size - 1;
            pos = 0;
        }
        void clear() noexcept             { std::fill (data.begin(), data.end(), 0.0f); }
        void push (float x) noexcept      { pos = (pos + 1) & mask; data[(size_t) pos] = x; }
        /** `delay` 0 is the sample pushed last. */
        float read (int delay) const noexcept   { return data[(size_t) ((pos - delay) & mask)]; }
        float read (float delay) const noexcept
        {
            const int whole = (int) delay;
            const float frac = delay - (float) whole;
            return read (whole) + frac * (read (whole + 1) - read (whole));
        }
        std::vector<float> data { 0, 0, 0, 0 };
        int mask = 3, pos = 0;
    };

    //==========================================================================
    struct Preset
    {
        const char* name;
        struct Value
        {
            template <typename Number> Value (const char* i, Number v) : id (i), value ((float) v) {}
            const char* id;
            float value;
        };
        std::vector<Value> values;   // the rest keep their defaults
    };

    class Device : public juce::AudioPluginInstance
    {
    public:
        struct Info
        {
            const char* id;            // never changes: saved in projects
            const char* name;          // may change
            const char* kind;          // what it is, in plain words: "Drums". Never changes: the user's presets are in a folder of this name
            const char* category;      // "EQ", "Dynamics", ...
            const char* summary;
            bool instrument = false;
            bool sidechain  = false;

            bool hasOwnName() const              { return juce::String (name) != kind; }
            /** "Thunderhide (Drums)" or "EQ". */
            juce::String fullName() const        { return hasOwnName() ? juce::String (name) + " (" + kind + ")" : juce::String (name); }
        };

        Device (const Info& i)
            : juce::AudioPluginInstance (busesFor (i)), info (i)
        {
        }

        const Info info;

        /** Where the editor puts the controls: rows of sections. */
        struct Section { juce::String title; std::vector<juce::RangedAudioParameter*> parameters; };
        const std::vector<Section>& getSections() const noexcept   { return sections; }

        const std::vector<Preset>& getPresets() const noexcept      { return presets; }

        juce::RangedAudioParameter* findParameter (const juce::String& id) const
        {
            const auto found = byId.find (id);
            return found != byId.end() ? found->second : nullptr;
        }

        /** Gain the device takes away now, in dB (0 or more). For meters. */
        std::atomic<float> gainReductionDb { 0.0f };
        bool showsGainReduction = false;

        /** The latest output, for the EQ's spectrum: written by the audio
            thread, read by the editor (a torn read only shows as a flicker). */
        static constexpr int kScopeSize = 4096;
        std::array<std::atomic<float>, (size_t) kScopeSize> scope {};
        std::atomic<int> scopePos { 0 };

        /** The last few seconds of level, for moving pictures. */
        struct Moment { std::atomic<float> in { 0 }, out { 0 }, reduction { 0 }; };
        static constexpr int kMoments = 512, kMomentsPerSecond = 80;
        std::array<Moment, (size_t) kMoments> moments;
        std::atomic<int> momentPos { 0 };
        /** The side channel that goes with `scope`. */
        std::array<std::atomic<float>, (size_t) kScopeSize> scopeSide {};
        /** Where a device that moves in time is in its cycle, 0 to 1. */
        std::atomic<float> cycle { 0.0f };

        /** For audition() in place of a note: the wheels, -1 to 1 and 0 to 1. */
        static constexpr int kPitchWheel = 128, kModWheel = 129;
        /** Set by Aerion: the notes of the song's key for the keyboards to mark,
            bit n for pitch class n, and the root times 4096. 0: none. */
        static inline std::function<int()> keyGuide;
        /** Plays a note from the window (message thread); velocity 0 ends it. */
        void audition (int note, float velocity)
        {
            const auto w = auditionFifo.write (1);
            w.forEach ([&] (int i) { auditions[(size_t) i] = { note, velocity }; });
        }
        /** Notes that play round and round, to listen to a riff (Riffs.h) without
            putting it in the song. The message thread starts and stops it. */
        struct Loop
        {
            struct Event { double beat; int note; float velocity; };   // velocity 0 ends the note
            std::vector<Event> events;                                 // in order of time
            double beats = 4, bpm = 120;
        };
        void playLoop (std::shared_ptr<const Loop>);   // null stops it
        /** Where the loop is now, or below 0. */
        std::atomic<double> loopBeat { -1.0 };
        /** The song's tempo, 0 until it is known. */
        std::atomic<double> hostBpm { 0.0 };

        /** Notes as they arrive, for keys and pads that light up. */
        std::array<std::atomic<int>, 128> noteHits {};
        std::array<std::atomic<bool>, 128> noteDown {};

        /** Audio files the device plays, one per slot. Collect and Save copies them. */
        virtual int getNumMediaSlots() const                         { return 0; }
        virtual juce::File getMediaFile (int /*slot*/ = 0) const     { return {}; }
        virtual bool setMediaFile (const juce::File&, int /*slot*/ = 0)   { return false; }
        virtual juce::String getMediaSlotName (int /*slot*/) const   { return "Sound"; }
        bool usesMediaFile() const                                   { return getNumMediaSlots() > 0; }

        /** The window was left with every control showing. */
        bool showsEverything = false;

        //== AudioProcessor ====================================================
        const juce::String getName() const override              { return info.name; }
        void fillInPluginDescription (juce::PluginDescription&) const override;
        bool acceptsMidi() const override                        { return info.instrument; }
        bool producesMidi() const override                       { return false; }
        double getTailLengthSeconds() const override             { return 0.0; }
        bool isBusesLayoutSupported (const BusesLayout&) const override;
        void prepareToPlay (double sampleRate, int) override     { rate = sampleRate; prepare(); clear(); }
        void releaseResources() override                         {}
        void reset() override                                    { clear(); }
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) final;

        bool hasEditor() const override                          { return true; }
        juce::AudioProcessorEditor* createEditor() override;     // DeviceEditor.cpp

        // Default, the built-in presets, then the user's own (UserPresets.h).
        int getNumPrograms() override;
        int getCurrentProgram() override;
        void setCurrentProgram (int) override;
        const juce::String getProgramName (int) override;
        void changeProgramName (int, const juce::String&) override {}

        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void*, int) override;

        /** Every setting, and the sounds the user chose. */
        std::unique_ptr<juce::XmlElement> getSettings() const;
        /** The user's own preset the settings came from. */
        void setPresetName (const juce::String& name)            { program = 0; ownPreset = name; }

    protected:
        //== sound =============================================================
        /** Longest run of samples process() gets; settings are read once per run. */
        static constexpr int kRun = 32;

        virtual void prepare() {}
        virtual void clear() {}
        /** Effects change l and r; instruments add to them (they start silent).
            The sidechain pointers are never null; without one they are silent. */
        virtual void process (float* l, float* r, const float* sideL, const float* sideR, int n) = 0;
        virtual void handleMidi (const juce::MidiMessage&) {}

        /** Song position at the start of the run process() is given. */
        double songBpm = 120.0, songPpq = 0.0;
        bool   songPlaying = false;

        /** Moves `now` towards `target`, one run at a time, in about 20 ms. */
        void glide (float& now, float target, int n) const noexcept
        {
            now += (target - now) * juce::jmin (1.0f, (float) n * onePole (20.0f, rate));
            if (std::abs (target - now) < 1.0e-5f * (1.0f + std::abs (target))) now = target;
        }

        //== building the device ===============================================
        void section (const juce::String& title)   { sections.push_back ({ title, {} }); }

        enum class Unit { none, dB, Hz, ms, percent, semitones, cents, ratio, seconds, count, note, slowHz, lufs };

        /** `centre` is the value at the middle of the knob; 0 = linear. */
        juce::AudioParameterFloat& knob (const char* id, const char* name, float min, float max, float def,
                                         Unit unit = Unit::none, float centre = 0.0f);
        juce::AudioParameterChoice& choice (const char* id, const char* name, juce::StringArray items, int def);
        juce::AudioParameterBool& toggle (const char* id, const char* name, bool def);

        /** Extra state besides the parameters. */
        virtual void saveExtra (juce::XmlElement&) const {}
        virtual void loadExtra (const juce::XmlElement&) {}
        /** What it knows about this song: in the project, but not in presets. */
        virtual void saveSong (juce::XmlElement&) const {}
        virtual void loadSong (const juce::XmlElement&) {}

        std::vector<Preset> presets;
        double rate = 44100.0;
        bool scopeShowsInput = false;

    private:
        static BusesProperties busesFor (const Info&);
        void add (juce::RangedAudioParameter* p);
        void readPlayHead();
        void receive (const juce::MidiMessage&);
        void writeScope (const float* l, const float* r, int n);

        void runLoop (int n);
        juce::SpinLock loopLock;                   // held only to swap or read the pointer
        std::shared_ptr<const Loop> loop;
        bool loopChanged = false;
        double loopAt = 0;
        size_t loopNext = 0;
        std::array<bool, 128> loopHeld {};

        juce::AbstractFifo auditionFifo { 64 };
        std::array<std::pair<int, float>, 64> auditions {};
        float peakIn = 0, peakOut = 0;
        int momentCount = 0;

        std::vector<Section> sections;
        std::map<juce::String, juce::RangedAudioParameter*> byId;
        void apply (const juce::XmlElement& settings);
        int program = 0;            // of the built-in ones
        juce::String ownPreset;     // by name: others come and go

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Device)
    };

    /** Note lengths for tempo-synced times, and their length in quarter notes. */
    juce::StringArray syncNames();
    double syncBeats (int index);

    //==========================================================================
    /** Every device, in the order they are listed. */
    const std::vector<Device::Info>& all();
    std::unique_ptr<Device> create (const juce::String& id);

    inline constexpr const char* kFormatName = "Aerion";
    juce::PluginDescription describe (const Device::Info&);
    inline bool isDevice (const juce::PluginDescription& d)   { return d.pluginFormatName == kFormatName; }

    /** Makes the devices loadable, once per plugin manager. */
    void registerFormat (juce::AudioPluginFormatManager&);
    /** Puts the devices in the plugin list, also after the list was reloaded. */
    void addTo (juce::KnownPluginList&);
}
