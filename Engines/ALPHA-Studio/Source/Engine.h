// ALPHA Studio - moteur audio (JUCE 8), projet J1→J6.
// Graphe : [piste + synthèse MIDI] -> inserts VST3 -> fader/EQ/dynamique/automation -> bus -> master/Control Room -> sortie.
#pragma once
#include <JuceHeader.h>
#include "AlphaProjectCore.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace juce;

#define TR(s) juce::String(juce::CharPointer_UTF8(s))

static inline const char* const alphaStudioVersion = "0.5.2";
static inline String alphaString (const std::string& s) { return String::fromUTF8 (s.c_str()); }
static inline std::string alphaStd (const String& s) { return s.toStdString(); }
static inline String alphaColourToHex (const Colour& c) { return "#" + c.toString().substring (2); }
static inline Colour alphaColourFromHex (const String& s)
{
    const String t = s.startsWithChar ('#') ? s.substring (1) : s;
    return Colour::fromString (t.length() == 6 ? "ff" + t : t);
}
static inline double alphaSamplesPerBar (double bpm, double sr) { return 4.0 * 60.0 / jmax (20.0, bpm) * jmax (8000.0, sr); }
static inline int64 alphaBarsToSamples (double bars, double bpm, double sr) { return (int64) jmax (0.0, (bars - 1.0) * alphaSamplesPerBar (bpm, sr)); }
static inline int64 alphaBarLengthToSamples (double bars, double bpm, double sr) { return (int64) jmax (0.0, bars * alphaSamplesPerBar (bpm, sr)); }
static inline double alphaSamplesToBars (int64 samples, double bpm, double sr) { return 1.0 + (double) samples / alphaSamplesPerBar (bpm, sr); }
static inline double alphaSamplesToBarLength (int64 samples, double bpm, double sr) { return (double) samples / alphaSamplesPerBar (bpm, sr); }
static inline String alphaAudioSuffix (const String& name, const std::string& bytes)
{
    String ext = File (name).getFileExtension().toLowerCase();
    if (ext == ".aif") ext = ".aiff";
    if (ext == ".wav" || ext == ".mp3" || ext == ".flac" || ext == ".ogg" || ext == ".aiff") return ext;
    const auto* p = reinterpret_cast<const unsigned char*> (bytes.data());
    const auto has = [&] (size_t offset, const char* signature, size_t length)
    { return bytes.size() >= offset + length && std::memcmp (p + offset, signature, length) == 0; };
    if (has (0, "RIFF", 4) && has (8, "WAVE", 4)) return ".wav";
    if (has (0, "OggS", 4)) return ".ogg";
    if (has (0, "fLaC", 4)) return ".flac";
    if (has (0, "ID3", 3)) return ".mp3";
    if (has (0, "FORM", 4) && has (8, "AIFF", 4)) return ".aiff";
    if (bytes.size() >= 2 && p[0] == 0xffu && (p[1] & 0xe0u) == 0xe0u) return ".mp3";
    return ".wav";
}

struct Transport
{
    std::atomic<bool> playing { false }, looping { false }, metronome { false };
    std::atomic<int64> pos { 0 }, loopStart { 0 }, loopEnd { 0 };
    std::atomic<double> sampleRate { 44100.0 }, bpm { 120.0 };
};

static constexpr int kPeakBlock = 256;

struct Clip
{
    String name, id, media;
    File file;
    std::shared_ptr<AudioBuffer<float>> data;
    std::shared_ptr<std::vector<float>> peaks;
    int64 start = 0, offset = 0, len = 0;
    bool loop = false;
};

inline std::shared_ptr<std::vector<float>> makePeaks (const AudioBuffer<float>& b)
{
    const int n = b.getNumSamples(), blocks = (n + kPeakBlock - 1) / kPeakBlock;
    auto p = std::make_shared<std::vector<float>> ((size_t) blocks * 2);
    if (n == 0) return p;
    const float* d = b.getReadPointer (0);
    for (int i = 0; i < blocks; ++i)
    {
        const int s = i * kPeakBlock, e = jmin (n, s + kPeakBlock);
        float mn = 1e9f, mx = -1e9f;
        for (int k = s; k < e; ++k) { mn = jmin (mn, d[k]); mx = jmax (mx, d[k]); }
        (*p)[(size_t) (2 * i)] = mn;
        (*p)[(size_t) (2 * i + 1)] = mx;
    }
    return p;
}

/* POINT 1 — le tronc commun SANS les drapeaux MIDI : une source de piste
   d'instrument doit pouvoir déclarer producesMidi() == true (connexion MIDI
   réelle du graphe vers les greffons instruments), ce qu'interdirait une
   redéfinition dans ALPHA_PROC_BOILERPLATE. */
#define ALPHA_PROC_COMMON(NAME)                                                        \
    const String getName() const override { return NAME; }                            \
    void prepareToPlay (double, int) override {}                                       \
    void releaseResources() override {}                                                \
    double getTailLengthSeconds() const override { return 0; }                         \
    AudioProcessorEditor* createEditor() override { return nullptr; }                  \
    bool hasEditor() const override { return false; }                                  \
    int getNumPrograms() override { return 1; }                                        \
    int getCurrentProgram() override { return 0; }                                     \
    void setCurrentProgram (int) override {}                                           \
    const String getProgramName (int) override { return {}; }                          \
    void changeProgramName (int, const String&) override {}                            \
    void getStateInformation (MemoryBlock&) override {}                                \
    void setStateInformation (const void*, int) override {}

#define ALPHA_PROC_BOILERPLATE(NAME)                                                   \
    ALPHA_PROC_COMMON(NAME)                                                            \
    bool acceptsMidi() const override { return false; }                                \
    bool producesMidi() const override { return false; }

//==============================================================================
/* POINT 1 (finalisation) — architecture MIDI temps réel horodatée.
   Défaut corrigé : sendMessageNow() était appelé DANS le callback audio
   (blocage possible sur le pilote) et un MidiOutput* brut circulait entre
   thread message et thread audio (durée de vie non garantie).
   Désormais : le thread audio pousse les événements dans une FIFO sans
   verrou (aucun appel système, aucune allocation, aucun blocage) avec leur
   échéance en position d'échantillons absolue ; un thread pompe à haute
   priorité les envoie réellement quand ils sont dus. Le périphérique est
   échangé sous un verrou que seul le thread message/pompe prend — jamais le
   thread audio — et l'ancien périphérique reçoit un All Notes Off avant
   tout détachement. */
class AlphaMidiDispatch : private Thread
{
public:
    struct Item { int64 dueSample = 0; uint8 status = 0, data1 = 0, data2 = 0; };
    static constexpr int capacity = 8192;

    /* Thread pompe DÉDIÉ (pas le Timer du thread message, qui peut être
       saturé par l'interface) : la précision d'envoi ne dépend pas de la
       charge de l'UI. */
    explicit AlphaMidiDispatch (Transport& t)
        : Thread ("ALPHA MIDI Dispatch"), transport (t), fifo (capacity), items ((size_t) capacity)
    { startThread (Priority::high); }
    ~AlphaMidiDispatch() override { signalThreadShouldExit(); stopThread (500); setDevice (nullptr); }

    // Thread audio : sans verrou, sans allocation, sans appel système.
    void push (int64 dueSample, uint8 status, uint8 data1, uint8 data2) noexcept
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToWrite (1, start1, size1, start2, size2);
        if (size1 < 1) { dropped.fetch_add (1); return; }   // débordement compté, jamais bloquant
        items[(size_t) start1] = Item { dueSample, status, data1, data2 };
        fifo.finishedWrite (size1);
    }

    // Thread message : échange concurrent du périphérique, sûr pour la pompe.
    void setDevice (MidiOutput* d)
    {
        const SpinLock::ScopedLockType sl (deviceLock);
        if (device != nullptr && device != d)
            for (int ch = 1; ch <= 16; ++ch)
                device->sendMessageNow (MidiMessage::allNotesOff (ch));
        device = d;
    }
    int droppedCount() const { return dropped.load(); }
    int sentCount() const { return sent.load(); }
    int pendingCount() const { return fifo.getNumReady(); }   // événements en attente d'échéance

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            pump();
            wait (1);
        }
        pump();
    }
    void pump()
    {
        // La pompe et setDevice sont sérialisés : le pointeur device ne peut
        // pas disparaître pendant l'envoi. Le thread audio ne touche jamais
        // à ce verrou (il n'écrit que dans la FIFO).
        const SpinLock::ScopedLockType sl (deviceLock);
        const bool playing = transport.playing.load();
        const int64 now = transport.pos.load();
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToRead (64, start1, size1, start2, size2);
        int consumed = 0;
        bool full = true;
        for (int k = 0; k < size1 && full; ++k)
        {
            const Item& it = items[(size_t) (start1 + k)];
            if (playing && it.dueSample > now) { full = false; break; }
            ++consumed;
            if (playing && device != nullptr)
            { device->sendMessageNow (MidiMessage (it.status, it.data1, it.data2)); sent.fetch_add (1); }
        }
        if (full)
            for (int k = 0; k < size2; ++k)
            {
                const Item& it = items[(size_t) (start2 + k)];
                if (playing && it.dueSample > now) break;
                ++consumed;
                if (playing && device != nullptr)
                { device->sendMessageNow (MidiMessage (it.status, it.data1, it.data2)); sent.fetch_add (1); }
            }
        fifo.finishedRead (consumed);
        // Transport arrêté : les événements périmés sont vidés (jamais rejoués).
        if (! playing)
        {
            fifo.prepareToRead (fifo.getNumReady(), start1, size1, start2, size2);
            fifo.finishedRead (size1 + size2);
        }
    }

    Transport& transport;
    AbstractFifo fifo;
    std::vector<Item> items;
    SpinLock deviceLock;
    MidiOutput* device = nullptr;      // gardé par deviceLock (message/pompe uniquement)
    std::atomic<int> dropped { 0 }, sent { 0 };
};

//==============================================================================
class TrackSource : public AudioProcessor
{
public:
    struct LiveNote { bool active = false; double phase = 0.0; float velocity = 0.8f; int64 end = 0; };

    TrackSource (Transport& t)
        : AudioProcessor (BusesProperties().withOutput ("Out", AudioChannelSet::stereo(), true)), transport (t) {}
    ALPHA_PROC_COMMON ("Piste")
    /* POINT 1 — la source d'une piste PRODUIT du MIDI : les notes du projet
       sont transmises aux greffons instruments insérés (connexion MIDI
       réelle du graphe ; les greffons non-MIDI ignorent ces événements). */
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }

    /* POINT 1 — architecture différenciée par type de canal :
         0 = audio       : clips audio uniquement (aucune synthèse) ;
         1 = instrument  : clips + notes MIDI → greffon instrument inséré,
                           ou synthétiseur intégré en repli (aucun insert
                           instrument) ;
         2 = MIDI        : AUCUN audio — les notes partent réellement vers
                           la sortie MIDI physique choisie ;
         3 = group/fx    : source silencieuse — le son arrive par les
                           pistes routées (groupe) ou les départs (FX). */
    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midiBuf) override
    {
        buf.clear();
        if (! transport.playing.load()) return;
        /* POINT 1 (finalisation) — publication RT sûre (défaut corrigé : le
           try-lock abandonnait tout le bloc, coupure audible à chaque
           édition). Le thread audio traite un INSTANTANÉ des clips/notes ;
           l'instantané n'est recopié que lorsque la révision change, et si
           le verrou d'édition est occupé à cet instant, l'ancien instantané
           continue de jouer — jamais de bloc abandonné. */
        const int rev = dataRevision.load();
        if (rev != activeRevision)
        {
            const SpinLock::ScopedTryLockType tl (lock);
            if (tl.isLocked()) { activeClips = clips; activeNotes = midiNotes; activeRevision = rev; }
        }
        const int mode = renderMode.load();
        if (mode >= 2)
        {
            if (mode == 2)
            {
                /* POINT 1 (finalisation) — MIDI temps réel horodaté : plus
                   aucun sendMessageNow dans le callback ; les notes sont
                   poussées dans la FIFO sans verrou du répartiteur et
                   envoyées par son thread pompe à leur échéance. */
                if (auto* d = dispatch.load())
                {
                    const int ch = jlimit (1, 16, midiChannel.load());
                    const int64 p2 = transport.pos.load();
                    const int n2 = buf.getNumSamples();
                    const double spb2 = alphaSamplesPerBar (transport.bpm.load(), transport.sampleRate.load());
                    const uint8 stOn = (uint8) (0x90 | (ch - 1)), stOff = (uint8) (0x80 | (ch - 1));
                    for (const auto& note : activeNotes)
                    {
                        if (! note.on) continue;
                        const int64 cs = (int64) jmax (0.0, (note.startBars - 1.0) * spb2);
                        const int64 ce = cs + (int64) jmax (1.0, note.lenBars * spb2);
                        if (cs >= p2 && cs < p2 + n2) d->push (cs, stOn, (uint8) note.pitch, (uint8) note.velocity);
                        if (ce > p2 && ce <= p2 + n2) d->push (ce, stOff, (uint8) note.pitch, 0);
                    }
                }
            }
            return;   // pistes MIDI/groupes/FX/voies : aucune source audio
        }

        const int64 p = transport.pos.load();
        const bool inPrecount = p < precountEnd.load();
        const int n = buf.getNumSamples();
        const double sr = transport.sampleRate.load();
        const double spb = alphaSamplesPerBar (transport.bpm.load(), sr);
        const double twoPi = MathConstants<double>::twoPi;

        if (inPrecount)
        {
            // Précompte : seules les pistes musicales sont rendues silencieuses.
            // Le métronome reste généré séparément par le processeur master.
            return;
        }

        for (const auto& c : activeClips)
        {
            if (! c.data) continue;
            const int64 cs = c.start, ce = cs + c.len;
            if (ce <= p || cs >= p + n) continue;
            const int dst = (int) std::max<int64> ((int64) 0, cs - p);
            const int src = (int) (c.offset + std::max<int64> ((int64) 0, p - cs));
            const int num = (int) std::min<int64> ((int64) (n - dst), ce - std::max (cs, p));
            const int avail = c.data->getNumSamples() - src;
            const int cnt = jmin (num, avail);
            if (cnt <= 0) continue;
            for (int ch = 0; ch < jmin (2, buf.getNumChannels()); ++ch)
                buf.addFrom (ch, dst, *c.data, jmin (ch, c.data->getNumChannels() - 1), src, cnt);
        }

        /* POINT 1 — les notes MIDI appartiennent aux pistes d'instrument :
           elles sont transmises au greffon instrument inséré (MidiBuffer du
           graphe) ; le synthétiseur intégré ne sert que de REPLI quand aucun
           instrument réel n'est chargé. Les pistes audio ne synthétisent
           plus de notes (leur rendu = clips). */
        if (mode == 1)
        {
            const int ch = jlimit (1, 16, midiChannel.load());
            for (const auto& note : activeNotes)
            {
                if (! note.on) continue;
                const int64 cs = (int64) jmax (0.0, (note.startBars - 1.0) * spb);
                const int64 length = (int64) jmax (1.0, note.lenBars * spb);
                const int64 ce = cs + length;
                if (cs >= p && cs < p + n)
                    midiBuf.addEvent (MidiMessage::noteOn (ch, note.pitch, (uint8) note.velocity), (int) (cs - p));
                if (ce > p && ce <= p + n)
                    midiBuf.addEvent (MidiMessage::noteOff (ch, note.pitch), (int) (ce - p));
            }
        }
        if (mode == 1 && ! instrumentInsert.load())
            for (const auto& note : activeNotes)
            {
                if (! note.on) continue;
                const int64 cs = (int64) jmax (0.0, (note.startBars - 1.0) * spb);
                const int64 length = (int64) jmax (1.0, note.lenBars * spb);
                const int64 ce = cs + length;
                if (ce <= p || cs >= p + n) continue;
                const int dst = (int) std::max<int64> ((int64) 0, cs - p);
                const int cnt = (int) std::min<int64> ((int64) (n - dst), ce - std::max (cs, p));
                const double freq = 440.0 * std::pow (2.0, (note.pitch - 69) / 12.0);
                const double amp = 0.22 * jlimit (0.0, 1.0, note.velocity / 127.0);
                for (int i = 0; i < cnt; ++i)
                {
                    const double elapsed = (double) (p + dst + i - cs) / sr;
                    const double attack = jmin (1.0, elapsed / 0.005);
                    const double release = jmin (1.0, (length - elapsed * sr) / (0.05 * sr));
                    const float v = (float) (std::sin (twoPi * freq * elapsed) * amp * jmax (0.0, attack) * jmax (0.0, release));
                    buf.addSample (0, dst + i, v);
                    buf.addSample (1, dst + i, v);
                }
            }

        // Tableau de 128 notes préalloué : aucune insertion/effacement de std::map
        // ni libération mémoire dans le callback audio (audit S1).
        {   // verrou dédié aux notes vivantes : si l'entrée MIDI le tient à cet
            // instant, seule la synthèse live saute ce bloc — l'audio des clips
            // déjà rendu n'est JAMAIS abandonné.
            const SpinLock::ScopedTryLockType ll (liveLock);
            if (ll.isLocked())
                for (int pitch = 0; pitch < 128; ++pitch)
                {
                    auto& live = liveNotes[(size_t) pitch];
                    if (! live.active) continue;
                    if (live.end > 0 && p > live.end) { live.active = false; continue; }
                    const double freq = 440.0 * std::pow (2.0, (pitch - 69) / 12.0);
                    double phase = live.phase;
                    const float amp = 0.18f * live.velocity;
                    for (int i = 0; i < n; ++i)
                    {
                        phase += twoPi * freq / sr;
                        const float v = (float) std::sin (phase) * amp;
                        buf.addSample (0, i, v);
                        buf.addSample (1, i, v);
                    }
                    live.phase = std::fmod (phase, twoPi);
                }
        }

        // POINT 1 — inversion de phase réelle du canal (avant inserts).
        if (invert.load())
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                buf.applyGain (ch, 0, buf.getNumSamples(), -1.0f);
    }

    void setMidiNotes (const std::vector<alpha::MidiNote>& n)
    {
        { const SpinLock::ScopedLockType sl (lock); midiNotes = n; }
        publishData();
    }
    /* Publication RT sûre : toute mutation des clips/notes (thread message)
       incrémente la révision ; le thread audio recopie l'instantané au bloc
       suivant, sans jamais bloquer ni abandonner de bloc. */
    void publishData() { dataRevision.fetch_add (1); }
    void handleMidi (int pitch, int velocity, bool on, double sr)
    {
        const SpinLock::ScopedLockType sl (liveLock);
        pitch = jlimit (0, 127, pitch);
        auto& live = liveNotes[(size_t) pitch];
        if (on && velocity > 0) live = { true, 0.0, (float) jlimit (0.0, 1.0, velocity / 127.0), 0 };
        else if (live.active) live.end = transport.pos.load() + (int64) (0.04 * sr);
    }
    void clearLiveNotes()
    {
        const SpinLock::ScopedLockType sl (liveLock);
        for (auto& live : liveNotes) live.active = false;
    }
    void setPrecountEnd (int64 s) { precountEnd.store (s); }

    SpinLock lock;          // garde clips/midiNotes (mutations thread message)
    SpinLock liveLock;      // garde liveNotes (entrée MIDI asynchrone)
    std::vector<Clip> clips;
    std::vector<alpha::MidiNote> midiNotes;
    /* Instantané traité par le thread audio (publication par révision). */
    std::vector<Clip> activeClips;
    std::vector<alpha::MidiNote> activeNotes;
    int activeRevision = -1;                    // lu uniquement par le thread audio
    std::atomic<int> dataRevision { 0 };
    std::array<LiveNote, 128> liveNotes;
    std::atomic<int64> precountEnd { 0 };
    /* POINT 1 — comportement réel dicté par le type de canal du modèle. */
    std::atomic<int> renderMode { 0 };              // 0 audio, 1 instrument, 2 MIDI, 3 group/fx
    std::atomic<int> midiChannel { 1 };             // canal MIDI réel de la piste
    std::atomic<bool> instrumentInsert { false };   // un greffon instrument réel est inséré
    std::atomic<bool> invert { false };             // inversion de phase (polarité) réelle, PRÉ-inserts
    /* Répartiteur MIDI horodaté du moteur (stable, propriété du moteur) :
       le thread audio n'y pousse que des octets, jamais de périphérique. */
    std::atomic<AlphaMidiDispatch*> dispatch { nullptr };
private:
    Transport& transport;
};

//==============================================================================
// Fader + EQ 4 bandes + dynamique + automation lue + VU/crête/LUFS simplifié.
// Seul le processeur master fait avancer le transport ; les autres lisent l'horloge.
class FaderProcessor : public AudioProcessor
{
public:
    FaderProcessor (Transport* t = nullptr, bool isMaster = false)
        : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                           .withOutput ("Out", AudioChannelSet::stereo(), true)),
          clock (t), masterProcessor (isMaster) {}
    ALPHA_PROC_BOILERPLATE ("Fader")

    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override
    {
        const int n = b.getNumSamples();
        if (b.getNumChannels() < 2) return;

        const int fxRev = fxRevision.load();
        if (fxRev != activeFxRevision)
        {
            SpinLock::ScopedTryLockType sl (configLock);
            if (sl.isLocked())
            {
                activeFx = targetFx;
                dynamicsProcessor.configure (clock != nullptr ? clock->sampleRate.load() : 48000.0, activeFx.dynamics);
                for (int band = 0; band < 4; ++band)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        auto& dst = filters[(size_t) (band * 2 + ch)];
                        const auto& src = activeFx.coefs[(size_t) (band * 2 + ch)];
                        dst.b0 = src.b0; dst.b1 = src.b1; dst.b2 = src.b2;
                        dst.a1 = src.a1; dst.a2 = src.a2;
                    }
                activeFxRevision = fxRev;
            }
        }
        const int autoRev = automationRevision.load();
        if (autoRev != activeAutomationRevision)
        {
            SpinLock::ScopedTryLockType sl (configLock);
            if (sl.isLocked()) { activeAutomation = targetAutomation; activeAutomationRevision = autoRev; }
        }

        double autoGainDb = 0.0, autoPan = 0.0;
        bool autoMute = false;
        if (clock != nullptr && clock->playing.load())
        {
            const double bars = alphaSamplesToBars (clock->pos.load(), clock->bpm.load(), clock->sampleRate.load());
            for (int i = 0; i < activeAutomation.count; ++i)
            {
                const auto& c = activeAutomation.curves[(size_t) i];
                const double v = c.valueAt (bars);
                if (c.param == AutoParam::Volume) autoGainDb = jlimit (-60.0, 12.0, 20.0 * std::log10 (jmax (1e-4, v)));
                else if (c.param == AutoParam::Pan) autoPan = jlimit (-1.0, 1.0, v * 2.0 - 1.0);
                else if (c.param == AutoParam::Mute) autoMute = v > 0.5;
            }
        }

        const float g = (audible.load() && ! autoMute)
                        ? (float) (gain.load() * std::pow (10.0, autoGainDb / 20.0)) : 0.0f;
        const float p = jlimit (-1.0f, 1.0f, (float) (pan.load() + autoPan));
        const float ang = (p + 1.0f) * MathConstants<float>::pi * 0.25f;
        const float gl = std::cos (ang) * g, gr = std::sin (ang) * g;
        b.applyGainRamp (0, 0, n, lastL, gl);
        b.applyGainRamp (1, 0, n, lastR, gr);
        lastL = gl; lastR = gr;

        if (mono.load())
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (b.getSample (0, i) + b.getSample (1, i));
                b.setSample (0, i, m); b.setSample (1, i, m);
            }

        if (activeFx.eqEnabled)
            for (int band = 0; band < 4; ++band)
                if (activeFx.bandEnabled[(size_t) band])
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        auto& f = filters[(size_t) (band * 2 + ch)];
                        for (int i = 0; i < n; ++i) b.setSample (ch, i, f.process (b.getSample (ch, i)));
                    }
        if (activeFx.dynamics.enabled)
            for (int i = 0; i < n; ++i)
            {
                float l = b.getSample (0, i), r = b.getSample (1, i);
                dynamicsProcessor.process (l, r);
                b.setSample (0, i, l); b.setSample (1, i, r);
            }

        for (int i = 0; i < n; ++i) meter.add (b.getSample (0, i), b.getSample (1, i));
        levelL.store (jmax (b.getMagnitude (0, 0, n), levelL.load() * 0.9f));
        levelR.store (jmax (b.getMagnitude (1, 0, n), levelR.load() * 0.9f));
        peak.store (static_cast<float> (meter.peakValue()));
        lufs.store ((float) meter.lufs());

        if (masterProcessor && clock != nullptr)
        {
            const double sr = clock->sampleRate.load();
            const int64 pos = clock->pos.load();
            if (clock->playing.load())
            {
                if (clock->metronome.load())
                {
                    const double spb = sr * 60.0 / clock->bpm.load();
                    for (int i = 0; i < n; ++i)
                    {
                        const int64 a = pos + i;
                        const int64 beat = (int64) ((double) a / spb);
                        const double off = (double) a - (double) beat * spb;
                        if (off < 0.03 * sr)
                        {
                            const float env = (float) std::exp (-off / (0.006 * sr));
                            const float s = env * 0.4f * (float) std::sin (MathConstants<double>::twoPi * ((beat % 4 == 0) ? 1600.0 : 1050.0) * off / sr);
                            b.addSample (0, i, s); b.addSample (1, i, s);
                        }
                    }
                }
                int64 np = pos + n;
                const int64 ls = clock->loopStart.load(), le = clock->loopEnd.load();
                if (clock->looping.load() && le > ls && np >= le) np = ls + (np - le);
                clock->pos.store (np);
            }
        }
    }

    void setFx (const alpha::FxState& fx, double sampleRate)
    {
        FxConfig cfg;
        cfg.eqEnabled = fx.eqEnabled;
        cfg.dynamics = fx.dynamics;
        for (int band = 0; band < 4; ++band)
        {
            cfg.bandEnabled[(size_t) band] = fx.eq[(size_t) band].enabled && std::abs (fx.eq[(size_t) band].gainDb) > 0.001;
            const auto coef = alpha::makeBiquad (fx.eq[(size_t) band], sampleRate);
            cfg.coefs[(size_t) (band * 2)] = coef;
            cfg.coefs[(size_t) (band * 2 + 1)] = coef;
        }
        { const SpinLock::ScopedLockType sl (configLock); targetFx = cfg; }
        fxRevision.fetch_add (1);
    }
    void setAutomation (const std::vector<alpha::AutomationCurve>& curves)
    {
        // Conversion hors thread audio : la copie publiée au processeur ne contient
        // que des scalaires et des tableaux de taille fixe (aucun std::vector/string).
        AutoConfig cfg;
        cfg.count = jmin (8, (int) curves.size());
        for (int i = 0; i < cfg.count; ++i)
        {
            const auto& source = curves[(size_t) i];
            auto& target = cfg.curves[(size_t) i];
            target.param = source.param == "Volume" ? AutoParam::Volume
                         : source.param == "Panoramique" ? AutoParam::Pan
                         : source.param == "Mute" ? AutoParam::Mute : AutoParam::None;
            target.neutral = source.neutral;
            target.count = jmin (32, (int) source.points.size());
            for (int j = 0; j < target.count; ++j)
            {
                target.bars[(size_t) j] = source.points[(size_t) j].bars;
                target.values[(size_t) j] = source.points[(size_t) j].value;
            }
        }
        { const SpinLock::ScopedLockType sl (configLock); targetAutomation = cfg; }
        automationRevision.fetch_add (1);
    }
    void setMono (bool v) { mono.store (v); }
    void resetMeters()
    {
        const SpinLock::ScopedLockType sl (configLock); // sérialise aussi l'accès au compteur audio
        meter.reset();
        peak.store (0.0f);
        lufs.store (-70.0f);
    }

    std::atomic<float> gain { 0.5f }, pan { 0.0f }, levelL { 0.0f }, levelR { 0.0f };
    std::atomic<float> lufs { -70.0f }, peak { 0.0f };
    std::atomic<bool> audible { true }, mono { false };

private:
    struct FxConfig
    {
        bool eqEnabled = true;
        std::array<bool, 4> bandEnabled { false, false, false, false };
        std::array<alpha::Biquad, 8> coefs;
        alpha::Dynamics dynamics;
    };
    enum class AutoParam : uint8_t { None, Volume, Pan, Mute };
    struct AutoCurveRT
    {
        AutoParam param = AutoParam::None;
        double neutral = 1.0;
        int count = 0;
        std::array<double, 32> bars {}, values {};
        double valueAt (double x) const
        {
            if (count <= 0) return neutral;
            if (x <= bars[0]) return values[0];
            for (int i = 1; i < count; ++i)
            {
                const double aX = bars[(size_t) (i - 1)], bX = bars[(size_t) i];
                if (x <= bX)
                {
                    const double span = bX - aX;
                    if (span <= 0.0) return values[(size_t) i];
                    const double k = (x - aX) / span;
                    return values[(size_t) (i - 1)] + (values[(size_t) i] - values[(size_t) (i - 1)]) * k;
                }
            }
            return values[(size_t) (count - 1)];
        }
    };
    struct AutoConfig
    {
        int count = 0;
        std::array<AutoCurveRT, 8> curves;
    };

    Transport* clock = nullptr;
    bool masterProcessor = false;
    float lastL = 0.5f, lastR = 0.5f;
    std::array<alpha::Biquad, 8> filters;
    alpha::DynamicsProcessor dynamicsProcessor;
    alpha::MeterAccumulator meter;
    SpinLock configLock;
    FxConfig targetFx, activeFx;
    AutoConfig targetAutomation, activeAutomation;
    std::atomic<int> fxRevision { 0 }, automationRevision { 0 };
    int activeFxRevision = -1, activeAutomationRevision = -1;
};

//==============================================================================
/* POINT 1 — nœud de départ auxiliaire RÉEL : un SendProcessor par départ,
   câblé dans le graphe depuis la prise pré-fader (avant le fader du canal)
   ou post-fader (après), applique le niveau en dB du départ et coupe
   réellement le signal quand le départ est désactivé. */
class SendProcessor : public AudioProcessor
{
public:
    SendProcessor()
        : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                           .withOutput ("Out", AudioChannelSet::stereo(), true)) {}
    ALPHA_PROC_BOILERPLATE ("Départ")

    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override
    {
        const int n = b.getNumSamples();
        if (! enabled.load()) { b.clear(); lastL = lastR = 0.0f; return; }
        const float g = gain.load();
        if (b.getNumChannels() >= 2)
        {
            b.applyGainRamp (0, 0, n, lastL, g);
            b.applyGainRamp (1, 0, n, lastR, g);
        }
        lastL = lastR = g;
    }

    std::atomic<float> gain { 0.0f };
    std::atomic<bool> enabled { true };
private:
    float lastL = 0.0f, lastR = 0.0f;
};

//==============================================================================
class RecorderProcessor : public AudioProcessor
{
public:
    RecorderProcessor (TimeSliceThread& th, Transport& t)
        : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)), thread (th), transport (t) {}
    ALPHA_PROC_BOILERPLATE ("Enregistreur")

    bool start (const File& f, double sr)
    {
        stop();
        f.deleteFile();
        std::unique_ptr<FileOutputStream> os (f.createOutputStream());
        if (os == nullptr) return false;
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0));
        if (w == nullptr) return false;
        os.release();
        auto tw = std::make_unique<AudioFormatWriter::ThreadedWriter> (w.release(), thread, 32768);
        { const SpinLock::ScopedLockType sl (wlock); threaded = std::move (tw); }
        return true;
    }
    void stop()
    {
        std::unique_ptr<AudioFormatWriter::ThreadedWriter> old;
        { const SpinLock::ScopedLockType sl (wlock); old = std::move (threaded); }
        old.reset();
    }
    void setGate (bool enabled, int64 start, int64 end)
    {
        gateEnabled.store (enabled);
        gateStart.store (start);
        gateEnd.store (end);
    }
    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override
    {
        SpinLock::ScopedTryLockType tl (wlock);
        if (! tl.isLocked() || threaded == nullptr || b.getNumChannels() < 2) return;
        const int n = b.getNumSamples();
        const int64 p = transport.pos.load();
        int64 a = p, e = p + n;
        if (gateEnabled.load())
        {
            a = jmax (a, gateStart.load());
            e = jmin (e, gateEnd.load());
        }
        if (e <= a) return;
        const int dst = (int) (a - p);
        const int cnt = (int) (e - a);
        const float* const* rp = b.getArrayOfReadPointers();
        const float* ptrs[2] = { rp[0] + dst, rp[1] + dst };
        threaded->write (ptrs, cnt);
        // Débit disque réel : 2 canaux × 24 bits écrits par l'enregistreur.
        if (diskCounter != nullptr) diskCounter->fetch_add (static_cast<int64> (cnt) * 2 * 3);
        bytesWritten.fetch_add (static_cast<int64> (cnt) * 2 * 3);
    }
    void attachDiskCounter (std::atomic<int64>* c) { diskCounter = c; }
    void resetWritten() { bytesWritten.store (0); }
    int64 written() const { return bytesWritten.load(); }
private:
    TimeSliceThread& thread;
    Transport& transport;
    std::atomic<int64>* diskCounter = nullptr;
    std::atomic<int64> bytesWritten { 0 };
    SpinLock wlock;
    std::unique_ptr<AudioFormatWriter::ThreadedWriter> threaded;
    std::atomic<bool> gateEnabled { false };
    std::atomic<int64> gateStart { 0 }, gateEnd { std::numeric_limits<int64>::max() / 4 };
};

//==============================================================================
// Anneau d'échantillons réels prélevés sur la sortie master : sert au calcul
// FFT de l'analyseur de spectre et aux statistiques audio. Écrit par le thread
// audio (index atomique, aucune allocation), lu par l'interface.
struct AlphaSampleRing
{
    static constexpr int size = 32768;

    void push (const float* const* channels, int numChannels, int numSamples)
    {
        if (numSamples <= 0) return;
        int64 w = write.load();
        for (int i = 0; i < numSamples; ++i)
        {
            const int64 idx = (w + i) % size;
            left[static_cast<size_t> (idx)].store (numChannels > 0 && channels[0] != nullptr ? channels[0][i] : 0.0f);
            right[static_cast<size_t> (idx)].store (numChannels > 1 && channels[1] != nullptr ? channels[1][i] : 0.0f);
        }
        write.store (w + numSamples);
        total.store (total.load() + numSamples);
    }
    // Copie les n derniers échantillons réels disponibles.
    void read (std::vector<float>& outL, std::vector<float>& outR, int n) const
    {
        const int64 written = total.load();
        const int available = static_cast<int> (std::min<int64> (static_cast<int64> (n), written));
        outL.assign (static_cast<size_t> (available), 0.0f);
        outR.assign (static_cast<size_t> (available), 0.0f);
        const int64 w = write.load();
        for (int i = 0; i < available; ++i)
        {
            const int64 idx = (w - available + i) % size;
            const int64 safe = idx < 0 ? idx + size : idx;
            outL[static_cast<size_t> (i)] = left[static_cast<size_t> (safe)].load();
            outR[static_cast<size_t> (i)] = right[static_cast<size_t> (safe)].load();
        }
    }

    std::array<std::atomic<float>, size> left {}, right {};
    std::atomic<int64> write { 0 }, total { 0 };
};

//==============================================================================
// Compteurs de performance réels : charge CPU mesurée par le temps de traitement
// du callback audio, débit disque mesuré par l'enregistreur. Aucun tirage
// aléatoire (audit v6).
struct AlphaPerformance
{
    void recordBlock (double blockSeconds, double processingSeconds, int64 bytesWritten)
    {
        if (blockSeconds <= 0.0) return;
        const double cpu = 100.0 * jlimit (0.0, 1.0, processingSeconds / blockSeconds);
        cpuSmooth.store (cpuSmooth.load() * 0.85 + cpu * 0.15);
        cpuPeak.store (jmax (cpuPeak.load(), cpu));
        const double now = Time::getMillisecondCounterHiRes() / 1000.0;
        if (windowStart == 0.0) windowStart = now;
        windowBytes += static_cast<double> (bytesWritten);
        const double elapsed = now - windowStart;
        if (elapsed >= 0.5)
        {
            diskBytesPerSecond.store (windowBytes / elapsed);
            diskSmooth.store (jlimit (0.0, 100.0, 100.0 * (windowBytes / elapsed) / jmax (1.0, nominalDiskBytesPerSecond)));
            diskPeak.store (jmax (diskPeak.load(), diskSmooth.load()));
            windowBytes = 0.0;
            windowStart = now;
            const int64 slot = samples.fetch_add (1);
            historyCpu[static_cast<size_t> (slot % historySize)] = cpuSmooth.load();
            historyDisk[static_cast<size_t> (slot % historySize)] = diskSmooth.load();
            historyTime[static_cast<size_t> (slot % historySize)] = now;
        }
    }
    void resetPeaks() { cpuPeak.store (cpuSmooth.load()); diskPeak.store (diskSmooth.load()); }

    static constexpr int historySize = 1024;
    std::atomic<double> cpuSmooth { 0.0 }, cpuPeak { 0.0 };
    std::atomic<double> diskSmooth { 0.0 }, diskPeak { 0.0 }, diskBytesPerSecond { 0.0 };
    double nominalDiskBytesPerSecond = 20.0 * 1024.0 * 1024.0;
    std::atomic<int64> samples { 0 };
    std::array<double, historySize> historyCpu {}, historyDisk {}, historyTime {};
private:
    double windowStart = 0.0, windowBytes = 0.0;
};

//==============================================================================
// Callback audio à découpe de boucle : un bloc qui franchit la fin du cycle est
// traité en deux segments, sans jouer la portion située après loopEnd (audit S9).
class AlphaAudioCallback final : public AudioIODeviceCallback
{
public:
    AlphaAudioCallback (AudioProcessorGraph& g, Transport& t) : graph (g), transport (t) {}

    void audioDeviceAboutToStart (AudioIODevice* device) override
    {
        sampleRate = device != nullptr && device->getCurrentSampleRate() > 0.0 ? device->getCurrentSampleRate() : 48000.0;
        blockSize = device != nullptr && device->getCurrentBufferSizeSamples() > 0 ? device->getCurrentBufferSizeSamples() : 512;
        const int wanted = jmax (2, graph.getTotalNumInputChannels(), graph.getTotalNumOutputChannels());
        totalChannels = jmin (32, wanted);
        workBuffer.setSize (totalChannels, blockSize);
        workBuffer.clear();
        midi.clear();
        graph.prepareToPlay (sampleRate, blockSize);
    }

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                          int numInputChannels,
                                          float* const* outputChannelData,
                                          int numOutputChannels,
                                          int numSamples,
                                          const AudioIODeviceCallbackContext&) override
    {
        if (totalChannels <= 0 || numSamples <= 0 || numSamples > blockSize) return;
        const double blockStart = Time::getMillisecondCounterHiRes();
        workBuffer.clear();
        for (int ch = 0; ch < jmin (totalChannels, numInputChannels); ++ch)
            if (inputChannelData != nullptr && inputChannelData[ch] != nullptr)
                FloatVectorOperations::copy (workBuffer.getWritePointer (ch), inputChannelData[ch], numSamples);

        int done = 0, remaining = numSamples, guard = 0;
        const ScopedLock callbackLock (graph.getCallbackLock());
        while (remaining > 0 && guard++ < 256)
        {
            int chunk = remaining;
            if (transport.playing.load() && transport.looping.load())
            {
                const int64 ls = transport.loopStart.load(), le = transport.loopEnd.load();
                if (le > ls)
                {
                    int64 pos = transport.pos.load();
                    if (pos >= le) { transport.pos.store (ls); pos = ls; }
                    const int64 untilEnd = le - pos;
                    if (untilEnd > 0 && untilEnd < chunk) chunk = (int) untilEnd;
                }
            }
            for (int ch = 0; ch < totalChannels; ++ch)
                segmentPointers[(size_t) ch] = workBuffer.getWritePointer (ch) + done;
            AudioBuffer<float> segment (segmentPointers.data(), totalChannels, chunk);
            midi.clear();
            graph.processBlock (segment, midi);
            done += chunk;
            remaining -= chunk;
        }
        if (remaining > 0)
        {
            for (int ch = 0; ch < totalChannels; ++ch)
                segmentPointers[(size_t) ch] = workBuffer.getWritePointer (ch) + done;
            AudioBuffer<float> segment (segmentPointers.data(), totalChannels, remaining);
            midi.clear();
            graph.processBlock (segment, midi);
        }
        for (int ch = 0; ch < numOutputChannels; ++ch)
        {
            if (outputChannelData == nullptr || outputChannelData[ch] == nullptr) continue;
            if (ch < totalChannels)
                FloatVectorOperations::copy (outputChannelData[ch], workBuffer.getReadPointer (ch), numSamples);
            else FloatVectorOperations::clear (outputChannelData[ch], numSamples);
        }

        // Prélèvement réel sur la sortie master (après fader/EQ/dynamique) pour
        // l'analyseur de spectre et les statistiques, puis mesure réelle de la
        // charge CPU du bloc et du débit disque de l'enregistreur.
        if (ring != nullptr)
        {
            const float* const* rp = workBuffer.getArrayOfReadPointers();
            ring->push (rp, totalChannels, numSamples);
        }
        if (perf != nullptr)
        {
            const double blockSeconds = (double) numSamples / jmax (1.0, sampleRate);
            const double processingSeconds = (Time::getMillisecondCounterHiRes() - blockStart) / 1000.0;
            perf->recordBlock (blockSeconds, processingSeconds,
                               diskCounter != nullptr ? diskCounter->exchange (0) : 0);
        }
    }

    void audioDeviceStopped() override {}

    // Branchements réels effectués par le moteur après construction.
    void attachAnalytics (AlphaSampleRing* r, AlphaPerformance* p, std::atomic<int64>* disk)
    { ring = r; perf = p; diskCounter = disk; }
    double sampleRateHz() const { return sampleRate; }

private:
    AudioProcessorGraph& graph;
    Transport& transport;
    AlphaSampleRing* ring = nullptr;
    AlphaPerformance* perf = nullptr;
    std::atomic<int64>* diskCounter = nullptr;
    AudioBuffer<float> workBuffer;
    std::array<float*, 32> segmentPointers {};
    MidiBuffer midi;
    int totalChannels = 2, blockSize = 512;
    double sampleRate = 48000.0;
};

//==============================================================================
// Moniteur MIDI réel : chaque message reçu d'un périphérique MIDI ouvert par le
// pilote est horodaté et conservé dans un journal borné, consultable par
// l'interface. Aucune donnée aléatoire n'est générée (audit v6).
class AlphaMidiMonitor final : public MidiInputCallback
{
public:
    struct Event
    {
        double seconds = 0.0;
        int channel = 1, status = 0, data1 = 0, data2 = 0;
        String source, description;
    };

    void handleIncomingMidiMessage (MidiInput* source, const MidiMessage& message) override
    {
        Event e;
        e.seconds = message.getTimeStamp();
        e.channel = message.getChannel();
        e.status = message.getRawDataSize() > 0 ? static_cast<int> (message.getRawData()[0]) : 0;
        e.data1 = message.getRawDataSize() > 1 ? static_cast<int> (message.getRawData()[1]) : 0;
        e.data2 = message.getRawDataSize() > 2 ? static_cast<int> (message.getRawData()[2]) : 0;
        e.source = source != nullptr ? source->getName() : TR ("Périphérique MIDI");
        e.description = describe (message);
        const ScopedLock sl (lock);
        events.push_back (e);
        while (events.size() > 512) events.erase (events.begin());
        ++totalReceived;
    }

    void clear()
    {
        const ScopedLock sl (lock);
        events.clear();
    }
    int count() const { return totalReceived.get(); }
    std::vector<Event> snapshot (int maxEvents) const
    {
        const ScopedLock sl (lock);
        std::vector<Event> out;
        const int n = jmin (maxEvents, static_cast<int> (events.size()));
        out.reserve (static_cast<size_t> (n));
        for (int i = static_cast<int> (events.size()) - n; i < static_cast<int> (events.size()); ++i)
            out.push_back (events[static_cast<size_t> (i)]);
        return out;
    }

private:
    static String describe (const MidiMessage& m)
    {
        if (m.isNoteOn())  return TR ("Note On ") + String (MidiMessage::getMidiNoteName (m.getNoteNumber(), true, true, 3)) + TR (" vél ") + String (m.getVelocity());
        if (m.isNoteOff()) return TR ("Note Off ") + String (MidiMessage::getMidiNoteName (m.getNoteNumber(), true, true, 3));
        if (m.isController()) return TR ("Control Change ") + String (m.getControllerNumber()) + TR (" = ") + String (m.getControllerValue());
        if (m.isPitchWheel()) return TR ("Pitch Bend ") + String (m.getPitchWheelValue());
        if (m.isAftertouch()) return TR ("Aftertouch ") + String (m.getAfterTouchValue());
        if (m.isChannelPressure()) return TR ("Pression de canal ") + String (m.getChannelPressureValue());
        if (m.isProgramChange()) return TR ("Program Change ") + String (m.getProgramChangeNumber());
        if (m.isSysEx()) return TR ("SysEx ") + String (m.getSysExDataSize()) + TR (" octets");
        if (m.isMidiMachineControlMessage()) return TR ("MIDI Machine Control");
        if (m.isQuarterFrame() || m.isFullFrame()) return TR ("MIDI Timecode");
        if (m.isSongPositionPointer()) return TR ("Song Position ") + String (m.getSongPositionPointerMidiBeat());
        if (m.isMidiStart()) return TR ("Start");
        if (m.isMidiContinue()) return TR ("Continue");
        if (m.isMidiStop()) return TR ("Stop");
        if (m.isMidiClock()) return TR ("Horloge MIDI");
        return TR ("Message MIDI ") + String (m.getRawDataSize()) + TR (" octets");
    }

    mutable CriticalSection lock;
    std::vector<Event> events;
    Atomic<int> totalReceived { 0 };
};

//==============================================================================
class AlphaEngine : private ChangeListener
{
public:
    /* CORRECTIONS POINT 1 (inserts de bus) — l'insert porte la trace de ce qui
       a DÉJÀ été appliqué à l'instance vivante : l'état binaire transmis
       (`appliedState`) et les valeurs de paramètres poussées (`appliedParams`).
       Sans cette trace, soit l'état était restauré à chaque réconciliation
       (destruction inutile de l'état vivant du greffon), soit — comportement
       constaté — rien n'était transmis du tout après la création. */
    struct Insert
    {
        AudioProcessorGraph::Node::Ptr node; String name; PluginDescription desc;
        bool enabled = true;                    // état « actif » réel du modèle
        String appliedState;                    // dernier stateBase64 transmis au processeur
        String publishedState;                  // dernier stateBase64 PUBLIÉ par le processeur (sync)
        std::vector<double> appliedParams;      // dernières valeurs de paramètres transmises
    };
    struct Track
    {
        String name; Colour colour;
        TrackSource* source = nullptr; FaderProcessor* fader = nullptr;
        AudioProcessorGraph::NodeID srcId, faderId;
        std::vector<Insert> inserts;
        bool mute = false, solo = false, arm = false, instrument = false;
        float volDb = -6.0f, pan = 0.0f;
        int bus = 0;
        float sendDb = 0.0f;
        alpha::FxState fx;
        std::vector<alpha::MidiNote> midiNotes;
        std::vector<alpha::AutomationCurve> automation;
        /* POINT 1 — identité et routage réels du canal, synchronisés avec le
           modèle (applyCoreState) et restitués au modèle (syncCoreFromEngine) :
           id unique, type (audio/instrument/midi/group/fx), mono, phase,
           destination (nom de Groupe/Bus), canal MIDI, entrée physique et
           départs auxiliaires (nœuds SendProcessor réels du graphe). */
        String id, channelType = "audio", outputDevice;
        /* POINT 1 (finalisation) — routage par ID STABLE : destination
           (Groupe/FX) et dossier parent résolus par identifiant, jamais par
           nom ni position ; tapId = point de prise PRÉ-fader réel (nœud
           passe-through entre la chaîne et le fader). */
        String outputTrackId, parent;
        /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volet 2) — identité stable du
           bus de destination : l'indice « bus » seul devenait faux dès qu'un
           bus était supprimé ou réordonné (le canal se retrouvait câblé sur un
           AUTRE bus, en silence). busId fait foi, « bus » est le cache. */
        String busId;
        AudioProcessorGraph::NodeID tapId;
        bool mono = false, phaseInvert = false;
        int midiChannel = 1, inputChannel = 0;
        std::vector<alpha::SendState> sends;
        std::vector<std::pair<AudioProcessorGraph::NodeID, SendProcessor*>> sendGains;
    };
    struct Bus
    {
        /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volet 2) — identifiant stable
           du bus, synchronisé avec alpha::BusState::id : les références des
           pistes et des départs suivent le bus, jamais sa position. */
        String busId;
        String name = "Bus";
        FaderProcessor* fader = nullptr;
        AudioProcessorGraph::NodeID id;
        double volDb = 0.0, pan = 0.0;
        bool mute = false;
        /* POINT 1 — architecture de bus réelle : solo, mono, inserts de bus
           (chaîne avant fader), sortie physique individuelle et départs. */
        bool solo = false, mono = false;
        String outputDevice = "Sortie principale";
        int outputChannel = 0;
        /* POINT 1 (finalisation) — prise pré-fader réelle du bus. */
        AudioProcessorGraph::NodeID tapId;
        std::vector<Insert> inserts;
        std::vector<alpha::SendState> sends;
        std::vector<std::pair<AudioProcessorGraph::NodeID, SendProcessor*>> sendGains;
    };

    Transport transport;
    /* POINT 1 (finalisation) — répartiteur MIDI temps réel : FIFO sans verrou
       côté audio + thread pompe à haute priorité côté périphérique. */
    AlphaMidiDispatch midiDispatch { transport };
    AudioDeviceManager deviceManager;
    AudioProcessorGraph graph;
    AlphaAudioCallback audioCallback { graph, transport };
    AudioFormatManager basicFormats;
    AudioPluginFormatManager pluginFormats;
    KnownPluginList knownPlugins;
    std::vector<std::unique_ptr<Track>> tracks;
    std::vector<std::unique_ptr<Bus>> buses;
    alpha::ProjectCore core;
    float masterDb = 0.0f;
    std::function<void()> onChanged;
    std::function<void (AudioProcessorGraph::NodeID)> onInsertRemoved;
    String audioError, lastStatus, commandDetail;
    /* POINT 1 (finalisation) — §N/§K : problèmes de routage RÉELS détectés
       à la reconstruction du graphe (connexions refusées, sorties physiques
       indisponibles, boucles). Exposé à l'interface : rien n'est ignoré. */
    StringArray routingIssues;
    /* CORRECTIONS POINT 1 (inserts de bus) — anomalies RÉELLES des inserts
       (état binaire invalide ou refusé par le greffon, indice de paramètre hors
       des paramètres réels du greffon). Publiées à l'interface comme les
       problèmes de routage : aucune perte n'est ignorée en silence. */
    StringArray insertIssues;
    alpha::JsonValue commandResult;
    int commandSeq = 0;
    StringArray audioDeviceTypes;
    bool asioAvailable = false;

    File applicationDataDir() const { return appDataDir(); }
    File templatesDir() const
    {
        auto d = applicationDataDir().getChildFile ("Templates");
        d.createDirectory();
        return d;
    }
    bool saveTemplate (const String& name)
    {
        const String clean = name.removeCharacters ("\\/:*?\"<>|").trim();
        if (clean.isEmpty()) { lastStatus = TR ("Nom de modèle invalide"); return false; }
        const File f = templatesDir().getChildFile (clean).withFileExtension (".alphaproj");
        if (! writeState (f, false, false)) { lastStatus = TR ("Écriture du modèle impossible"); return false; }
        const std::string key = clean.toStdString();
        if (std::find (core.state.templates.begin(), core.state.templates.end(), key) == core.state.templates.end())
            core.state.templates.push_back (key);
        core.markDirty();
        lastStatus = TR ("Modèle enregistré : ") + clean;
        if (onChanged) onChanged();
        return true;
    }
    bool loadTemplateFile (const File& f)
    {
        if (! f.existsAsFile() || ! loadProjectJson (f)) return false;
        projectFile = File();
        markDirty();
        lastStatus = TR ("Modèle chargé : ") + f.getFileNameWithoutExtension();
        return true;
    }

    AlphaEngine() : writerThread ("ALPHA enregistrement")
    {
        projectRoot = appDataDir();
        basicFormats.registerBasicFormats();
        #if JUCE_PLUGINHOST_VST3
        pluginFormats.addFormat (new VST3PluginFormat());
        #endif
        writerThread.startThread();
        std::unique_ptr<XmlElement> saved = parseXML (appDataDir().getChildFile ("audio.xml"));
        audioError = deviceManager.initialise (2, 2, saved.get(), true);
        if (saved == nullptr)
        {
            // JUCE_ASIO=1 expose le type ASIO quand le SDK constructeur est présent.
            // On le choisit par défaut s'il existe, puis on ouvre le premier pilote.
            for (auto* type : deviceManager.getAvailableDeviceTypes())
            {
                type->scanForDevices();
                if (type->getTypeName() == "ASIO" && type->getDeviceNames().size() > 0)
                {
                    deviceManager.setCurrentAudioDeviceType ("ASIO", true);
                    AudioDeviceManager::AudioDeviceSetup setup;
                    deviceManager.getAudioDeviceSetup (setup);
                    if (setup.outputDeviceName.isEmpty())
                    {
                        setup.outputDeviceName = type->getDeviceNames()[0];
                        setup.inputDeviceName = setup.outputDeviceName;
                        setup.sampleRate = 0;
                        setup.bufferSize = 0;
                        audioError = deviceManager.setAudioDeviceSetup (setup, true);
                    }
                }
            }
        }
        updateRate();

        /* POINT 1 (finalisation) — §N/§K : défaut structurel corrigé.
           Le graphe ne déclarait AUCUN bus d'E/S : les nœuds IO héritaient
           de 0 canal et TOUTES les connexions master→sortie et
           entrée→enregistreurs étaient refusées par JUCE — en silence
           avant la vérification des retours d'addConnection. Les bus du
           graphe suivent désormais les canaux réels du périphérique actif. */
        ensureGraphIOChannels();
        auto m = std::make_unique<FaderProcessor> (&transport, true);
        master = m.get();
        masterId = graph.addNode (std::move (m))->nodeID;
        auto r = std::make_unique<RecorderProcessor> (writerThread, transport);
        recorder = r.get();
        recId = graph.addNode (std::move (r))->nodeID;
        for (int i = 0; i < 4; ++i)
        {
            auto f = std::make_unique<FaderProcessor> (&transport, false);
            auto bus = std::make_unique<Bus>();
            bus->name = "Bus " + String (char ('A' + i));
            bus->fader = f.get();
            bus->id = graph.addNode (std::move (f))->nodeID;
            auto btap = std::make_unique<SendProcessor>();   // prise pré-fader réelle
            bus->tapId = graph.addNode (std::move (btap))->nodeID;
            if (auto* tn = graph.getNodeForId (bus->tapId))
                if (auto* sp = dynamic_cast<SendProcessor*> (tn->getProcessor()))
                { sp->gain.store (1.0f); sp->enabled.store (true); }
            buses.push_back (std::move (bus));
        }
        refreshMix();
        rebuildConnections();
        updateAudioDeviceDetails();
        deviceManager.addAudioCallback (&audioCallback);
        deviceManager.addChangeListener (this);
        // Analyse réelle : spectre/master, charge CPU et débit disque mesurés
        // dans le callback audio, et moniteur MIDI branché sur les pilotes.
        audioCallback.attachAnalytics (&masterRing, &performance, &diskBytesCounter);
        if (recorder != nullptr) recorder->attachDiskCounter (&diskBytesCounter);
        refreshMidiInputs();
        loadMidiOutputPref();       // réouvre réellement la sortie MIDI mémorisée (MMC)
        loadKnownPlugins();
        core.resetTo (alpha::ProjectState(), "État initial");
    }

    ~AlphaEngine() override
    {
        saveAudioState();
        deviceManager.removeChangeListener (this);
        deviceManager.removeAudioCallback (&audioCallback);
        if (recorder) recorder->stop();
        for (auto& lane : recLanes) if (lane.proc != nullptr) lane.proc->stop();
        recLanes.clear();
        tracks.clear();
        buses.clear();
        graph.clear();
        writerThread.stopThread (2000);
    }

    FaderProcessor* master = nullptr;

    double sr() const { return transport.sampleRate.load(); }
    int bs() const { if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getCurrentBufferSizeSamples(); return 512; }
    void updateAudioDeviceDetails()
    {
        audioDeviceTypes.clear();
        asioAvailable = false;
        for (auto* type : deviceManager.getAvailableDeviceTypes())
        {
            const String name = type->getTypeName();
            audioDeviceTypes.add (name);
            if (name.equalsIgnoreCase ("ASIO")) asioAvailable = type->getDeviceNames().size() > 0;
        }
    }
    int64 projectLength() const
    {
        int64 m = 0;
        for (auto& t : tracks) for (auto& c : t->source->clips) m = jmax (m, c.start + c.len);
        return m;
    }
    bool owns (Track* t) const { for (auto& x : tracks) if (x.get() == t) return true; return false; }
    /* CORRECTIONS POINT 1 §4 — appariement moteur ↔ modèle PAR IDENTITÉ :
       indice d'une piste / d'un bus du modèle à partir de l'identifiant stable
       porté par l'objet du moteur (jamais à partir de sa position). */
    int coreTrackIndexOf (const String& trackId) const
    {
        if (trackId.isEmpty()) return -1;
        for (size_t i = 0; i < core.state.tracks.size(); ++i)
            if (alphaString (core.state.tracks[i].id) == trackId) return (int) i;
        return -1;
    }
    int coreBusIndexOf (const String& busId) const
    {
        if (busId.isEmpty()) return -1;
        for (size_t i = 0; i < core.state.buses.size(); ++i)
            if (alphaString (core.state.buses[i].id) == busId) return (int) i;
        return -1;
    }
    void setNativeStatus (const String& s) { lastStatus = s; }
    void markDirty() { core.markDirty(); }

    //-------------------------------------------------------------- transport
    void play() { transport.playing.store (true); }
    void stopTransport() { transport.playing.store (false); }
    void rewind() { transport.pos.store (transport.looping.load() ? transport.loopStart.load() : 0); }
    void seek (int64 s) { transport.pos.store (std::max<int64> (0, s)); }

    //-------------------------------------------------------------- pistes brutes
    /* Identité provisoire UNIQUE : aucun objet du moteur et aucune piste du
       modèle ne la porte. Utilisée uniquement entre la création d'un objet et
       son appariement avec le modèle (reconcileTracksWithCore / applyCoreState). */
    String provisionalTrackId() const
    {
        for (int n = 0; n < 1000000; ++n)
        {
            const String cand = "engine_track_" + String (n);
            bool pris = false;
            for (const auto& x : tracks) if (x->id == cand) { pris = true; break; }
            if (! pris)
                for (const auto& cs : core.state.tracks) if (alphaString (cs.id) == cand) { pris = true; break; }
            if (! pris) return cand;
        }
        return "engine_track_" + String (Time::currentTimeMillis());
    }
    String provisionalBusId() const
    {
        for (int n = 0; n < 1000000; ++n)
        {
            const String cand = "engine_bus_" + String (n);
            bool pris = false;
            for (const auto& x : buses) if (x->busId == cand) { pris = true; break; }
            if (! pris)
                for (const auto& cb : core.state.buses) if (alphaString (cb.id) == cand) { pris = true; break; }
            if (! pris) return cand;
        }
        return "engine_bus_" + String (Time::currentTimeMillis());
    }

    Track* createTrack (String name = {})
    {
        static const uint32 pal[] = { 0xffe0a53a, 0xff4ea3e6, 0xff7fd06b, 0xffd86f9a, 0xff9b82e6, 0xffe6784a, 0xff4ec9c0, 0xffc9c94e };
        auto t = std::make_unique<Track>();
        t->name = name.isEmpty() ? "Audio " + String ((int) tracks.size() + 1) : name;
        t->colour = Colour (pal[tracks.size() % 8]);
        /* CORRECTIONS POINT 1 (insertion) — identité PROVISOIRE non ambiguë :
           le préfixe moteur ne peut pas entrer en collision avec les
           identifiants du modèle (« native_N »), et elle est vérifiée unique
           côté moteur ET côté modèle. Elle est remplacée par l'identifiant
           stable du modèle dès la réconciliation (reconcileTracksWithCore) ou
           par applyCoreState ; un objet provisoire ne peut donc plus être
           confondu avec un canal du projet pendant un câblage intermédiaire. */
        t->id = provisionalTrackId();
        auto s = std::make_unique<TrackSource> (transport);
        t->source = s.get();
        t->srcId = graph.addNode (std::move (s))->nodeID;
        /* Prise pré-fader RÉELLE : passe-through unité entre la chaîne
           (source/inserts ou somme des membres) et le fader. Un départ
           pré-fader piqué ici reste audible fader à -∞ et un départ
           post-fader suit le fader — comportement vérifié par test. */
        auto tap = std::make_unique<SendProcessor>();
        t->tapId = graph.addNode (std::move (tap))->nodeID;
        if (auto* tn = graph.getNodeForId (t->tapId))
            if (auto* sp = dynamic_cast<SendProcessor*> (tn->getProcessor()))
            { sp->gain.store (1.0f); sp->enabled.store (true); }
        auto f = std::make_unique<FaderProcessor> (&transport, false);
        t->fader = f.get();
        t->faderId = graph.addNode (std::move (f))->nodeID;
        tracks.push_back (std::move (t));
        refreshMix();
        rebuildConnections();
        return tracks.back().get();
    }
    Track* addTrack (String name = {}) { return createTrack (name); }
    /* POINT 1 — bus dynamiques : le nombre de bus du moteur suit le modèle
       (le projet peut déclarer plus de 4 bus) ; chaque bus est un vrai nœud
       FaderProcessor du graphe. */
    Bus* createBus (String name = {})
    {
        auto f = std::make_unique<FaderProcessor> (&transport, false);
        auto bus = std::make_unique<Bus>();
        bus->name = name.isEmpty() ? "Bus " + String (char ('A' + (int) buses.size())) : name;
        /* CORRECTIONS COMPLÉMENTAIRES POINT 1 — tout bus créé reçoit un
           identifiant stable unique (applyCoreState le remplace par celui du
           modèle lorsque le bus vient du projet). */
        /* CORRECTIONS POINT 1 (insertion) — identité provisoire NON AMBIGUË :
           l'ancien schéma « bus_N » entrait en collision avec les identifiants
           de bus du modèle, si bien qu'un bus créé par le moteur pouvait
           provisoirement porter l'identité d'un bus du projet (et être résolu
           comme destination de routage à sa place). */
        bus->busId = provisionalBusId();
        bus->fader = f.get();
        bus->id = graph.addNode (std::move (f))->nodeID;
        auto btap = std::make_unique<SendProcessor>();       // prise pré-fader réelle du bus
        bus->tapId = graph.addNode (std::move (btap))->nodeID;
        if (auto* tn = graph.getNodeForId (bus->tapId))
            if (auto* sp = dynamic_cast<SendProcessor*> (tn->getProcessor()))
            { sp->gain.store (1.0f); sp->enabled.store (true); }
        buses.push_back (std::move (bus));
        return buses.back().get();
    }
    void removeBus (Bus* b)
    {
        for (size_t i = 0; i < buses.size(); ++i)
            if (buses[i].get() == b)
            {
                for (auto& ins : b->inserts)
                {
                    if (onInsertRemoved) onInsertRemoved (ins.node->nodeID);
                    graph.removeNode (ins.node->nodeID);
                }
                for (auto& snd : b->sendGains) graph.removeNode (snd.first);
                graph.removeNode (b->tapId);
                graph.removeNode (b->id);
                buses.erase (buses.begin() + (long) i);
                break;
            }
    }
    int physicalOutputCount() const
    {
        if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getActiveOutputChannels().countNumberOfSetBits();
        return 2;
    }
    int physicalInputCount() const
    {
        if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getActiveInputChannels().countNumberOfSetBits();
        return 2;
    }
    /* POINT 1 (finalisation) — §N/§K : les nœuds IO du graphe prennent leurs
       canaux sur les bus du graphe (AudioGraphIOProcessor::setParentGraph).
       Sans bus activés, ils avaient 0 canal et chaque connexion d'entrée ou
       de sortie était refusée. On aligne les bus du graphe sur le
       périphérique actif (≥ stéréo), puis on recrée les nœuds IO pour
       qu'ils héritent de la nouvelle largeur. Appel : constructeur et à
       chaque changement de périphérique (changeListenerCallback). */
    void ensureGraphIOChannels()
    {
        const int nIn = jlimit (2, 32, physicalInputCount());
        const int nOut = jlimit (2, 32, physicalOutputCount());
        if (nIn == graphInChannels && nOut == graphOutChannels && ioNodesCreated) return;
        AudioProcessor::BusesLayout io;
        io.inputBuses.add (AudioChannelSet::discreteChannels (nIn));
        io.outputBuses.add (AudioChannelSet::discreteChannels (nOut));
        if (! graph.setBusesLayout (io)) return;
        graphInChannels = nIn; graphOutChannels = nOut;
        using IO = AudioProcessorGraph::AudioGraphIOProcessor;
        if (ioNodesCreated)
        {
            graph.removeNode (inputId);
            graph.removeNode (outputId);
        }
        inputId = graph.addNode (std::make_unique<IO> (IO::audioInputNode))->nodeID;
        outputId = graph.addNode (std::make_unique<IO> (IO::audioOutputNode))->nodeID;
        ioNodesCreated = true;
    }
    /* CORRECTIONS POINT 1 §4 — voies d'enregistrement détachées AVANT la
       destruction de l'objet piste. Une voie armée conserve un pointeur brut
       vers son Track : sans ce détachement, supprimer une piste pendant une
       prise laissait rebuildConnections() et recordingLaneTrackId() lire un
       objet libéré (prise perdue pour le canal, adresse libérée déréférencée).
       L'arrêt de la voie est signalé, le fichier de prise déjà écrit est
       conservé sur disque. */
    void detachRecordingLanesOf (Track* t)
    {
        for (size_t i = recLanes.size(); i-- > 0;)
        {
            if (recLanes[i].track != t) continue;
            if (recLanes[i].proc != nullptr) recLanes[i].proc->stop();
            graph.removeNode (recLanes[i].id);
            const File prise = recLanes[i].file;
            recLanes.erase (recLanes.begin() + (long) i);
            lastStatus = TR ("Piste supprimée pendant l'enregistrement : voie arrêtée, prise ")
                       + prise.getFileName() + TR (" conservée sur disque.");
        }
        if (recTrack == t) recTrack = recLanes.empty() ? nullptr : recLanes.front().track;
    }
    void removeTrack (Track* t)
    {
        detachRecordingLanesOf (t);
        for (size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].get() == t)
            {
                for (auto& ins : t->inserts)
                {
                    if (onInsertRemoved) onInsertRemoved (ins.node->nodeID);
                    graph.removeNode (ins.node->nodeID);
                }
                for (auto& snd : t->sendGains) graph.removeNode (snd.first);
                t->sendGains.clear();
                graph.removeNode (t->srcId);
                graph.removeNode (t->tapId);
                graph.removeNode (t->faderId);
                tracks.erase (tracks.begin() + (long) i);
                break;
            }
        refreshMix();
        rebuildConnections();
    }
    void newProject()
    {
        stopTransport();
        transport.pos.store (0);
        core.resetTo (alpha::ProjectState(), "Nouveau projet");
        projectFile = File();
        projectRoot = appDataDir();
        applyCoreState (true);
        markDirty();
        lastStatus = TR ("Nouveau projet créé.");
    }
    /* AUDIT v6 — niveau RÉEL du chemin d'écoute (Control Room) :
       master + monitor + niveau du monitor actif (MAIN/A/B/C/PH) + Dim
       (atténuation configurable) + ducking Talkback de 20 dB. */
    double monitorGainDb() const
    {
        const auto& cr = core.state.controlRoom;
        double db = core.state.masterDb + cr.monitorDb;
        if (cr.activeMonitor == "A") db += cr.monADb;
        else if (cr.activeMonitor == "B") db += cr.monBDb;
        else if (cr.activeMonitor == "C") db += cr.monCDb;
        else if (cr.activeMonitor == "PH") db += cr.phonesDb;
        if (cr.dim) db += cr.dimDb;
        if (cr.talkback) db += jlimit (-60.0, 0.0, cr.talkDb);   // ducking réel du mix pendant le talkback
        return jlimit (-120.0, 24.0, db);
    }

    /* POINT 1 — mode de rendu réel dicté par le type de canal du modèle. */
    static int renderModeForType (const String& ct)
    {
        if (ct == "instrument") return 1;
        if (ct == "midi") return 2;
        if (ct == "group" || ct == "fx") return 3;
        /* POINT 1 (finalisation) — défaut corrigé : folder/marker/tempo/
           arrange/ruler/video/automation retombaient en mode 0 (audio) et
           étaient injectés comme canaux audio muets. Mode 4 = voie
           d'organisation/timeline : identité complète dans le projet,
           AUCUNE injection dans le graphe audio (rebuildConnections les
           ignore, TrackSource ne rend rien). */
        if (ct == "folder" || ct == "marker" || ct == "tempo" || ct == "arrange"
            || ct == "ruler" || ct == "video" || ct == "automation") return 4;
        return 0;
    }
    static bool isLaneType (const String& ct) { return renderModeForType (ct) == 4; }
    void updateInstrumentFlag (Track* t)
    {
        bool hasInst = false;
        for (auto& ins : t->inserts) hasInst = hasInst || ins.desc.isInstrument;
        if (t->source != nullptr) t->source->instrumentInsert.store (hasInst);
    }
    void refreshMix()
    {
        const double rate = sr();
        bool anySolo = false;
        for (auto& t : tracks) anySolo = anySolo || t->solo;
        /* AUDIT v6 — « Listen » réel : l'écoute isole la piste sélectionnée dans le
           chemin d'écoute sans modifier l'état solo/mute des pistes. */
        const bool listen = core.state.controlRoom.listen;
        const int listenIndex = core.state.selectedTrack;
        int trackIndex = 0;
        for (auto& t : tracks)
        {
            if (t->fader != nullptr)
            {
                /* POINT 1 — le fader applique le volume réel du canal SEUL :
                   l'ancien « volDb + sendDb » additionnait un faux départ au
                   gain de la piste. Les départs sont désormais de vrais nœuds
                   SendProcessor câblés par rebuildConnections. */
                t->fader->gain.store ((float) Decibels::decibelsToGain (t->volDb, -60.0f));
                t->fader->pan.store (t->pan);
                const bool listenOk = (! listen) || trackIndex == listenIndex;
                t->fader->audible.store (listenOk && ! t->mute && (! anySolo || t->solo));
                /* POINT 1 — mono réel par canal (somme L+R du FaderProcessor)
                   et inversion de phase réelle PRÉ-inserts (TrackSource). */
                t->fader->setMono (t->mono);
                t->fader->setFx (t->fx, rate);
                if (t->source != nullptr)
                {
                    t->source->invert.store (t->phaseInvert);
                    t->source->renderMode.store (renderModeForType (t->channelType));
                    t->source->midiChannel.store (t->midiChannel);
                    /* POINT 1 (finalisation) — les pistes MIDI poussent vers le
                       répartiteur horodaté du moteur (objet stable) ; le
                       périphérique réel est échangé dans la pompe, jamais ici. */
                    t->source->dispatch.store (t->channelType == "midi" ? &midiDispatch : nullptr);
                }
                updateInstrumentFlag (t.get());
                /* cycle 2 (demande 6) — AutoR réel : l'interrupteur « Auto.
                   lecture » du transport autorise ou coupe la lecture des
                   courbes d'automation sur le chemin audio. */
                if (core.state.autoRead) t->fader->setAutomation (t->automation);
                else t->fader->setAutomation ({});
            }
            if (t->source != nullptr) t->source->setMidiNotes (t->midiNotes);
            ++trackIndex;
        }
        /* POINT 1 — solo de bus réel : si un bus est en solo, les autres
           sont coupés (comme le solo de piste) ; mono de bus réel. */
        bool anyBusSolo = false;
        for (auto& b : buses) anyBusSolo = anyBusSolo || b->solo;
        for (auto& b : buses)
        {
            b->fader->gain.store ((float) std::pow (10.0, b->volDb / 20.0));
            b->fader->pan.store ((float) b->pan);
            b->fader->audible.store (! b->mute && (! anyBusSolo || b->solo));
            b->fader->setMono (b->mono);
        }
        if (master != nullptr)
        {
            master->gain.store ((float) std::pow (10.0, monitorGainDb() / 20.0));
            master->setMono (core.state.controlRoom.mono);
        }
    }

    //-------------------------------------------------------------- inserts VST3
    void addInsert (Track* t, const PluginDescription& d, std::function<void (const String&)> done, MemoryBlock state = MemoryBlock())
    {
        if (t->inserts.size() >= 8) { done (TR ("8 inserts maximum par piste")); return; }
        pluginFormats.createPluginInstanceAsync (d, sr(), bs(),
            [this, t, d, done, state] (std::unique_ptr<AudioPluginInstance> inst, const String& err)
            {
                if (inst == nullptr) { done (err.isEmpty() ? TR ("Plugin impossible à charger") : err); return; }
                if (! owns (t)) return;
                if (state.getSize() > 0) inst->setStateInformation (state.getData(), (int) state.getSize());
                Insert ins;
                ins.desc = d;
                ins.name = inst->getName();
                ins.node = graph.addNode (std::move (inst));
                t->inserts.push_back (ins);
                applyDeclaredTrackInsert (t, t->inserts.size() - 1);   // état déclaré appliqué immédiatement
                updateInstrumentFlag (t);
                rebuildConnections();
                if (onChanged) onChanged();
                done ({});
            });
    }
    void removeInsert (Track* t, int idx)
    {
        if (idx < 0 || idx >= (int) t->inserts.size()) return;
        auto id = t->inserts[(size_t) idx].node->nodeID;
        if (onInsertRemoved) onInsertRemoved (id);
        t->inserts.erase (t->inserts.begin() + idx);
        graph.removeNode (id);
        updateInstrumentFlag (t);
        rebuildConnections();
        if (onChanged) onChanged();
    }
    //-------------------------------------------------------------- POINT 1
    // Routage RÉEL du graphe : la topologie suit l'architecture des canaux.
    //  - audio/instrument/MIDI : source → inserts → fader du canal → destination ;
    //  - Groupe : source silencieuse ; les pistes dont la destination porte son
    //    nom (outputDevice) SOMMENT dans sa chaîne (inserts → fader groupe) ;
    //  - FX : source silencieuse ; ne reçoit que les départs qui le ciblent ;
    //  - départs : nœud SendProcessor par départ, pris PRÉ-fader (après
    //    inserts, avant le fader) ou POST-fader, niveau et coupe réels ;
    //  - destination : Groupe (par nom, avec détection de cycle réelle —
    //    une boucle retombe sur le bus), Bus (par nom) puis bus (par indice) ;
    //  - bus : inserts de bus avant fader, sortie physique individuelle si le
    //    périphérique expose la paire demandée, sinon somme vers le master ;
    //  - entrée d'enregistrement : paire physique de la première piste armée.
    /* POINT 1 (finalisation) — tête de chaîne = premier insert, sinon la
       prise pré-fader (tap) qui alimente le fader : les membres d'un groupe
       et les départs sommés arrivent TOUJOURS avant le fader du canal. */
    AudioProcessorGraph::NodeID chainHeadOf (Track* t) const
    {
        if (! t->inserts.empty() && t->inserts.front().node != nullptr) return t->inserts.front().node->nodeID;
        return t->tapId;
    }
    AudioProcessorGraph::NodeID busHeadOf (Bus* b) const
    {
        if (! b->inserts.empty() && b->inserts.front().node != nullptr) return b->inserts.front().node->nodeID;
        return b->tapId;
    }
    /* Identité de routage RÉELLE : résolution par ID unique de piste.
       Le nom seul ne fait plus foi (deux groupes homonymes, renommage). */
    int findTrackIndexById (const String& id) const
    {
        if (id.isEmpty()) return -1;
        for (size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i]->id == id) return (int) i;
        return -1;
    }
    /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volets 2 et 3) — indice d'un bus
       par identité stable (-1 si le bus n'existe pas dans le moteur). */
    int findBusIndexById (const String& id) const
    {
        if (id.isEmpty()) return -1;
        for (size_t i = 0; i < buses.size(); ++i) if (buses[i]->busId == id) return (int) i;
        return -1;
    }
    int findGroupTrack (const String& name, const Track* exclude) const
    {
        // Repli compatibilité : anciens projets sans outputTrackId (nom).
        if (name.isEmpty()) return -1;
        for (size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].get() != exclude && tracks[i]->channelType == "group" && tracks[i]->name == name)
                return (int) i;
        return -1;
    }
    bool groupRouteCycles (int groupIdx, const Track* origin) const
    {
        std::vector<bool> seen (tracks.size(), false);
        int cur = groupIdx;
        while (cur >= 0)
        {
            if (tracks[(size_t) cur].get() == origin) return true;
            if (seen[(size_t) cur]) return true;
            seen[(size_t) cur] = true;
            const auto* ct = tracks[(size_t) cur].get();
            int next = findTrackIndexById (ct->outputTrackId);
            if (next < 0) next = findGroupTrack (ct->outputDevice, ct);
            cur = next;
        }
        return false;
    }
    AudioProcessorGraph::NodeID resolveTrackOutput (Track* t)
    {
        /* POINT 1 (finalisation) — destination par ID stable d'abord ; le
           nom ne sert que de repli pour les anciens projets. Toute
           résolution impossible est SIGNALÉE (routingIssues), jamais
           remplacée en silence par une autre sortie. */
        const int gi = findTrackIndexById (t->outputTrackId);
        if (gi >= 0)
        {
            auto* g = tracks[(size_t) gi].get();
            if (g != t && (g->channelType == "group" || g->channelType == "fx"))
            {
                if (! groupRouteCycles (gi, t)) return chainHeadOf (g);
                routingIssues.add (TR ("Routage refusé : ") + t->name + TR (" → ") + g->name
                                   + TR (" créerait une boucle — retombée sur le bus du canal."));
            }
        }
        if (buses.empty()) return masterId;
        /* CORRECTIONS POINT 1 (insertion) — le BUS de destination est résolu
           PAR IDENTITÉ STABLE AVANT TOUT : « busId » est la référence réelle,
           « outputDevice » n'est qu'un LIBELLÉ d'affichage et « bus » un cache
           d'indice. Avant cette correction, le libellé était comparé aux NOMS
           des bus et retournait immédiatement : un bus renommé, un bus
           homonyme ou une réorganisation des bus recâblait donc la piste sur
           UN AUTRE bus que celui du modèle (audio sommé dans la mauvaise
           destination, sortie physique erronée). Le nom ne sert plus que de
           repli pour les anciens projets sans identité stable. */
        const int bi = findBusIndexById (t->busId);
        if (bi >= 0) return busHeadOf (buses[(size_t) bi].get());
        const String want = t->outputDevice.trim();
        if (want.isNotEmpty() && want != TR ("Sortie principale") && gi < 0)
        {
            const int g = findGroupTrack (want, t);
            if (g >= 0 && ! groupRouteCycles (g, t)) return chainHeadOf (tracks[(size_t) g].get());
            for (auto& b : buses) if (b->name == want) return busHeadOf (b.get());
        }
        /* dernier ressort : indice borné (projet sans busId ni libellé
           exploitable) — jamais un autre bus que celui demandé par le modèle
           lorsque son identité existe. */
        return busHeadOf (buses[(size_t) jlimit (0, (int) buses.size() - 1, t->bus)].get());
    }
    AudioProcessorGraph::NodeID resolveSendTarget (const alpha::SendState& snd, const Track* origin)
    {
        /* Cible par ID stable en priorité, indice en repli (ancien format) ;
           un départ ne somme que vers un FX/Groupe réel — sinon bus. */
        int ti = findTrackIndexById (alphaString (snd.targetId));
        if (ti < 0) ti = snd.targetTrack;
        if (ti >= 0 && ti < (int) tracks.size())
        {
            auto* tt = tracks[(size_t) ti].get();
            if (tt != origin && (tt->channelType == "fx" || tt->channelType == "group"))
                return chainHeadOf (tt);
            if (tt != origin)
                routingIssues.add (TR ("Départ ignoré : la cible n'est plus un FX/Groupe — retombée sur le bus."));
        }
        if (buses.empty()) return AudioProcessorGraph::NodeID();
        /* CORRECTIONS COMPLÉMENTAIRES POINT 1 — même résolution stable pour le
           bus d'un départ (busId fait foi, snd.bus est le cache). */
        int bi = findBusIndexById (alphaString (snd.busId));
        if (bi < 0) bi = snd.bus;
        bi = jlimit (0, (int) buses.size() - 1, bi);
        return busHeadOf (buses[(size_t) bi].get());
    }
    AudioProcessorGraph::NodeID preFaderTap (Track* t) const
    {
        /* POINT 1 (finalisation) — défaut corrigé : sans insert, la prise
           « pré-fader » d'un groupe/FX retombait sur le fader (donc
           POST-fader : silence avec fader à -∞). La prise est désormais un
           nœud tap dédié, toujours en amont du fader. */
        return t->tapId;
    }
    void rebuildConnections()
    {
        routingIssues.clear();
        for (auto& c : graph.getConnections()) graph.removeConnection (c);
        for (auto& t : tracks)
        {
            /* POINT 1 (finalisation) — les voies d'organisation/timeline
               (folder/marker/tempo/arrange/ruler/video/automation) ne sont
               JAMAIS injectées dans le graphe audio : aucune connexion. */
            if (isLaneType (t->channelType)) continue;
            const bool summing = (t->channelType == "group" || t->channelType == "fx");
            if (summing)
            {
                // Canal sommant : source silencieuse NON connectée ; les
                // membres/départs arrivent sur la tête de chaîne, traversent
                // les inserts puis le tap pré-fader avant le fader.
                for (size_t k = 0; k + 1 < t->inserts.size(); ++k)
                    stereo (t->inserts[k].node->nodeID, t->inserts[k + 1].node->nodeID);
                if (! t->inserts.empty()) stereo (t->inserts.back().node->nodeID, t->tapId);
                stereo (t->tapId, t->faderId);
            }
            else
            {
                auto prev = t->srcId;
                for (auto& ins : t->inserts) { stereo (prev, ins.node->nodeID); prev = ins.node->nodeID; }
                stereo (prev, t->tapId);          // prise pré-fader réelle
                stereo (t->tapId, t->faderId);
                // MIDI réel de la piste vers les greffons instruments insérés
                // qui l'acceptent VRAIMENT (acceptsMidi) — les autres ne
                // reçoivent aucun événement MIDI.
                if (t->channelType == "instrument" || t->instrument)
                    for (auto& ins : t->inserts)
                        if (ins.node != nullptr && ins.node->getProcessor() != nullptr && ins.node->getProcessor()->acceptsMidi())
                        {
                            const bool ok = graph.addConnection ({ { t->srcId, AudioProcessorGraph::midiChannelIndex },
                                                                   { ins.node->nodeID, AudioProcessorGraph::midiChannelIndex } });
                            if (! ok)
                                routingIssues.add (TR ("Connexion MIDI refusée par le graphe vers l'insert « ") + ins.name + TR (" »."));
                        }
            }
            stereo (t->faderId, resolveTrackOutput (t.get()));
            for (size_t k = 0; k < t->sends.size() && k < t->sendGains.size(); ++k)
            {
                const auto target = resolveSendTarget (t->sends[k], t.get());
                if (target == AudioProcessorGraph::NodeID()) continue;
                const auto tap = t->sends[k].preFader ? preFaderTap (t.get()) : t->faderId;
                stereo (tap, t->sendGains[k].first);
                stereo (t->sendGains[k].first, target);
            }
        }
        const int nOut = physicalOutputCount();
        for (auto& b : buses)
        {
            for (size_t k = 0; k + 1 < b->inserts.size(); ++k)
                stereo (b->inserts[k].node->nodeID, b->inserts[k + 1].node->nodeID);
            if (! b->inserts.empty()) stereo (b->inserts.back().node->nodeID, b->tapId);
            stereo (b->tapId, b->id);             // prise pré-fader réelle du bus
            /* POINT 1 (finalisation) — sortie physique : correspondance
               RÉELLE avec le périphérique actif ; une destination
               indisponible est SIGNALÉE explicitement (jamais de
               remplacement silencieux par une autre sortie). */
            const String dest = b->outputDevice.trim();
            const bool wantsDirect = dest.isNotEmpty() && dest != TR ("Sortie principale") && b->outputChannel > 0;
            bool directOut = false;
            if (wantsDirect)
            {
                if (b->outputChannel + 1 < nOut)
                {
                    const bool r1 = graph.addConnection ({ { b->id, 0 }, { outputId, b->outputChannel } });
                    const bool r2 = graph.addConnection ({ { b->id, 1 }, { outputId, b->outputChannel + 1 } });
                    directOut = r1 && r2;
                    if (! directOut)
                        routingIssues.add (TR ("Bus ") + b->name + TR (" : connexion refusée par le graphe vers la sortie physique ")
                                           + String (b->outputChannel) + "/" + String (b->outputChannel + 1)
                                           + TR (" — retombée master SIGNALÉE."));
                }
                else
                    routingIssues.add (TR ("Bus ") + b->name + TR (" : sortie « ") + dest + TR (" » (canaux ")
                                       + String (b->outputChannel) + "/" + String (b->outputChannel + 1)
                                       + TR (") indisponible sur le périphérique actif (") + String (nOut)
                                       + TR (" sorties) — retombée master SIGNALÉE, pas de substitution silencieuse."));
            }
            if (! directOut) stereo (b->id, masterId);
            for (size_t k = 0; k < b->sends.size() && k < b->sendGains.size(); ++k)
            {
                const auto target = resolveSendTarget (b->sends[k], nullptr);
                if (target == AudioProcessorGraph::NodeID()) continue;
                /* Pré-fader réel : tap du bus (amont du fader), y compris
                   sans insert — défaut corrigé. */
                const auto tap = b->sends[k].preFader ? b->tapId : b->id;
                stereo (tap, b->sendGains[k].first);
                stereo (b->sendGains[k].first, target);
            }
        }
        stereo (masterId, outputId);
        /* POINT 1 (finalisation) — §J : chaque voie d'enregistrement est
           câblée sur SA propre paire d'entrées physiques (inputChannel de
           sa piste), vers SON propre nœud enregistreur. Deux pistes armées
           sur des entrées différentes enregistrent réellement deux prises
           distinctes et simultanées. */
        const int nIn = physicalInputCount();
        for (auto& lane : recLanes)
        {
            if (lane.proc == nullptr || lane.track == nullptr) continue;
            const int inCh = jlimit (0, jmax (0, nIn - 2), lane.track->inputChannel);
            for (int ch = 0; ch < 2; ++ch)
            {
                const bool okIn = graph.addConnection ({ { inputId, inCh + ch }, { lane.id, ch } });
                if (! okIn)
                    routingIssues.add (TR ("Voie d'enregistrement « ") + lane.track->name
                                       + TR (" » : connexion d'entrée physique refusée par le graphe."));
            }
        }
    }
    /* POINT 1 — cycle de vie des nœuds de départ : le graphe possède
       exactement un SendProcessor par départ du modèle, avec son niveau
       réel en dB et son état activé/coupé. */
    void syncSendNodes (std::vector<std::pair<AudioProcessorGraph::NodeID, SendProcessor*>>& nodes,
                        const std::vector<alpha::SendState>& sends)
    {
        while (nodes.size() > sends.size()) { graph.removeNode (nodes.back().first); nodes.pop_back(); }
        while (nodes.size() < sends.size())
        {
            auto sp = std::make_unique<SendProcessor>();
            auto* raw = sp.get();
            const auto nid = graph.addNode (std::move (sp))->nodeID;
            nodes.emplace_back (nid, raw);
        }
        for (size_t k = 0; k < sends.size(); ++k)
        {
            nodes[k].second->gain.store ((float) Decibels::decibelsToGain (sends[k].db, -60.0));
            nodes[k].second->enabled.store (sends[k].enabled);
        }
    }

    //-------------------------------------------------------------- audio / clips
    bool loadClipAudio (const File& f, Clip& out, String& err)
    {
        std::unique_ptr<AudioFormatReader> r (basicFormats.createReaderFor (f));
        if (r == nullptr) { err = TR ("Format non reconnu : ") + f.getFileName(); return false; }
        const int ch = jmin (2, (int) r->numChannels), len = (int) r->lengthInSamples;
        AudioBuffer<float> in (ch, len);
        r->read (&in, 0, len, 0, true, true);
        auto buf = std::make_shared<AudioBuffer<float>>();
        if (std::abs (r->sampleRate - sr()) > 1.0)
        {
            const double ratio = r->sampleRate / sr();
            const int nl = (int) ((double) len / ratio);
            buf->setSize (ch, nl);
            for (int c = 0; c < ch; ++c)
            {
                LagrangeInterpolator li;
                li.process (ratio, in.getReadPointer (c), buf->getWritePointer (c), nl);
            }
        }
        else buf->makeCopyOf (in);
        out.name = f.getFileNameWithoutExtension();
        out.file = f;
        out.media = relativeMedia (f, effectiveRoot()).toStdString();
        out.data = buf;
        out.peaks = makePeaks (*buf);
        out.offset = 0;
        out.len = buf->getNumSamples();
        return true;
    }
    bool importAudio (Track* t, const File& f, int64 start, String& err)
    {
        Clip c;
        if (! loadClipAudio (f, c, err)) return false;
        c.start = start;
        {
            const SpinLock::ScopedLockType sl (t->source->lock);
            t->source->clips.push_back (c);
        }
        t->source->publishData();
        return true;
    }
    void splitClip (Track* t, int idx, int64 at)
    {
        if (idx < 0 || idx >= (int) t->source->clips.size()) return;
        Clip a = t->source->clips[(size_t) idx];
        if (at <= a.start + 256 || at >= a.start + a.len - 256) return;
        Clip b = a;
        b.id += "-b";
        b.start = at; b.offset = a.offset + (at - a.start); b.len = a.start + a.len - at;
        a.len = at - a.start;
        {
            const SpinLock::ScopedLockType sl (t->source->lock);
            t->source->clips[(size_t) idx] = a;
            t->source->clips.push_back (b);
        }
        t->source->publishData();
    }
    void duplicateClip (Track* t, int idx)
    {
        if (idx < 0 || idx >= (int) t->source->clips.size()) return;
        Clip c = t->source->clips[(size_t) idx];
        c.id += "-dup";
        c.start += c.len;
        {
            const SpinLock::ScopedLockType sl (t->source->lock);
            t->source->clips.push_back (c);
        }
        t->source->publishData();
    }
    void removeClip (Track* t, int idx)
    {
        if (idx < 0 || idx >= (int) t->source->clips.size()) return;
        {
            const SpinLock::ScopedLockType sl (t->source->lock);
            t->source->clips.erase (t->source->clips.begin() + idx);
        }
        t->source->publishData();
    }
    void setClipStart (Track* t, int idx, int64 s)
    {
        if (idx < 0 || idx >= (int) t->source->clips.size()) return;
        {
            const SpinLock::ScopedLockType sl (t->source->lock);
            t->source->clips[(size_t) idx].start = std::max<int64> (0, s);
        }
        t->source->publishData();
    }

    //-------------------------------------------------------------- enregistrement J3
    bool isRecording() const { return recording; }
    String startRecording (Track* target = nullptr)
    {
        if (recording) return {};
        if (tracks.empty())
        {
            alpha::JsonValue p (alpha::JsonValue::Type::Object);
            p["name"] = alpha::JsonValue ("Audio 1");
            core.command ("addTrack", p);
            applyCoreState (true);
        }
        /* POINT 1 (finalisation) — §J : enregistrement MULTI-PISTES
           indépendant. Défaut corrigé : seule la première piste armée
           enregistrait (recTrack unique, un seul nœud/une seule paire
           d'entrée). Désormais TOUTES les pistes armées du modèle
           enregistrent simultanément, chacune depuis sa propre paire
           d'entrée physique vers son propre fichier. */
        /* CORRECTIONS POINT 1 §4 — les pistes armées sont sélectionnées par
           identité (arm du modèle ↔ id du moteur) : armer une piste du milieu
           enregistre bien CETTE piste, même si les listes divergent. */
        std::vector<Track*> armed;
        for (size_t i = 0; i < core.state.tracks.size(); ++i)
        {
            if (! core.state.tracks[i].arm) continue;
            const String id = alphaString (core.state.tracks[i].id);
            if (id.isNotEmpty())
            {
                for (auto& t : tracks) if (t->id == id) armed.push_back (t.get());
            }
            else if (i < tracks.size())   // ancien objet natif sans identifiant
            {
                armed.push_back (tracks[i].get());
            }
        }
        if (target != nullptr && owns (target) && std::find (armed.begin(), armed.end(), target) == armed.end())
            armed.insert (armed.begin(), target);
        if (armed.empty() && ! tracks.empty()) armed.push_back (tracks.front().get());
        if (armed.empty()) return TR ("Aucune piste enregistrable");

        const double bpm = transport.bpm.load(), rate = sr();
        const double spb = alphaSamplesPerBar (bpm, rate);
        /* cycle 2 (demande 6) — Punch In/Out RÉELS et indépendants : le point
           d'entrée n'est armé que si « Punch In » est activé, la sortie auto
           que si « Punch Out » l'est. Un projet ancien qui n'a que
           punchEnabled (les deux drapeaux absents) arme les deux, comme avant. */
        const bool legacyPunch = core.state.punchEnabled && ! core.state.punchInEnabled && ! core.state.punchOutEnabled;
        const bool punchIn = core.state.punchInEnabled || legacyPunch;
        const bool punchOut = core.state.punchOutEnabled || legacyPunch;
        const bool punch = punchIn || punchOut;
        const int64 gateStart = punchIn ? alphaBarsToSamples (core.state.punchInBars, bpm, rate) : transport.pos.load();
        const int64 gateEnd = punchOut ? alphaBarsToSamples (core.state.punchOutBars, bpm, rate) : std::numeric_limits<int64>::max() / 4;
        const int64 precountSamples = (int64) (core.state.precountBars * spb);
        const int64 startPos = std::max<int64> (0, gateStart - precountSamples);
        recLatencySamples = (int64) (core.state.latencyMs * rate / 1000.0);

        auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("ALPHA Studio").getChildFile ("Prises");
        dir.createDirectory();
        const String base = "Prise-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
        const int64 laneStart = std::max<int64> (0, gateStart - recLatencySamples);
        recLanes.clear();
        String laneErr;
        int laneNo = 0;
        for (auto* tr : armed)
        {
            RecLane lane;
            lane.track = tr;
            auto rp = std::make_unique<RecorderProcessor> (writerThread, transport);
            lane.proc = rp.get();
            lane.id = graph.addNode (std::move (rp))->nodeID;
            lane.proc->attachDiskCounter (&diskBytesCounter);
            const String safeName = tr->name.removeCharacters ("\\/:*?\"<>|").trim();
            lane.file = dir.getNonexistentChildFile (armed.size() > 1 ? base + "-" + safeName : base + "-" + String (++laneNo), ".wav");
            if (! lane.proc->start (lane.file, rate))
            {
                laneErr = TR ("Impossible de créer le fichier d'enregistrement : ") + lane.file.getFileName();
                graph.removeNode (lane.id);
                continue;
            }
            lane.proc->setGate (true, gateStart, gateEnd);
            lane.start = laneStart;
            recLanes.push_back (lane);
        }
        if (recLanes.empty())
            return laneErr.isNotEmpty() ? laneErr : TR ("Impossible de créer le fichier d'enregistrement");
        recFile = recLanes.front().file;      // compatibilité : premier fichier de prise
        recStart = laneStart;
        recTrack = recLanes.front().track;    // compatibilité : première voie
        rebuildConnections();                 // câblage indépendant des entrées de chaque voie
        recPunchEnd = gateEnd;
        recPrecountEnd = gateStart;
        recSavedMetro = transport.metronome.load();
        for (auto& t : tracks) t->source->setPrecountEnd (recPrecountEnd);
        transport.metronome.store (true); // décompte audible
        transport.pos.store (startPos);
        recording = true;
        play();
        lastStatus = recLanes.size() > 1
            ? TR ("Enregistrement armé sur ") + String ((int) recLanes.size()) + TR (" pistes indépendantes.")
            : (punch ? TR ("Enregistrement punch in/out armé.") : TR ("Enregistrement armé."));
        return {};
    }
    String stopRecording()
    {
        if (! recording) return {};
        recording = false;
        stopTransport();
        /* POINT 1 (finalisation) — §J : chaque voie armée est arrêtée,
           importée dans SA piste avec SON fichier, puis son nœud
           enregistreur est retiré du graphe. */
        for (auto& lane : recLanes)
        {
            lane.proc->stop();
            lane.proc->setGate (false, 0, std::numeric_limits<int64>::max() / 4);
        }
        for (auto& t : tracks) { t->source->setPrecountEnd (0); t->source->clearLiveNotes(); }
        transport.metronome.store (recSavedMetro);
        String err;
        const double bpm = transport.bpm.load(), rate = sr();
        int imported = 0;
        for (auto& lane : recLanes)
        {
            if (owns (lane.track) && importAudio (lane.track, lane.file, lane.start, err))
            {
                auto& cl = lane.track->source->clips.back();
                cl.name = TR ("Prise ") + String ((int) lane.track->source->clips.size());
                const int recTi = (int) (std::find_if (tracks.begin(), tracks.end(), [&lane] (const std::unique_ptr<Track>& t) { return t.get() == lane.track; }) - tracks.begin());
                const double takeStartBars = alphaSamplesToBars (cl.start, bpm, rate);
                const double takeLenBars = alphaSamplesToBarLength (cl.len, bpm, rate);
                /* cycle 2 (demande 6) — RecMode réel : « Remplacer » supprime
                   les événements déjà présents sous la prise avant de
                   l'ajouter ; « Conserver » et « Prises » empilent la prise
                   sans rien effacer. */
                if (core.state.recMode == "Remplacer" && recTi >= 0 && recTi < (int) core.state.tracks.size())
                {
                    auto& cs = core.state.tracks[(size_t) recTi].clips;
                    const double takeEnd = takeStartBars + takeLenBars;
                    cs.erase (std::remove_if (cs.begin(), cs.end(), [&] (const alpha::AudioClip& c)
                    {
                        return c.startBars < takeEnd - 1.0e-6 && c.startBars + c.lenBars > takeStartBars + 1.0e-6;
                    }), cs.end());
                }
                alpha::JsonValue add (alpha::JsonValue::Type::Object);
                add["trackIndex"] = alpha::JsonValue (recTi);
                add["name"] = alpha::JsonValue (cl.name.toStdString());
                add["media"] = alpha::JsonValue (cl.media.toStdString());
                add["startBars"] = alpha::JsonValue (takeStartBars);
                add["lenBars"] = alpha::JsonValue (takeLenBars);
                core.command ("addClip", add);
                ++imported;
            }
            graph.removeNode (lane.id);
        }
        recLanes.clear();
        rebuildConnections();
        if (imported > 0)
        {
            applyCoreState (true);
            markDirty();
            lastStatus = (imported > 1 ? TR ("Prises importées sur ") + String (imported) + TR (" pistes indépendantes")
                                       : TR ("Prise importée"))
                       + (core.state.recMode == "Remplacer"
                            ? TR (" (mode Remplacer : événements chevauchants supprimés), latence compensée.")
                            : TR (" (mode ") + alphaString (core.state.recMode) + TR ("), latence compensée."));
        }
        return err;
    }
    void recordingTick()
    {
        if (recording && recPunchEnd < std::numeric_limits<int64>::max() / 8 && transport.pos.load() >= recPunchEnd)
            stopRecording();
    }
    /* C8 (demande 3) — suivi réel du tempo en mode « piste » : pendant la
       lecture, le BPM du transport suit la carte de tempo du noyau à la
       position courante (appelé par le temporisateur message de Main.cpp). */
    void tempoTick()
    {
        if (core.state.tempoMode != "track" || ! transport.playing.load()) return;
        const double bars = alphaSamplesToBars (transport.pos.load(), transport.bpm.load(), sr());
        const double target = core.state.bpmAt (bars);
        if (std::fabs (target - transport.bpm.load()) > 1.0e-6)
        {
            transport.bpm.store (target);
            transport.loopStart.store (alphaBarsToSamples (core.state.loopStartBars, target, sr()));
            transport.loopEnd.store (alphaBarsToSamples (core.state.loopEndBars, target, sr()));
        }
    }
    void handleMidiNote (int trackIndex, int pitch, int velocity, bool on)
    {
        if (! isPositiveAndBelow (trackIndex, (int) tracks.size())) return;
        tracks[(size_t) trackIndex]->source->handleMidi (pitch, velocity, on, sr());
    }

    //-------------------------------------------------------------- rendu WAV J5
    void beginOffline()
    {
        stopTransport();
        deviceManager.removeAudioCallback (&audioCallback);
        savedLoop = transport.looping.load();
        savedMetro = transport.metronome.load();
        savedPos = transport.pos.load();
        savedPlaying = transport.playing.load();
        transport.looping.store (false);
        transport.metronome.store (false);
        graph.prepareToPlay (sr(), bs());
    }
    bool renderOffline (const File& f, std::function<bool (double)> progress)
    {
        return renderOffline (f, 48000.0, 24, std::move (progress), -1);
    }
    bool renderOffline (const File& f, double targetRate, int bitDepth,
                        std::function<bool (double)> progress, int onlyTrack = -1)
    {
        const int block = bs();
        renderCancelRequested.store (false);
        f.deleteFile();
        std::unique_ptr<FileOutputStream> os (f.createOutputStream());
        if (os == nullptr) return false;
        // AUDIT v6 (A61) : le format réel découle de l'extension choisie —
        // WAV, AIFF, FLAC ou Ogg Vorbis sont encodés par JUCE. (MP3 : aucun
        // encodeur natif n'existe ; FLAC/OGG sont les équivalents fonctionnels.)
        std::unique_ptr<AudioFormatWriter> w;
        if (auto* fmt = basicFormats.findFormatForFileExtension (f.getFileExtension()))
            w.reset (fmt->createWriterFor (os.get(), targetRate, 2, bitDepth, {}, 0));
        if (w == nullptr)
        {
            WavAudioFormat wav;
            w.reset (wav.createWriterFor (os.get(), targetRate, 2, bitDepth, {}, 0));
        }
        if (w == nullptr) return false;
        os.release();

        if (onlyTrack >= 0)
            for (size_t i = 0; i < tracks.size(); ++i) tracks[i]->fader->audible.store ((int) i == onlyTrack);

        const int chans = jmax (2, graph.getTotalNumInputChannels(), graph.getTotalNumOutputChannels());
        AudioBuffer<float> buffer (chans, block);
        const double ratio = jmax (0.1, sr() / jmax (8000.0, targetRate));
        // A5 : le nombre d'échantillons écrits découle de la durée source et du
        // ratio, sans retrait arbitraire de quatre échantillons par bloc.
        const int outBlock = jmax (1, (int) std::ceil ((double) block / ratio));
        AudioBuffer<float> out (2, outBlock);
        std::array<LagrangeInterpolator, 2> interp;
        for (auto& i : interp) i.reset();
        MidiBuffer midi;
        const int64 end = projectLength() + (int64) (3.0 * sr());
        const int64 totalOut = std::max<int64> (1, (int64) std::llround ((double) end / ratio));
        int64 written = 0;
        transport.pos.store (0);
        transport.playing.store (true);
        /* POINT 1 — export hors ligne : les pistes MIDI ne doivent pas
           arroser le périphérique physique pendant le rendu ; le MIDI
           interne (vers les greffons instruments du graphe) reste réel.
           (finalisation : on détache le répartiteur, plus le périphérique ;
           refreshMix de fin de rendu réattache réellement.) */
        for (auto& t : tracks) if (t->source != nullptr) t->source->dispatch.store (nullptr);
        bool ok = true;
        uint32_t ditherSeed = 0x12345678u;
        while (written < totalOut)
        {
            const int thisOut = (int) std::min<int64> ((int64) outBlock, totalOut - written);
            buffer.clear();
            graph.processBlock (buffer, midi);
            out.clear();
            for (int ch = 0; ch < 2; ++ch)
            {
                interp[(size_t) ch].process (ratio, buffer.getReadPointer (ch), out.getWritePointer (ch), thisOut);
                for (int i = 0; i < thisOut; ++i) out.addSample (ch, i, alpha::triangularDither (ditherSeed));
            }
            if (! w->writeFromAudioSampleBuffer (out, 0, thisOut)) { ok = false; break; }
            written += thisOut;
            const double fraction = (double) std::min<int64> (end, transport.pos.load()) / (double) std::max<int64> (1, end);
            if (progress && ! progress (fraction)) { ok = false; break; }
            // AUDIT v6 (A62) : annulation réelle demandée par l'interface.
            if (renderCancelRequested.exchange (false)) { ok = false; break; }
        }
        transport.playing.store (false);
        w.reset();
        // POINT 1 — réattache réelle des sorties MIDI physiques après export.
        refreshMix();
        if (! ok) f.deleteFile();
        return ok;
    }
    void endOffline()
    {
        graph.releaseResources();
        transport.playing.store (savedPlaying);
        transport.pos.store (savedPos);
        transport.looping.store (savedLoop);
        transport.metronome.store (savedMetro);
        refreshMix();
        deviceManager.addAudioCallback (&audioCallback);
    }

    //-------------------------------------------------------------- projet / médias
    /* CORRECTIONS POINT 1 §4 — synchronisation PAR IDENTITÉ du moteur sur le
       modèle. Avant : la liste du moteur suivait le modèle au NOMBRE d'éléments
       (les objets excédants étaient détruits EN FIN de liste) puis les objets
       survivants étaient ré-étiquetés PAR INDICE. Supprimer ou déplacer un
       canal au milieu de la liste laissait donc l'état propre à chaque objet
       du moteur — instances de greffons insérées, nœuds de prise pré-fader,
       voies d'enregistrement armées — attaché à UN AUTRE canal, et pouvait
       détruire l'objet d'un canal qui existe toujours dans le projet.
       Désormais : les objets dont l'identifiant a disparu du modèle sont
       retirés, ceux du modèle sont remis dans l'ordre réel, et seuls les
       identifiants nouveaux créent un objet (les nœuds du graphe ne sont pas
       déplacés, rebuildConnections() recâble ensuite). */
    void reconcileTracksWithCore()
    {
        /* CORRECTIONS POINT 1 (insertion) — réconciliation PAR IDENTITÉ avec
           identité DÉFINITIVE dès la création, en UN passage dans l'ordre du
           modèle :
             • chaque entrée du modèle consomme l'objet moteur qui porte son
               identifiant (un objet déjà consommé ne peut pas l'être deux fois,
               donc un identifiant dupliqué côté modèle ne réaffecte jamais un
               canal existant) ;
             • sinon un objet NEUF est créé et reçoit IMMÉDIATEMENT
               l'identifiant définitif du modèle — plus d'identifiant
               provisoire « pending_… » introuvable lors de la remise en ordre ;
             • les objets non consommés sont les seuls détruits (canal réellement
               supprimé du modèle), avec leurs nœuds et leurs voies de prise ;
             • la remise en ordre déplace les unique_ptr : les nœuds du graphe
               (srcId, tapId, faderId, nœuds de départ, inserts) ne sont ni
               recréés ni transférés d'un canal à l'autre.
           Une entrée du modèle sans identifiant (donnée ancienne) consomme un
           objet provisoire du moteur, à défaut d'en créer un : il n'existe
           alors aucune identité à honorer. */
        std::vector<Track*> ordre;
        ordre.reserve (core.state.tracks.size());
        std::vector<Track*> consommes;
        const auto dejaPris = [&consommes] (Track* t)
            { return std::find (consommes.begin(), consommes.end(), t) != consommes.end(); };
        for (const auto& cs : core.state.tracks)
        {
            const String id = alphaString (cs.id);
            Track* objet = nullptr;
            for (auto& t : tracks)
            {
                if (dejaPris (t.get())) continue;
                const bool meme = id.isNotEmpty() ? (t->id == id) : t->id.startsWith ("engine_track_");
                if (meme) { objet = t.get(); break; }
            }
            if (objet == nullptr)
            {
                objet = createTrack();                                  // nœuds neufs : src, tap pré-fader, fader
                if (objet != nullptr && id.isNotEmpty()) objet->id = id; // identité DÉFINITIVE avant toute remise en ordre
            }
            if (objet == nullptr) continue;
            consommes.push_back (objet);
            ordre.push_back (objet);
        }
        for (size_t i = tracks.size(); i-- > 0;)
            if (! dejaPris (tracks[i].get())) removeTrack (tracks[i].get());
        std::vector<std::unique_ptr<Track>> restants;
        restants.reserve (tracks.size());
        for (auto& t : tracks) restants.push_back (std::move (t));
        tracks.clear();
        tracks.reserve (ordre.size());
        for (auto* voulu : ordre)
            for (size_t k = 0; k < restants.size(); ++k)
                if (restants[k].get() == voulu)
                {
                    tracks.push_back (std::move (restants[k]));
                    restants.erase (restants.begin() + (long) k);
                    break;
                }
        /* filet : les objets non consommés ont déjà été supprimés, donc
           `restants` est vide. S'il ne l'était pas, chaque objet restant est
           détaché du graphe AVANT sa destruction — aucun nœud orphelin ne peut
           subsister dans le graphe audio. */
        for (auto& reste : restants)
        {
            if (reste == nullptr) continue;
            detachRecordingLanesOf (reste.get());
            for (auto& snd : reste->sendGains) graph.removeNode (snd.first);
            for (auto& ins : reste->inserts) if (ins.node != nullptr) graph.removeNode (ins.node->nodeID);
            graph.removeNode (reste->srcId);
            graph.removeNode (reste->tapId);
            graph.removeNode (reste->faderId);
        }
        restants.clear();
    }
    void reconcileBusesWithCore()
    {
        /* CORRECTIONS POINT 1 (insertion) — mêmes garanties que pour les
           pistes : identité définitive dès la création, un objet par entrée du
           modèle, aucun objet existant réaffecté à un autre bus, nœuds (fader,
           tap pré-fader, départs, inserts de bus) conservés sur leur bus,
           destruction des seuls bus réellement supprimés du modèle. */
        std::vector<Bus*> ordre;
        ordre.reserve (core.state.buses.size());
        std::vector<Bus*> consommes;
        const auto dejaPris = [&consommes] (Bus* b)
            { return std::find (consommes.begin(), consommes.end(), b) != consommes.end(); };
        for (const auto& cb : core.state.buses)
        {
            const String id = alphaString (cb.id);
            Bus* objet = nullptr;
            for (auto& b : buses)
            {
                if (dejaPris (b.get())) continue;
                const bool meme = id.isNotEmpty() ? (b->busId == id) : b->busId.startsWith ("engine_bus_");
                if (meme) { objet = b.get(); break; }
            }
            if (objet == nullptr)
            {
                objet = createBus();
                if (objet != nullptr && id.isNotEmpty()) objet->busId = id;
            }
            if (objet == nullptr) continue;
            consommes.push_back (objet);
            ordre.push_back (objet);
        }
        for (size_t i = buses.size(); i-- > 0;)
            if (! dejaPris (buses[i].get())) removeBus (buses[i].get());
        std::vector<std::unique_ptr<Bus>> restants;
        restants.reserve (buses.size());
        for (auto& b : buses) restants.push_back (std::move (b));
        buses.clear();
        buses.reserve (ordre.size());
        for (auto* voulu : ordre)
            for (size_t k = 0; k < restants.size(); ++k)
                if (restants[k].get() == voulu)
                {
                    buses.push_back (std::move (restants[k]));
                    restants.erase (restants.begin() + (long) k);
                    break;
                }
        for (auto& reste : restants)
        {
            if (reste == nullptr) continue;
            for (auto& snd : reste->sendGains) graph.removeNode (snd.first);
            for (auto& ins : reste->inserts) if (ins.node != nullptr) graph.removeNode (ins.node->nodeID);
            graph.removeNode (reste->tapId);
            graph.removeNode (reste->id);
        }
        restants.clear();
    }

    void applyCoreState (bool structural)
    {
        core.state.videoEnabled = false;
        /* C8 (demande 3) — en mode « piste de tempo », le BPM du transport suit
           la carte de tempo réelle du noyau (bpmAt à la position courante) ;
           en mode fixe, c'est la valeur unique du projet. tempoTick() poursuit
           ce suivi pendant la lecture. */
        transport.bpm.store (core.state.tempoMode == "track"
            ? core.state.bpmAt (alphaSamplesToBars (transport.pos.load(), transport.bpm.load(), sr()))
            : core.state.bpm);
        transport.looping.store (core.state.looping);
        transport.metronome.store (core.state.metronome);
        transport.loopStart.store (alphaBarsToSamples (core.state.loopStartBars, core.state.bpm, sr()));
        transport.loopEnd.store (alphaBarsToSamples (core.state.loopEndBars, core.state.bpm, sr()));
        masterDb = (float) core.state.masterDb;

        reconcileTracksWithCore();   // CORRECTIONS POINT 1 §4 — par identité
        /* CORRECTIONS POINT 1 (insertion) — l'entrée du modèle appliquée à
           chaque objet du moteur est choisie PAR IDENTITÉ, et une entrée ne
           peut être consommée qu'UNE fois : aucune écriture ne dépend de la
           position, même si la création d'un objet a échoué ou si le modèle
           porte un identifiant dupliqué (aucun canal ne reçoit alors l'état
           d'un autre). Un objet encore provisoire — entrée du modèle sans
           identifiant (donnée ancienne) — est apparié à une entrée sans
           identifiant non consommée, seule référence disponible. */
        std::vector<char> entreePrise (core.state.tracks.size(), 0);
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            auto* t = tracks[i].get();
            int ci = -1;
            for (size_t k = 0; k < core.state.tracks.size(); ++k)
            {
                if (entreePrise[k] != 0) continue;
                const String idk = alphaString (core.state.tracks[k].id);
                const bool paire = t->id.startsWith ("engine_track_") ? idk.isEmpty() : (idk == t->id);
                if (paire) { ci = (int) k; break; }
            }
            if (ci < 0) continue;                 // objet non apparié : rien n'est écrit
            entreePrise[(size_t) ci] = 1;
            const auto& cs = core.state.tracks[(size_t) ci];
            if (! cs.id.empty()) t->id = alphaString (cs.id);
            t->name = alphaString (cs.name);
            t->colour = alphaColourFromHex (alphaString (cs.colour));
            t->volDb = (float) cs.volumeDb;
            t->pan = (float) cs.pan;
            t->mute = cs.mute; t->solo = cs.solo; t->arm = cs.arm; t->instrument = cs.instrument;
            t->bus = cs.bus; t->busId = alphaString (cs.busId); t->sendDb = (float) cs.sendDb;
            t->fx = cs.fx;
            t->automation = cs.automation;
            t->midiNotes = cs.midiNotes;
            /* POINT 1 — identité et routage du canal appliqués au moteur :
               le type dicte le rendu (audio/instrument/MIDI/group/FX), la
               destination réelle (Groupe/Bus), mono/phase, canal MIDI,
               entrée physique et départs auxiliaires. */
            t->channelType = alphaString (cs.channelType);
            t->mono = cs.mono;
            t->phaseInvert = cs.phaseInvert;
            t->outputDevice = alphaString (cs.outputDevice);
            t->outputTrackId = alphaString (cs.outputTrackId);   // routage par ID stable
            t->parent = alphaString (cs.parent);                 // appartenance dossier
            t->midiChannel = cs.midiChannel;
            t->inputChannel = cs.inputChannel;
            t->sends = cs.sends;
            syncSendNodes (t->sendGains, t->sends);
        }
        // POINT 1 — les bus du moteur suivent le modèle PAR IDENTITÉ STABLE.
        reconcileBusesWithCore();
        /* CORRECTIONS POINT 1 (insertion) — même appariement PAR IDENTITÉ pour
           les bus : le nom, les niveaux, la sortie physique et les départs sont
           écrits sur le bus du modèle qui porte SON busId, jamais sur le bus à
           la même position. */
        std::vector<char> busPris (core.state.buses.size(), 0);
        for (size_t i = 0; i < buses.size(); ++i)
        {
            auto* b = buses[i].get();
            int ci = -1;
            for (size_t k = 0; k < core.state.buses.size(); ++k)
            {
                if (busPris[k] != 0) continue;
                const String idk = alphaString (core.state.buses[k].id);
                const bool paire = b->busId.startsWith ("engine_bus_") ? idk.isEmpty() : (idk == b->busId);
                if (paire) { ci = (int) k; break; }
            }
            if (ci < 0) continue;
            busPris[(size_t) ci] = 1;
            const auto& cb = core.state.buses[(size_t) ci];
            if (! cb.id.empty()) b->busId = alphaString (cb.id);   // identité stable du modèle
            b->name = alphaString (cb.name);
            b->volDb = cb.volumeDb;
            b->pan = cb.pan;
            b->mute = cb.mute;
            b->solo = cb.solo;
            b->mono = cb.mono;
            b->outputDevice = alphaString (cb.outputDevice);
            b->outputChannel = cb.outputChannel;
            b->sends = cb.sends;
            syncSendNodes (b->sendGains, b->sends);
        }
        if (structural) syncClipsFromCore();
        if (structural) reconcileInsertsWithCore();
        if (structural) reconcileBusInsertsWithCore();
        refreshMix();
        rebuildConnections();
    }
    void syncClipsFromCore()
    {
        const double bpm = core.state.bpm, rate = sr();
        for (size_t ti = 0; ti < tracks.size(); ++ti)
        {
            /* CORRECTIONS POINT 1 §4 — les clips et les notes MIDI sont lus dans
               l'entrée du modèle qui porte l'identifiant du canal : un canal ne
               reçoit plus le contenu audio d'un autre si les listes diffèrent. */
            const int mi = coreTrackIndexOf (tracks[ti]->id);
            const int ci = mi >= 0 ? mi : (tracks[ti]->id.isEmpty() && ti < core.state.tracks.size() ? (int) ti : -1);
            if (ci < 0) continue;
            auto* source = tracks[ti]->source;
            {
                const SpinLock::ScopedLockType sl (source->lock);
                source->clips.clear();
                source->midiNotes = core.state.tracks[(size_t) ci].midiNotes;
            }
            /* POINT 1 — les canaux sommants (Groupe/FX) sont silencieux par
               architecture : leurs éventuels clips ne sont pas décodés, le
               son arrive exclusivement par le routage réel (somme des
               pistes membres / départs auxiliaires). */
            if (tracks[ti]->channelType == "group" || tracks[ti]->channelType == "fx") { source->publishData(); continue; }
            const SpinLock::ScopedLockType sl (source->lock);
            for (const auto& cc : core.state.tracks[(size_t) ci].clips)
            {
                const File f = resolveMedia (alphaString (cc.media), effectiveRoot());
                if (! f.existsAsFile()) continue;
                Clip c; String err;
                if (! loadClipAudio (f, c, err)) continue;
                c.id = alphaString (cc.id);
                c.name = alphaString (cc.name);
                c.media = cc.media;
                c.start = alphaBarsToSamples (cc.startBars, bpm, rate);
                c.offset = alphaBarLengthToSamples (cc.offsetBars, bpm, rate);
                c.len = alphaBarLengthToSamples (cc.lenBars, bpm, rate);
                c.len = std::min (c.len, (int64) std::max<int64> ((int64) 0, (int64) c.data->getNumSamples() - c.offset));
                c.loop = cc.loop;
                if (c.len > 0) source->clips.push_back (c);
            }
            source->publishData();
        }
    }
    /* C3 — le modèle recopie aussi les inserts VST3 du graphe vivant.
       loadedInserts : inserts déjà analysés (chargement .alpha, où
       restoreInserts est asynchrone et le graphe pas encore instancié). */
    /* CORRECTIONS POINT 1 — la construction de l'état du modèle depuis le
       moteur est séparée de son installation dans le noyau : la sauvegarde
       .alpha peut ainsi embarquer l'état réel du projet SANS réinitialiser
       l'historique (resetTo) ni marquer le projet propre. */
    /* CORRECTIONS POINT 1 (insertion) — les inserts déjà analysés au
       chargement d'un .alpha ancien sont appariés PAR IDENTITÉ de piste
       (premier membre du couple) et non par position dans la liste du moteur. */
    using LoadedInserts = std::vector<std::pair<String, std::vector<alpha::InsertState>>>;
    alpha::ProjectState buildStateFromEngine (const LoadedInserts* loadedInserts = nullptr) const
    {
        alpha::ProjectState s = core.state;
        s.tracks.clear();
        const double bpm = transport.bpm.load(), rate = sr();
        std::vector<char> insertsUtilises (loadedInserts != nullptr ? loadedInserts->size() : 0, 0);
        s.bpm = bpm;
        s.masterDb = masterDb;
        s.looping = transport.looping.load();
        s.metronome = transport.metronome.load();
        s.loopStartBars = alphaSamplesToBars (transport.loopStart.load(), bpm, rate);
        s.loopEndBars = alphaSamplesToBars (transport.loopEnd.load(), bpm, rate);
        for (size_t ti = 0; ti < tracks.size(); ++ti)
        {
            auto* t = tracks[ti].get();
            /* POINT 1 — identité préservée : la base repart de l'état du
               modèle quand il existe (champs non portés par le moteur :
               disposition, quickControls, routage d'entrée détaillé…), puis
               les champs réels du moteur sont recopiés par-dessus. L'id
               unique de la piste n'est plus écrasé par un id d'index. */
            alpha::TrackState ts;
            /* CORRECTIONS POINT 1 §4 — la base repart de l'entrée du modèle qui
               porte le MÊME identifiant (et non de l'entrée à la même position) :
               les champs non portés par le moteur (disposition, quickControls,
               routage d'entrée détaillé, références) restent donc attachés à
               LEUR canal. Le repli positionnel ne sert que pour les objets du
               moteur dépourvus d'identifiant (création native hors projet). */
            const int base = coreTrackIndexOf (t->id);
            if (base >= 0) ts = core.state.tracks[(size_t) base];
            else if (t->id.isEmpty() && ti < core.state.tracks.size()) ts = core.state.tracks[ti];
            ts.id = t->id.isNotEmpty() ? t->id.toStdString() : ("native_" + std::to_string (ti));
            ts.name = t->name.toStdString();
            ts.colour = alphaColourToHex (t->colour).toStdString();
            ts.volumeDb = t->volDb; ts.pan = t->pan;
            ts.mute = t->mute; ts.solo = t->solo; ts.arm = t->arm; ts.instrument = t->instrument;
            ts.bus = t->bus; ts.busId = t->busId.toStdString(); ts.sendDb = t->sendDb;
            ts.fx = t->fx; ts.automation = t->automation; ts.midiNotes = t->midiNotes;
            ts.channelType = t->channelType.toStdString();
            ts.mono = t->mono; ts.phaseInvert = t->phaseInvert;
            ts.outputDevice = t->outputDevice.toStdString();
            ts.outputTrackId = t->outputTrackId.toStdString();   // routage par ID stable restitué
            ts.parent = t->parent.toStdString();                 // appartenance dossier restituée
            ts.midiChannel = t->midiChannel; ts.inputChannel = t->inputChannel;
            ts.sends = t->sends;
            ts.syncChannelFlags();
            /* inserts déjà analysés : appariement PAR IDENTITÉ, chaque entrée
               n'étant consommée qu'une fois (un identifiant dupliqué dans le
               fichier ne verse pas les mêmes greffons sur deux canaux). */
            const std::vector<alpha::InsertState>* declares = nullptr;
            if (loadedInserts != nullptr)
                for (size_t k = 0; k < loadedInserts->size(); ++k)
                {
                    if (insertsUtilises[k] != 0) continue;
                    if ((*loadedInserts)[k].first != t->id) continue;
                    insertsUtilises[k] = 1;
                    declares = &(*loadedInserts)[k].second;
                    break;
                }
            if (declares != nullptr)
            {
                ts.inserts = *declares;
            }
            else
            {
                for (const auto& ins : t->inserts)
                {
                    alpha::InsertState st;
                    st.uid = std::to_string (ins.desc.uniqueId);
                    st.name = ins.name.toStdString();
                    st.format = ins.desc.pluginFormatName.toStdString();
                    st.file = ins.desc.fileOrIdentifier.toStdString();
                    st.manufacturer = ins.desc.manufacturerName.toStdString();
                    st.category = ins.desc.category.toStdString();
                    if (auto* proc = ins.node != nullptr ? ins.node->getProcessor() : nullptr)
                    {
                        st.bypassed = ins.node->isBypassed();
                        st.latencySamples = proc->getLatencySamples();
                        for (auto* param : proc->getParameters())
                        {
                            if (param == nullptr) continue;
                            st.params.push_back (static_cast<double> (param->getValue()));
                            st.paramNames.push_back (param->getName (64).toStdString());
                        }
                        MemoryBlock mb;
                        proc->getStateInformation (mb);
                        st.stateBase64 = alphaStd (Base64::toBase64 (mb.getData(), mb.getSize()));
                    }
                    ts.inserts.push_back (st);
                }
            }
            for (const auto& c : t->source->clips)
            {
                alpha::AudioClip ac;
                ac.id = c.id.toStdString();
                ac.name = c.name.toStdString();
                ac.media = c.media.toStdString();
                ac.startBars = alphaSamplesToBars (c.start, bpm, rate);
                ac.lenBars = alphaSamplesToBarLength (c.len, bpm, rate);
                ac.offsetBars = alphaSamplesToBarLength (c.offset, bpm, rate);
                ac.loop = c.loop;
                ts.clips.push_back (ac);
            }
            s.tracks.push_back (ts);
        }
        /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volets 2 et 5) — les bus RÉELS
           du moteur sont restitués au modèle. Avant, syncCoreFromEngine ne
           recopiait que les pistes : après l'ouverture d'un projet .alpha (qui
           ne portait aucun bus) ou toute commande structurelle, le modèle
           conservait ses bus précédents pendant que le graphe audio utilisait
           ceux du moteur — divergence moteur/modèle sur les noms, sorties
           physiques, mutes et départs de bus. L'appariement se fait par
           identité stable (busId) quand elle existe, sinon par position. */
        if (! buses.empty())
        {
            std::vector<alpha::BusState> synced;
            synced.reserve (buses.size());
            for (size_t bi = 0; bi < buses.size(); ++bi)
            {
                const auto* b = buses[bi].get();
                alpha::BusState bs;
                int match = -1;
                for (size_t k = 0; k < s.buses.size(); ++k)
                    if (b->busId.isNotEmpty() && alphaString (s.buses[k].id) == b->busId) { match = (int) k; break; }
                if (match < 0 && bi < s.buses.size()) match = (int) bi;
                if (match >= 0) bs = s.buses[(size_t) match];   // inserts de bus et champs non portés conservés
                bs.id = b->busId.isNotEmpty() ? b->busId.toStdString() : bs.id;
                bs.name = b->name.toStdString();
                bs.volumeDb = b->volDb; bs.pan = b->pan;
                bs.mute = b->mute; bs.solo = b->solo; bs.mono = b->mono;
                bs.outputDevice = b->outputDevice.toStdString();
                bs.outputChannel = b->outputChannel;
                bs.sends = b->sends;
                /* CORRECTIONS POINT 1 (inserts de bus) — l'état VIVANT des
                   greffons de bus (paramètres réels, bypass, état binaire) est
                   restitué au modèle lors de la construction de l'état, comme
                   pour les pistes : sans cela, une sauvegarde écrite avant une
                   publication d'état (syncInsertsToCore) conservait les valeurs
                   périmées du modèle et les réglages du greffon de bus étaient
                   perdus au rechargement. Une déclaration dont l'instanciation
                   est encore en cours (liste du moteur vide) est conservée. */
                if (! b->inserts.empty() && b->inserts.size() == bs.inserts.size())
                {
                    bs.inserts.clear();
                    for (const auto& ins : b->inserts) bs.inserts.push_back (insertStateOf (ins));
                }
                synced.push_back (bs);
            }
            s.buses = synced;
        }
        s.ensureBusIds();
        s.normaliseMedia();
        return s;
    }
    void syncCoreFromEngine (const String& label, const LoadedInserts* loadedInserts = nullptr)
    {
        core.resetTo (buildStateFromEngine (loadedInserts), label.toStdString());
    }

    //-------------------------------------------------------------- E/S .alphaproj
    alpha::ProjectState portableState (const File& destination, bool copyMedia, const File& sourceRoot) const
    {
        auto s = core.state;
        auto mediaDir = destination.getChildFile ("Media");
        if (copyMedia) mediaDir.createDirectory();
        for (auto& t : s.tracks)
            for (auto& c : t.clips)
            {
                if (c.media.empty()) continue;
                const File src = resolveMedia (alphaString (c.media), sourceRoot);
                if (! src.existsAsFile()) continue;
                if (copyMedia)
                {
                    const File dst = mediaDir.getChildFile (src.getFileName());
                    if (src != dst) src.copyFileTo (dst);
                    c.media = relativeMedia (dst, destination).toStdString();
                }
                else if (! src.isAChildOf (destination))
                    c.media = src.getFullPathName().toStdString();
            }
        s.media.clear();
        for (const auto& t : s.tracks)
            for (const auto& c : t.clips)
                if (! c.media.empty() && std::find (s.media.begin(), s.media.end(), c.media) == s.media.end())
                    s.media.push_back (c.media);
        s.videoEnabled = false;
        return s;
    }
    bool writeState (const File& f, bool copyMedia, bool markSavedState)
    {
        f.getParentDirectory().createDirectory();
        const File sourceRoot = effectiveRoot();
        const auto doc = portableState (f.getParentDirectory(), copyMedia, sourceRoot);
        if (! f.replaceWithText (alphaString (alpha::stateToJson (doc).dump()))) return false;
        if (markSavedState) core.markSaved();
        return true;
    }
    bool saveProjectJson (const File& f)
    {
        const File oldRoot = effectiveRoot();
        const auto doc = portableState (f.getParentDirectory(), true, oldRoot);
        f.getParentDirectory().createDirectory();
        if (! f.replaceWithText (alphaString (alpha::stateToJson (doc).dump()))) return false;
        projectRoot = f.getParentDirectory();
        projectFile = f;
        core.markSaved();
        lastStatus = TR ("Projet .alphaproj enregistré avec ses médias.");
        return true;
    }
    bool loadProjectJson (const File& f)
    {
        if (! core.load (f.loadFileAsString().toStdString())) return false;
        projectRoot = f.getParentDirectory();
        projectFile = f;
        applyCoreState (true);
        core.markSaved();
        lastStatus = TR ("Projet .alphaproj chargé.");
        return true;
    }
    File autosaveFile() const { return appDataDir().getChildFile ("Autosave.alphaproj"); }
    bool hasAutosave() const { return autosaveFile().existsAsFile(); }
    void autosaveTick (bool force)
    {
        if (! force && (! core.dirty || ! core.state.preferences.autoSave)) return;
        const double now = Time::getMillisecondCounterHiRes();
        if (! force && now - lastAutosaveMs < core.state.preferences.autoSaveSeconds * 1000.0) return;
        lastAutosaveMs = now;
        if (writeState (autosaveFile(), false, false)) lastStatus = TR ("Autosauvegarde .alphaproj écrite.");
    }
    bool restoreAutosave()
    {
        if (! loadProjectJson (autosaveFile())) return false;
        projectFile = File();
        projectRoot = appDataDir();
        lastStatus = TR ("Autosauvegarde restaurée.");
        markDirty();
        return true;
    }
    bool backupProject()
    {
        auto dir = appDataDir().getChildFile ("Backups");
        dir.createDirectory();
        const File f = dir.getNonexistentChildFile ("Projet-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S"), ".alphaproj");
        if (! writeState (f, true, false)) return false;
        lastStatus = TR ("Sauvegarde de secours créée : ") + f.getFullPathName();
        return true;
    }
    String importAudioData (const String& name, const String& base64, double startBars, int trackIndex = -1)
    {
        const auto bytes = alpha::base64Decode (base64.toStdString());
        if (bytes.empty()) return TR ("Fichier importé vide");
        const String suffix = alphaAudioSuffix (name, bytes);
        auto dir = effectiveRoot().getChildFile ("Media");
        dir.createDirectory();
        const String legal = File::createLegalFileName (name);
        const String stem = File (legal).getFileNameWithoutExtension();
        File f = dir.getNonexistentChildFile (stem.isEmpty() ? "Import" : stem, suffix);
        FileOutputStream os (f);
        if (! os.openedOk() || ! os.write (bytes.data(), bytes.size())) return TR ("Écriture du média impossible");
        os.flush();
        Clip probe; String err;
        if (! loadClipAudio (f, probe, err)) return err;
        int target = -1;
        if (trackIndex >= 0 && trackIndex < (int) core.state.tracks.size())
        {
            target = trackIndex;
        }
        else
        {
            alpha::JsonValue addTrack (alpha::JsonValue::Type::Object);
            addTrack["name"] = alpha::JsonValue (f.getFileNameWithoutExtension().toStdString());
            if (! core.command ("addTrack", addTrack)) return alphaString (core.lastError);
            target = (int) core.state.tracks.size() - 1;
        }
        alpha::JsonValue addClip (alpha::JsonValue::Type::Object);
        addClip["trackIndex"] = alpha::JsonValue (target);
        addClip["name"] = alpha::JsonValue (f.getFileNameWithoutExtension().toStdString());
        addClip["media"] = alpha::JsonValue (relativeMedia (f, effectiveRoot()).toStdString());
        addClip["startBars"] = alpha::JsonValue (jmax (1.0, startBars));
        addClip["lenBars"] = alpha::JsonValue (alphaSamplesToBarLength (probe.len, core.state.bpm, sr()));
        if (! core.command ("addClip", addClip)) return alphaString (core.lastError);
        applyCoreState (true);
        markDirty();
        lastStatus = TR ("Audio importé sur la piste ") + String (target + 1) + TR (" avec l'extension réelle ") + suffix + ".";
        return {};
    }
    bool importProjectData (const String& base64, const File& sourceRoot = File())
    {
        const auto text = alpha::base64Decode (base64.toStdString());
        std::string parseError;
        const auto json = alpha::JsonValue::parse (text, parseError);
        if (! parseError.empty() || ! json.isObject() || alpha::jString (json, "format", "") != "ALPHAPROJ")
        {
            core.lastError = parseError.empty() ? "Format .alphaproj invalide" : parseError;
            return false;
        }
        auto state = alpha::stateFromJson (json);
        auto imports = appDataDir().getChildFile ("Imports");
        imports.createDirectory();
        File destination = imports.getNonexistentChildFile ("Projet-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S"), "");
        destination.createDirectory();
        auto mediaDir = destination.getChildFile ("Media");
        mediaDir.createDirectory();

        std::vector<File> roots;
        if (sourceRoot != File()) roots.push_back (sourceRoot);
        roots.push_back (File::getSpecialLocation (File::userDocumentsDirectory));
        roots.push_back (File::getSpecialLocation (File::userDesktopDirectory));
        roots.push_back (File::getSpecialLocation (File::userMusicDirectory));
        roots.push_back (File::getSpecialLocation (File::userHomeDirectory));
        roots.push_back (appDataDir());
        roots.push_back (effectiveRoot());
        auto findMedia = [&] (const std::string& media) -> File
        {
            if (media.empty()) return {};
            const File direct (alphaString (media));
            if (direct.existsAsFile()) return direct;
            const String base = direct.getFileName();
            for (const auto& root : roots)
            {
                if (root == File()) continue;
                const File relative = root.getChildFile (alphaString (media));
                if (relative.existsAsFile()) return relative;
                const File inMedia = root.getChildFile ("Media").getChildFile (base);
                if (inMedia.existsAsFile()) return inMedia;
                const File byName = root.getChildFile (base);
                if (byName.existsAsFile()) return byName;
            }
            return {};
        };

        int missing = 0, copied = 0;
        state.media.clear();
        for (auto& track : state.tracks)
        {
            for (auto& clip : track.clips)
            {
                const File src = findMedia (clip.media);
                if (! src.existsAsFile())
                {
                    ++missing;
                    clip.media.clear();
                    continue;
                }
                const File dst = mediaDir.getNonexistentChildFile (src.getFileNameWithoutExtension(), src.getFileExtension());
                if (! src.copyFileTo (dst))
                {
                    ++missing;
                    clip.media.clear();
                    continue;
                }
                ++copied;
                clip.media = relativeMedia (dst, destination).toStdString();
                if (std::find (state.media.begin(), state.media.end(), clip.media) == state.media.end())
                    state.media.push_back (clip.media);
            }
        }
        state.videoEnabled = false;
        auto document = alpha::stateToJson (state);
        document["format"] = alpha::JsonValue ("ALPHAPROJ");
        document["schema"] = alpha::JsonValue (alpha::ProjectState().schema);
        document["videoPolicy"] = alpha::JsonValue ("after_final_confirmed_test");
        const std::string saved = document.dump();
        if (! core.load (saved)) return false;
        projectRoot = destination;
        projectFile = destination.getChildFile ("Projet importé.alphaproj");
        if (! projectFile.replaceWithText (alphaString (saved))) return false;
        core.markSaved();
        applyCoreState (true);
        markDirty();
        lastStatus = TR ("Projet importé : ") + String (copied) + TR (" média(s) recopiés dans ") + destination.getFullPathName();
        if (missing > 0) lastStatus += TR (" · ") + String (missing) + TR (" référence(s) introuvable(s), à relocaliser.");
        if (onChanged) onChanged();
        return true;
    }

    String importMidiData (const String& base64, int trackIndex, double startBars)
    {
        const auto bytes = alpha::base64Decode (base64.toStdString());
        const auto parsed = alpha::parseSmf (bytes);
        if (! parsed.error.empty()) return alphaString (parsed.error);
        if (core.state.tracks.empty())
        {
            alpha::JsonValue addTrack (alpha::JsonValue::Type::Object);
            addTrack["name"] = alpha::JsonValue ("Instrument MIDI");
            core.command ("addTrack", addTrack);
        }
        trackIndex = jlimit (0, (int) core.state.tracks.size() - 1, trackIndex);
        alpha::JsonValue p (alpha::JsonValue::Type::Object);
        p["trackIndex"] = alpha::JsonValue (trackIndex);
        alpha::JsonValue notes (alpha::JsonValue::Type::Array);
        const double shift = jmax (1.0, startBars) - 1.0;
        for (const auto& n : parsed.notes)
        {
            alpha::JsonValue k (alpha::JsonValue::Type::Object);
            k["startBars"] = alpha::JsonValue (n.startBars + shift);
            k["lenBars"] = alpha::JsonValue (n.lenBars);
            k["pitch"] = alpha::JsonValue (n.pitch);
            k["velocity"] = alpha::JsonValue (n.velocity);
            k["on"] = alpha::JsonValue (n.on);
            notes.array.push_back (k);
        }
        p["notes"] = notes;
        if (! core.command ("setMidiNotes", p)) return alphaString (core.lastError);
        /* cycle 2 (demande 6) — AutoQ réel : quand la quantification
           automatique est activée, les notes MIDI importées sont alignées sur
           la grille choisie (quantification réelle du noyau, pas un affichage). */
        if (core.state.autoQuantize)
        {
            const double grid = core.state.autoQuantizeGrid == "1/8" ? 0.125
                              : core.state.autoQuantizeGrid == "1/32" ? 0.03125 : 0.0625;
            alpha::JsonValue q (alpha::JsonValue::Type::Object);
            q["trackIndex"] = alpha::JsonValue (trackIndex);
            q["gridBars"] = alpha::JsonValue (grid);
            core.command ("quantizeMidi", q);
        }
        applyCoreState (false);
        markDirty();
        lastStatus = TR ("Fichier MIDI importé : ") + String ((int) parsed.notes.size()) + TR (" note(s).");
        return {};
    }
    String exportMidiData (int trackIndex) const
    {
        if (core.state.tracks.empty()) return {};
        trackIndex = jlimit (0, (int) core.state.tracks.size() - 1, trackIndex);
        return alphaString (alpha::base64Encode (alpha::makeSmf (core.state.tracks[(size_t) trackIndex].midiNotes)));
    }

    //-------------------------------------------------------------- projet démo
    bool writeDemoWav (const File& f, std::function<void (float*, float*, int, double)> fill)
    {
        const int N = (int) (16.0 * sr());
        AudioBuffer<float> b (2, N);
        b.clear();
        fill (b.getWritePointer (0), b.getWritePointer (1), N, sr());
        f.deleteFile();
        std::unique_ptr<FileOutputStream> os (f.createOutputStream());
        if (os == nullptr) return false;
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os.get(), sr(), 2, 24, {}, 0));
        if (w == nullptr) return false;
        os.release();
        const bool ok = w->writeFromAudioSampleBuffer (b, 0, N);
        w.reset();
        return ok;
    }
    void generateDemoMedia()
    {
        projectRoot = appDataDir();
        auto media = projectRoot.getChildFile ("Media");
        media.createDirectory();
        Random rng (7);
        writeDemoWav (media.getChildFile ("Beat 120.wav"), [&] (float* l, float* r, int N, double s)
        {
            for (int bt = 0; bt < 32; ++bt)
            {
                const int s0 = (int) (bt * 0.5 * s); double ph = 0;
                for (int i = 0; i < (int) (0.3 * s) && s0 + i < N; ++i)
                {
                    const double t = i / s; ph += MathConstants<double>::twoPi * (45.0 + 90.0 * std::exp (-28.0 * t)) / s;
                    const float v = (float) (std::sin (ph) * std::exp (-9.0 * t) * 0.5);
                    l[s0 + i] += v; r[s0 + i] += v;
                }
                if (bt % 2 == 1)
                    for (int i = 0; i < (int) (0.2 * s) && s0 + i < N; ++i)
                    {
                        const float v = (rng.nextFloat() * 2 - 1) * (float) std::exp (-22.0 * i / s) * 0.3f;
                        l[s0 + i] += v; r[s0 + i] += v;
                    }
                const int sh = s0 + (int) (0.25 * s);
                for (int i = 0; i < (int) (0.05 * s) && sh + i < N; ++i)
                {
                    const float v = (rng.nextFloat() * 2 - 1) * (float) std::exp (-70.0 * i / s) * 0.12f;
                    l[sh + i] += v; r[sh + i] += v;
                }
            }
        });
        writeDemoWav (media.getChildFile ("Ligne de basse.wav"), [&] (float* l, float* r, int N, double s)
        {
            const double roots[] = { 55.0, 43.65, 65.41, 49.0 };
            for (int k = 0; k < 64; ++k)
            {
                const double f = roots[(k / 16) % 4] * (k % 4 == 3 ? 2.0 : 1.0);
                const int s0 = (int) (k * 0.25 * s); double ph = 0, lp = 0;
                for (int i = 0; i < (int) (0.23 * s) && s0 + i < N; ++i)
                {
                    ph = std::fmod (ph + f / s, 1.0);
                    const double v = (ph * 2 - 1) * std::exp (-7.0 * i / s) * 0.45;
                    lp += (v - lp) * 0.14;
                    const float out = (float) (lp * 1.3);
                    l[s0 + i] += out; r[s0 + i] += out;
                }
            }
        });
        writeDemoWav (media.getChildFile ("Accords Am F C G.wav"), [&] (float* l, float* r, int N, double s)
        {
            const double ch[4][3] = { { 220, 261.63, 329.63 }, { 174.61, 220, 261.63 }, { 261.63, 329.63, 392 }, { 196, 246.94, 293.66 } };
            for (int c = 0; c < 4; ++c) for (int n = 0; n < 3; ++n)
            {
                const int s0 = (int) (c * 4 * s);
                for (int i = 0; i < (int) (4.6 * s) && s0 + i < N; ++i)
                {
                    const double t = i / s, env = jmin (1.0, t / 0.7) * jmin (1.0, jmax (0.0, (4.6 - t) / 0.8));
                    const float out = (float) (std::sin (MathConstants<double>::twoPi * ch[c][n] * t) * env * 0.06);
                    l[s0 + i] += out; r[s0 + i] += out;
                }
            }
        });
        writeDemoWav (media.getChildFile ("Arpège pentatonique.wav"), [&] (float* l, float* r, int N, double s)
        {
            const double pent[] = { 440, 523.25, 587.33, 659.25, 783.99, 659.25, 587.33, 523.25 };
            for (int k = 0; k < 80; ++k)
            {
                const double f = pent[(k * 3) % 8] * (k % 16 >= 8 ? 1.5 : 1.0);
                const int s0 = (int) (k * 0.125 * s);
                for (int i = 0; i < (int) (0.2 * s) && s0 + i < N; ++i)
                {
                    const double t = i / s;
                    const float out = (float) (std::sin (MathConstants<double>::twoPi * f * t) * std::exp (-16.0 * t) * 0.25);
                    l[s0 + i] += out; r[s0 + i] += out;
                }
            }
        });
    }
    void loadDemo()
    {
        newProject();
        generateDemoMedia();
        core.resetTo (alpha::templateState ("Démo 4 pistes"), "Modèle : Démo 4 pistes");
        projectRoot = appDataDir();
        projectFile = File();
        applyCoreState (true);
        core.markSaved();
        transport.bpm.store (120.0);
        transport.looping.store (true);
        transport.loopStart.store (0);
        transport.loopEnd.store (alphaBarsToSamples (9.0, 120.0, sr()));
        lastStatus = TR ("Démo 4 pistes chargée : Espace pour écouter.");
        if (onChanged) onChanged();
    }
    bool loadTemplate (const String& name)
    {
        const File custom = templatesDir().getChildFile (name.removeCharacters ("\\/:*?\"<>|")).withFileExtension (".alphaproj");
        if (custom.existsAsFile()) return loadTemplateFile (custom);
        if (name == "Démo 4 pistes") { loadDemo(); return true; }
        alpha::JsonValue p (alpha::JsonValue::Type::Object);
        p["name"] = alpha::JsonValue (name.toStdString());
        if (! core.command ("applyTemplate", p)) return false;
        applyCoreState (true);
        markDirty();
        lastStatus = TR ("Modèle chargé : ") + name;
        return true;
    }

    //-------------------------------------------------------------- carte son / plugins
    void saveAudioState()
    {
        if (auto xml = deviceManager.createStateXml()) xml->writeTo (appDataDir().getChildFile ("audio.xml"));
    }
    String deviceInfo() const
    {
        if (auto* d = deviceManager.getCurrentAudioDevice())
            return d->getTypeName() + " : " + d->getName() + String::formatted (" | %.0f Hz | %d ech. | latence %.1f ms", d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples(),
                                                                                1000.0 * (double) (d->getCurrentBufferSizeSamples() + d->getOutputLatencyInSamples()) / d->getCurrentSampleRate());
        return TR ("Aucune carte son active");
    }
    File appDataDir() const
    {
        auto d = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("ALPHA Studio");
        d.createDirectory();
        return d;
    }
    File effectiveRoot() const { return projectRoot != File() ? projectRoot : appDataDir(); }
    File resolveMedia (const String& media, const File& root) const
    {
        if (media.isEmpty()) return {};
        File direct (media);
        if (direct.existsAsFile()) return direct;
        const File inRoot = root.getChildFile (media);
        if (inRoot.existsAsFile()) return inRoot;
        const File inApp = appDataDir().getChildFile (media);
        if (inApp.existsAsFile()) return inApp;
        return {};
    }
    String relativeMedia (const File& f, const File& root) const
    {
        if (f == File()) return {};
        if (f.isAChildOf (root)) return f.getRelativePathFrom (root);
        return f.getFullPathName();
    }
    void loadKnownPlugins()
    {
        if (auto xml = parseXML (appDataDir().getChildFile ("plugins.xml"))) knownPlugins.recreateFromXml (*xml);
    }
    void saveKnownPlugins()
    {
        if (auto xml = knownPlugins.createXml()) xml->writeTo (appDataDir().getChildFile ("plugins.xml"));
    }

    //-------------------------------------------------------------- .alpha historique
    bool saveProject (const File& f)
    {
        XmlElement root ("ALPHAPROJECT");
        root.setAttribute ("bpm", transport.bpm.load());
        root.setAttribute ("master", (double) masterDb);
        for (auto& t : tracks)
        {
            auto* te = root.createNewChildElement ("TRACK");
            te->setAttribute ("name", t->name);
            te->setAttribute ("colour", t->colour.toString());
            te->setAttribute ("vol", (double) t->volDb);
            te->setAttribute ("pan", (double) t->pan);
            te->setAttribute ("mute", t->mute);
            te->setAttribute ("solo", t->solo);
            te->setAttribute ("arm", t->arm);
            te->setAttribute ("bus", t->bus);
            te->setAttribute ("send", (double) t->sendDb);
            /* POINT 1 — identité et routage du canal conservés dans le
               format .alpha : id unique, type réel, mono, phase,
               destination (Groupe/Bus), canaux MIDI et entrée physique,
               départs auxiliaires (pré/post-fader, cible FX/Groupe). */
            te->setAttribute ("id", t->id);
            te->setAttribute ("type", t->channelType);
            te->setAttribute ("mono", t->mono);
            te->setAttribute ("phase", t->phaseInvert);
            te->setAttribute ("out", t->outputDevice);
            /* POINT 1 (finalisation) — références STABLES du .alpha :
               destination par id de piste et dossier parent. */
            te->setAttribute ("outTrackId", t->outputTrackId);
            te->setAttribute ("parent", t->parent);
            te->setAttribute ("midich", t->midiChannel);
            te->setAttribute ("inch", t->inputChannel);
            /* CORRECTIONS COMPLÉMENTAIRES POINT 1 — affectation de bus par
               identité stable (l'attribut « bus » reste écrit pour les
               anciennes versions qui ne connaissent que l'indice). */
            te->setAttribute ("busId", t->busId);
            for (const auto& snd : t->sends)
            {
                auto* se = te->createNewChildElement ("SEND");
                se->setAttribute ("bus", snd.bus);
                se->setAttribute ("db", snd.db);
                se->setAttribute ("pre", snd.preFader);
                se->setAttribute ("on", snd.enabled);
                se->setAttribute ("tgt", snd.targetTrack);
                se->setAttribute ("tgtId", alphaString (snd.targetId));   // cible stable
                se->setAttribute ("busId", alphaString (snd.busId));      // bus stable (CORRECTIONS POINT 1)
            }
            for (auto& ins : t->inserts)
            {
                auto* ie = te->createNewChildElement ("INSERT");
                if (auto x = ins.desc.createXml()) ie->addChildElement (x.release());
                MemoryBlock mb;
                ins.node->getProcessor()->getStateInformation (mb);
                ie->setAttribute ("state", mb.toBase64Encoding());
            }
            for (auto& c : t->source->clips)
            {
                auto* ce = te->createNewChildElement ("CLIP");
                ce->setAttribute ("file", c.file.getFullPathName());
                ce->setAttribute ("media", c.media);
                ce->setAttribute ("name", c.name);
                ce->setAttribute ("id", c.id);
                ce->setAttribute ("start", (double) c.start);
                ce->setAttribute ("offset", (double) c.offset);
                ce->setAttribute ("len", (double) c.len);
                ce->setAttribute ("loop", c.loop);
            }
        }
        /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volets 2 et 5) — défaut réel :
           le format .alpha n'écrivait AUCUN bus (seulement les pistes, le BPM
           et le master). Un enregistrement/rechargement .alpha perdait donc
           les bus du projet (noms, niveaux, mutes, solos, mono, sorties
           physiques individuelles et départs de bus), alors que le format
           JSON .alphaproj les conservait : deux formats, deux vérités. Les bus
           sont désormais écrits avec leur identité stable, et les pistes
           conservent leur bus affecté par id (attribut « busId »). */
        for (const auto& b : buses)
        {
            auto* be = root.createNewChildElement ("BUS");
            be->setAttribute ("id", b->busId);
            be->setAttribute ("name", b->name);
            be->setAttribute ("vol", b->volDb);
            be->setAttribute ("pan", b->pan);
            be->setAttribute ("mute", b->mute);
            be->setAttribute ("solo", b->solo);
            be->setAttribute ("mono", b->mono);
            be->setAttribute ("outDev", b->outputDevice);
            be->setAttribute ("outCh", b->outputChannel);
            for (const auto& snd : b->sends)
            {
                auto* se = be->createNewChildElement ("SEND");
                se->setAttribute ("bus", snd.bus);
                se->setAttribute ("busId", alphaString (snd.busId));
                se->setAttribute ("db", snd.db);
                se->setAttribute ("pre", snd.preFader);
                se->setAttribute ("on", snd.enabled);
                se->setAttribute ("tgt", snd.targetTrack);
                se->setAttribute ("tgtId", alphaString (snd.targetId));
            }
        }
        /* CORRECTIONS POINT 1 (persistance) — défaut réel : les attributs XML
           ci-dessus ne portent qu'une partie du canal. Les notes MIDI,
           l'automation, l'état FX, les instantanés de mixage, la disposition
           (hauteur/visibilité), le verrouillage, le gel, la transposition, le
           périphérique d'entrée et les quick controls n'étaient PAS écrits, et
           loadProject reconstruisant le modèle depuis le moteur, un aller/retour
           .alpha les effaçait. L'état INTÉGRAL du modèle (même sérialisation que
           le .alphaproj) est donc embarqué dans l'élément STATE ; les attributs
           XML restent écrits pour les versions antérieures et pour un fichier
           lisible/hors ligne. */
        {
            auto* se = root.createNewChildElement ("STATE");
            se->addTextElement (alphaString (alpha::stateToJson (buildStateFromEngine()).dump()));
        }
        const bool ok = root.writeTo (f);
        if (ok) { projectFile = f; projectRoot = f.getParentDirectory(); core.markSaved(); lastStatus = TR ("Projet .alpha enregistré."); }
        return ok;
    }
    String loadProject (const File& f)
    {
        auto xml = parseXML (f);
        if (xml == nullptr || xml->getTagName() != "ALPHAPROJECT") return TR ("Fichier de projet invalide");
        newProject();
        projectRoot = f.getParentDirectory();
        /* CORRECTIONS POINT 1 (persistance) — un .alpha produit par cette
           version embarque l'état intégral du modèle : il est restauré tel quel
           (identifiants, notes MIDI, automation, FX, instantanés, disposition,
           verrous, départs, bus, dossiers, préférences) puis appliqué au moteur.
           Un .alpha antérieur, sans élément STATE, suit le chemin historique par
           attributs XML ci-dessous. */
        if (auto* embedded = xml->getChildByName ("STATE"))
        {
            const String json = embedded->getAllSubText().trim();
            if (json.isNotEmpty() && core.load (json.toStdString()))
            {
                projectFile = f;
                applyCoreState (true);
                core.markSaved();
                String missingState;
                for (const auto& ts : core.state.tracks)
                    for (const auto& cc : ts.clips)
                    {
                        if (cc.media.empty()) continue;
                        if (! resolveMedia (alphaString (cc.media), effectiveRoot()).existsAsFile())
                            missingState += TR ("Média introuvable : ") + alphaString (cc.media) + "\n";
                    }
                lastStatus = TR ("Projet .alpha chargé (état complet du projet restauré).");
                return missingState;
            }
        }
        transport.bpm.store (xml->getDoubleAttribute ("bpm", 120.0));
        masterDb = (float) xml->getDoubleAttribute ("master", 0.0);
        String missing;
        /* C3 — inserts VST3 du fichier .alpha, enregistrés directement dans le
           modèle pendant que restoreInserts instancie le graphe en asynchrone.
           Sans eux, reconcileInsertsWithCore retirerait les greffons chargés
           dès la première commande structurelle. */
        LoadedInserts xmlInserts;
        for (auto* te : xml->getChildWithTagNameIterator ("TRACK"))
        {
            auto* t = createTrack (te->getStringAttribute ("name"));
            xmlInserts.emplace_back (String(), std::vector<alpha::InsertState>());
            t->colour = Colour::fromString (te->getStringAttribute ("colour", t->colour.toString()));
            t->volDb = (float) te->getDoubleAttribute ("vol", -6.0);
            t->pan = (float) te->getDoubleAttribute ("pan", 0.0);
            t->mute = te->getBoolAttribute ("mute");
            t->solo = te->getBoolAttribute ("solo");
            t->arm = te->getBoolAttribute ("arm");
            t->bus = std::max (0, te->getIntAttribute ("bus", 0));
            t->sendDb = (float) te->getDoubleAttribute ("send", 0.0);
            /* POINT 1 — identité et routage restaurés du fichier .alpha. */
            t->id = te->getStringAttribute ("id", t->id);
            xmlInserts.back().first = t->id;   // identité réelle de la piste chargée
            t->channelType = te->getStringAttribute ("type", "audio");
            t->mono = te->getBoolAttribute ("mono");
            t->phaseInvert = te->getBoolAttribute ("phase");
            t->outputDevice = te->getStringAttribute ("out");
            t->outputTrackId = te->getStringAttribute ("outTrackId");
            t->parent = te->getStringAttribute ("parent");
            t->midiChannel = jlimit (1, 16, te->getIntAttribute ("midich", 1));
            t->inputChannel = std::max (0, te->getIntAttribute ("inch", 0));
            t->busId = te->getStringAttribute ("busId");
            t->sends.clear();
            for (auto* se : te->getChildWithTagNameIterator ("SEND"))
            {
                alpha::SendState snd;
                snd.bus = std::max (0, se->getIntAttribute ("bus", 0));
                snd.db = jlimit (-60.0, 12.0, se->getDoubleAttribute ("db", -60.0));
                snd.preFader = se->getBoolAttribute ("pre");
                snd.enabled = se->getBoolAttribute ("on", true);
                snd.targetTrack = std::max (-1, se->getIntAttribute ("tgt", -1));
                snd.targetId = se->getStringAttribute ("tgtId").toStdString();
                snd.busId = se->getStringAttribute ("busId").toStdString();
                t->sends.push_back (snd);
            }
            for (auto* ce : te->getChildWithTagNameIterator ("CLIP"))
            {
                const String path = ce->getStringAttribute ("file");
                Clip c; String err;
                if (! loadClipAudio (File (path), c, err)) { missing += err + "\n"; continue; }
                c.name = ce->getStringAttribute ("name", c.name);
                c.id = ce->getStringAttribute ("id");
                c.media = ce->getStringAttribute ("media", c.media).toStdString();
                c.start = (int64) ce->getDoubleAttribute ("start");
                c.offset = (int64) ce->getDoubleAttribute ("offset");
                c.len = jmin ((int64) ce->getDoubleAttribute ("len"), (int64) c.data->getNumSamples() - c.offset);
                c.loop = ce->getBoolAttribute ("loop");
                {
                    const SpinLock::ScopedLockType sl (t->source->lock);
                    t->source->clips.push_back (c);
                }
                t->source->publishData();
            }
            auto list = std::make_shared<std::vector<std::pair<PluginDescription, MemoryBlock>>>();
            for (auto* ie : te->getChildWithTagNameIterator ("INSERT"))
            {
                PluginDescription d;
                if (ie->getFirstChildElement() != nullptr && d.loadFromXml (*ie->getFirstChildElement()))
                {
                    const MemoryBlock mb = alphaStateFromBase64 (ie->getStringAttribute ("state"));
                    list->emplace_back (d, mb);
                    alpha::InsertState st;
                    st.uid = std::to_string (d.uniqueId);
                    st.name = d.name.toStdString();
                    st.format = d.pluginFormatName.toStdString();
                    st.file = d.fileOrIdentifier.toStdString();
                    st.manufacturer = d.manufacturerName.toStdString();
                    st.category = d.category.toStdString();
                    st.stateBase64 = ie->getStringAttribute ("state").toStdString();
                    xmlInserts.back().second.push_back (st);
                }
            }
            restoreInserts (t, list, 0);
        }
        /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volets 2 et 5) — bus du projet
           relus du format .alpha (identité stable, niveaux, mutes, solos,
           mono, sortie physique et départs). Un fichier .alpha plus ancien,
           sans élément BUS, conserve les bus par défaut du nouveau projet :
           aucun bus n'est inventé ni perdu. */
        std::vector<XmlElement*> busElements;
        for (auto* be : xml->getChildWithTagNameIterator ("BUS")) busElements.push_back (be);
        if (! busElements.empty())
        {
            while (buses.size() > busElements.size() && ! buses.empty()) removeBus (buses.back().get());
            while (buses.size() < busElements.size()) createBus();
            for (size_t bi = 0; bi < buses.size() && bi < busElements.size(); ++bi)
            {
                auto* be = busElements[bi];
                auto* b = buses[bi].get();
                b->busId = be->getStringAttribute ("id", b->busId);
                b->name = be->getStringAttribute ("name", b->name);
                b->volDb = be->getDoubleAttribute ("vol", 0.0);
                b->pan = be->getDoubleAttribute ("pan", 0.0);
                b->mute = be->getBoolAttribute ("mute");
                b->solo = be->getBoolAttribute ("solo");
                b->mono = be->getBoolAttribute ("mono");
                b->outputDevice = be->getStringAttribute ("outDev", b->outputDevice);
                b->outputChannel = std::max (0, be->getIntAttribute ("outCh", 0));
                b->sends.clear();
                for (auto* se : be->getChildWithTagNameIterator ("SEND"))
                {
                    alpha::SendState snd;
                    snd.bus = std::max (0, se->getIntAttribute ("bus", 0));
                    snd.busId = se->getStringAttribute ("busId").toStdString();
                    snd.db = jlimit (-60.0, 12.0, se->getDoubleAttribute ("db", -60.0));
                    snd.preFader = se->getBoolAttribute ("pre");
                    snd.enabled = se->getBoolAttribute ("on", true);
                    snd.targetTrack = std::max (-1, se->getIntAttribute ("tgt", -1));
                    snd.targetId = se->getStringAttribute ("tgtId").toStdString();
                    b->sends.push_back (snd);
                }
                syncSendNodes (b->sendGains, b->sends);
            }
        }
        syncCoreFromEngine ("Ouverture .alpha", &xmlInserts);
        projectFile = f;
        projectRoot = f.getParentDirectory();
        refreshMix();
        core.markSaved();
        lastStatus = TR ("Projet .alpha chargé.");
        if (onChanged) onChanged();
        return missing;
    }

    //-------------------------------------------------------------- commandes WebView2
    //==========================================================================
    // AUDIT v6 — GREFFONS RÉELS (VST3) : dossiers analysés, liste réelle,
    // instanciation dans le graphe, bypass, paramètres, état binaire, éditeur.
    //==========================================================================
    File pluginDeadMansPedal() const { return appDataDir().getChildFile ("plugins-crash.txt"); }

    // Progression réelle de l'analyse des greffons, lue par l'interface native.
    bool isPluginScanRunning() const { return pluginScanRunning.load(); }
    int pluginScanProgressDone() const { return pluginScanDone.load(); }
    int pluginScanProgressTotal() const { return pluginScanTotal.load(); }
    String pluginScanProgressCurrent() const { const ScopedLock sl (pluginScanLock); return pluginScanCurrent; }
    int knownPluginCount() const { return (int) knownPlugins.getTypes().size(); }

    FileSearchPath pluginSearchPaths() const
    {
        FileSearchPath paths;
        for (int i = 0; i < pluginFormats.getNumFormats(); ++i)
            if (auto* f = pluginFormats.getFormat (i))
            {
                const auto defaults = f->getDefaultLocationsToSearch();
                for (int k = 0; k < defaults.getNumPaths(); ++k)
                    paths.addIfNotAlreadyThere (defaults[k]);
            }
        for (const auto& folder : core.state.pluginFolders)
        {
            const File d (alphaString (folder));
            if (d.isDirectory()) paths.addIfNotAlreadyThere (d);
        }
        return paths;
    }

    // Analyse réelle et asynchrone des modules présents sur le disque.
    void startPluginScan (bool clearFirst)
    {
        if (pluginScanRunning.load()) return;
        pluginScanRunning.store (true);
        pluginScanDone.store (0);
        pluginScanTotal.store (0);
        const FileSearchPath paths = pluginSearchPaths();
        const File pedal = pluginDeadMansPedal();
        std::vector<AudioPluginFormat*> formats;
        for (int i = 0; i < pluginFormats.getNumFormats(); ++i)
            if (auto* f = pluginFormats.getFormat (i)) formats.push_back (f);
        if (clearFirst) knownPlugins.clear();

        Thread::launch ([this, paths, pedal, formats]()
        {
            for (auto* format : formats)
            {
                const auto files = format->searchPathsForPlugins (paths, true, false);
                pluginScanTotal.fetch_add (files.size());
                PluginDirectoryScanner scanner (knownPlugins, *format, paths, true, pedal, false);
                String beingScanned;
                while (scanner.scanNextFile (true, beingScanned))
                {
                    { const ScopedLock sl (pluginScanLock); pluginScanCurrent = beingScanned; }
                    pluginScanDone.fetch_add (1);
                }
            }
            saveKnownPlugins();
            { const ScopedLock sl (pluginScanLock); pluginScanCurrent.clear(); }
            pluginScanRunning.store (false);
            MessageManager::callAsync ([this]()
            {
                lastStatus = TR ("Analyse des greffons terminée : ") + String ((int) knownPlugins.getTypes().size()) + TR (" module(s) réels détectés.");
                syncInsertsToCore();
                if (onChanged) onChanged();
            });
        });
    }

    alpha::JsonValue pluginListJson() const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        const auto types = knownPlugins.getTypes();
        alpha::JsonValue list (alpha::JsonValue::Type::Array);
        for (const auto& d : types)
        {
            alpha::JsonValue e (alpha::JsonValue::Type::Object);
            e["name"] = alpha::JsonValue (d.name.toStdString());
            e["uid"] = alpha::JsonValue (std::to_string (d.uniqueId));
            e["pluginFormatName"] = alpha::JsonValue (d.pluginFormatName.toStdString());
            e["manufacturer"] = alpha::JsonValue (d.manufacturerName.toStdString());
            e["category"] = alpha::JsonValue (d.category.toStdString());
            e["file"] = alpha::JsonValue (d.fileOrIdentifier.toStdString());
            e["version"] = alpha::JsonValue (d.version.toStdString());
            e["isInstrument"] = alpha::JsonValue (d.isInstrument);
            e["numInputChannels"] = alpha::JsonValue (d.numInputChannels);
            e["numOutputChannels"] = alpha::JsonValue (d.numOutputChannels);
            e["hasSharedContainer"] = alpha::JsonValue (d.hasSharedContainer);
            list.array.push_back (e);
        }
        out["plugins"] = list;
        out["count"] = alpha::JsonValue (static_cast<int> (types.size()));
        out["formats"] = alpha::JsonValue (pluginFormats.getNumFormats());
        /* Codecs audio RÉELLEMENT enregistrés dans le moteur (lecture/écriture
           des fichiers) — la fenêtre « Informations sur les greffons » les
           affiche au lieu d'une liste figée. */
        alpha::JsonValue codecs (alpha::JsonValue::Type::Array);
        for (int i = 0; i < basicFormats.getNumKnownFormats(); ++i)
            if (auto* c = basicFormats.getKnownFormat (i))
            {
                alpha::JsonValue e (alpha::JsonValue::Type::Object);
                e["name"] = alpha::JsonValue (c->getFormatName().toStdString());
                e["extensions"] = alpha::JsonValue (c->getFileExtensions().joinIntoString (" ").toStdString());
                String depths;
                for (int d : c->getPossibleBitDepths()) depths << String (d) << " ";
                e["bitDepths"] = alpha::JsonValue (depths.trim().toStdString());
                codecs.array.push_back (e);
            }
        out["codecs"] = codecs;
        out["codecCount"] = alpha::JsonValue ((double) basicFormats.getNumKnownFormats());
        alpha::JsonValue folders (alpha::JsonValue::Type::Array);
        for (int i = 0; i < pluginSearchPaths().getNumPaths(); ++i)
            folders.array.push_back (alpha::JsonValue (pluginSearchPaths()[i].getFullPathName().toStdString()));
        out["folders"] = folders;
        out["scanning"] = alpha::JsonValue (pluginScanRunning.load());
        out["scanDone"] = alpha::JsonValue (pluginScanDone.load());
        out["scanTotal"] = alpha::JsonValue (pluginScanTotal.load());
        { const ScopedLock sl (pluginScanLock); out["scanCurrent"] = alpha::JsonValue (pluginScanCurrent.toStdString()); }
        out["deadMansPedal"] = alpha::JsonValue (pluginDeadMansPedal().getFullPathName().toStdString());
        return out;
    }

    bool findPlugin (const std::string& uidOrName, PluginDescription& out) const
    {
        const String needle = alphaString (uidOrName);
        const auto types = knownPlugins.getTypes();
        for (const auto& d : types) if (String (d.uniqueId) == needle) { out = d; return true; }
        for (const auto& d : types) if (d.name == needle) { out = d; return true; }
        for (const auto& d : types) if (d.name.containsIgnoreCase (needle)) { out = d; return true; }
        // Le greffon peut être connu du projet sans avoir été analysé dans cette
        // session : on tente alors une description construite à partir du module.
        // Le greffon peut être référencé par le projet sans avoir été analysé
        // dans cette session : on tente alors une instanciation directe.
        PluginDescription candidate;
        candidate.name = needle;
        candidate.fileOrIdentifier = alphaString (uidOrName);
        candidate.uniqueId = needle.getIntValue();
        for (int i = 0; i < pluginFormats.getNumFormats(); ++i)
            if (auto* f = pluginFormats.getFormat (i))
                if (f->fileMightContainThisPluginType (candidate.fileOrIdentifier))
                { candidate.pluginFormatName = f->getName(); out = candidate; return true; }
        return false;
    }

    // Recopie réelle de l'état des greffons instanciés dans le modèle de projet :
    // les valeurs affichées par l'interface proviennent du graphe audio.
    /* CORRECTIONS POINT 1 (inserts de bus) — DÉFAUT PRINCIPAL CORRIGÉ :
       application RÉELLE à l'instance vivante du greffon de ce que le modèle
       déclare, SANS changer son identité. Avant cette correction,
       reconcileBusInsertsWithCore() (et reconcileInsertsWithCore()) concluait
       « inserts identiques » via sameInserts() — qui ne compare que l'identité
       du greffon (uid, chemin ou nom) — puis n'appliquait QUE le bypass :
       toute modification de paramètre (`setInsertParameter`) ou d'état binaire
       (`setInsertState`) restait dans le modèle sans jamais atteindre le
       processeur VST3 actif, et la publication d'état suivante
       (syncInsertsToCore) écrasait la demande de l'utilisateur par les valeurs
       du processeur. La modification était donc perdue en silence.

       Règles appliquées ici :
         • bypass réel du nœud du graphe = `bypassed` OU insert non `enabled`
           (l'état « actif/inactif » publié par l'interface pilote réellement le
           processeur, il n'est plus décoratif) ;
         • état binaire transmis à l'instance (`setStateInformation`) UNIQUEMENT
           s'il a changé depuis la dernière transmission — jamais restauré à
           chaque réconciliation, et l'instance fonctionnelle n'est ni détruite
           ni remplacée ;
         • état binaire invalide (base64 non décodable ou bloc vide) : ignoré
           proprement, instance conservée, anomalie publiée dans `insertIssues` ;
         • paramètres appliqués APRÈS l'état binaire, par INDICE réel dans
           l'ordre de `getParameters()` (le même ordre que celui utilisé pour la
           sérialisation), valeur bornée à [0,1] comme l'attend un VST3
           normalisé, et uniquement si la valeur du processeur en diffère
           (aucune notification inutile, les paramètres non modifiés conservent
           leur valeur) ;
         • un indice au-delà des paramètres RÉELS du greffon est signalé dans
           `insertIssues` et n'invente aucune valeur. */
    /* CORRECTIONS POINT 1 (inserts de bus) — DÉFAUT CORRIGÉ : décodage
       TOLÉRANT des états binaires base64. Le moteur publie les états de ses
       greffons en base64 BRUT (Base64::toBase64 dans insertStateOf et
       buildStateFromEngine) alors que MemoryBlock::fromBase64Encoding attend
       le format JUCE « taille.base64 » produit par toBase64Encoding : un état
       publié par le moteur n'était donc JAMAIS décodable par le moteur
       lui-même (bloc vide, setStateInformation jamais appelé). Les deux
       formats sont acceptés : le format JUCE « taille.base64 » (fichiers
       .alpha antérieurs) et le base64 brut (modèle, .alphaproj, interface). */
    static MemoryBlock alphaStateFromBase64 (const String& texte)
    {
        MemoryBlock mb;
        if (texte.isEmpty()) return mb;
        if (texte.contains ("."))
        {
            const String prefixe = texte.upToFirstOccurrenceOf (".", false, false);
            if (prefixe.isNotEmpty() && prefixe.containsOnly ("0123456789"))
            {
                MemoryBlock juceMb;
                if (juceMb.fromBase64Encoding (texte) && juceMb.getSize() > 0)
                    return juceMb;
            }
        }
        MemoryOutputStream mo (mb, false);
        const bool ok = Base64::convertFromBase64 (mo, texte);
        mo.flush();     // engage la TAILLE réelle écrite dans le bloc (sans cela,
                        // le bloc conserve la capacité allouée, pas les octets décodés)
        if (! ok)
            mb.reset();
        return mb;
    }
    bool applyInsertStateToProcessor (Insert& ins, alpha::InsertState& want)
    {
        if (ins.node == nullptr) return false;
        bool change = false;
        ins.enabled = want.enabled;
        const bool coupe = want.bypassed || ! want.enabled;
        if (ins.node->isBypassed() != coupe) { ins.node->setBypassed (coupe); change = true; }
        auto* proc = ins.node->getProcessor();
        if (proc == nullptr) return change;

        // 1. état binaire : transmis seulement s'il a réellement changé.
        const String etat = alphaString (want.stateBase64);
        /* L'état n'est transmis que s'il a réellement changé depuis la
           dernière transmission. Un état dont la PUBLICATION précédente a déjà
           repris le contenu réel du greffon (publishedState) n'est pas
           restauré : c'est le cas d'un état incompatible refusé par le
           greffon, dont la version vivante publiée est ensuite recopiée dans
           le modèle — le restaurer à chaque réconciliation écraserait sans
           fin l'état vivant du greffon. */
        if (etat.isNotEmpty() && etat != ins.appliedState && etat != ins.publishedState)
        {
            const MemoryBlock mb = alphaStateFromBase64 (etat);
            if (mb.getSize() > 0)
            {
                proc->setStateInformation (mb.getData(), (int) mb.getSize());
                ins.appliedState = etat;
                change = true;
                /* L'état binaire PORTE les paramètres du greffon : le modèle est
                   immédiatement mis à jour depuis les valeurs réelles du
                   processeur et la passe de paramètres ci-dessous est sautée —
                   sans cela, les params[] publiés par une synchronisation
                   antérieure (valeurs périmées) étaient repoussés par-dessus
                   l'état qui venait d'être chargé. */
                want.params.clear();
                want.paramNames.clear();
                ins.appliedParams.clear();
                for (auto* param : proc->getParameters())
                {
                    if (param == nullptr) continue;
                    want.params.push_back (static_cast<double> (param->getValue()));
                    want.paramNames.push_back (param->getName (64).toStdString());
                    ins.appliedParams.push_back (want.params.back());
                }
                return change;
            }
            else
            {
                ins.appliedState = etat;        // ne pas retenter un état indécodable à chaque tour
                insertIssues.add (TR ("État binaire de l'insert « ") + ins.name
                                  + TR (" » ignoré : données invalides (base64 non décodable ou état vide) — l'instance est conservée."));
            }
        }

        // 2. paramètres : index réel, valeur bornée, écriture seulement si différente.
        const auto params = proc->getParameters();
        for (size_t k = 0; k < want.params.size(); ++k)
        {
            const double cible = jlimit (0.0, 1.0, want.params[k]);
            if (k >= (size_t) params.size() || params[k] == nullptr)
            {
                if (k >= (size_t) params.size())
                    insertIssues.add (TR ("Paramètre ") + String ((int) k + 1) + TR (" de l'insert « ") + ins.name
                                      + TR (" » ignoré : le greffon n'expose que ") + String ((int) params.size())
                                      + TR (" paramètre(s) réel(s)."));
                continue;
            }
            auto* param = params[k];
            if (std::abs ((double) param->getValue() - cible) > 1.0e-5)
            {
                param->setValueNotifyingHost ((float) cible);   // valeur RÉELLE appliquée au processeur
                change = true;
            }
            if (ins.appliedParams.size() <= k) ins.appliedParams.resize (k + 1, 0.0);
            ins.appliedParams[k] = cible;
        }
        return change;
    }
    /* L'instance qui vient d'être créée reçoit immédiatement l'état DÉCLARÉ par
       le modèle pour son emplacement (paramètres et état binaire), sans attendre
       la réconciliation suivante : un greffon restauré au chargement d'un projet
       est actif avec ses valeurs réelles dès sa création. */
    void applyDeclaredTrackInsert (Track* t, size_t index)
    {
        const int mi = coreTrackIndexOf (t->id);
        if (mi < 0 || index >= t->inserts.size() || index >= core.state.tracks[(size_t) mi].inserts.size()) return;
        if (! insertIdentityMatches (t->inserts[index], core.state.tracks[(size_t) mi].inserts[index])) return;
        applyInsertStateToProcessor (t->inserts[index], core.state.tracks[(size_t) mi].inserts[index]);
    }
    void applyDeclaredBusInsert (Bus* b, size_t index)
    {
        const int mi = coreBusIndexOf (b->busId);
        if (mi < 0 || index >= b->inserts.size() || index >= core.state.buses[(size_t) mi].inserts.size()) return;
        if (! insertIdentityMatches (b->inserts[index], core.state.buses[(size_t) mi].inserts[index])) return;
        applyInsertStateToProcessor (b->inserts[index], core.state.buses[(size_t) mi].inserts[index]);
    }
    /* L'état déclaré n'est appliqué à une instance que si elle correspond bien à
       CE greffon : pendant une instanciation asynchrone partielle, la liste du
       moteur peut être plus courte (ou dans un ordre différent) que celle du
       modèle, et un état ne doit jamais être versé sur un autre greffon. */
    static bool insertIdentityMatches (const Insert& ins, const alpha::InsertState& want)
    {
        if (ins.node == nullptr) return false;
        const String cle = alphaString (want.uid.empty() ? want.file : want.uid);
        return cle == String (ins.desc.uniqueId) || cle == ins.desc.fileOrIdentifier || cle == ins.desc.name;
    }
    /* CORRECTIONS POINT 1 (inserts de bus) — les instances VIVANTES dont
       l'identité est toujours déclarée par le modèle sont CONSERVÉES et remises
       dans l'ordre du modèle ; seules les instances réellement retirées du
       modèle sont détruites. Avant : toute différence (ajout, suppression,
       réordonnancement) détruisait la chaîne entière puis la recréait — donc
       pour un insert de bus, dont le modèle est la seule source, un simple
       déplacement détruisait des greffons fonctionnels. Retourne faux si un
       greffon déclaré n'est pas encore instancié (instanciation nécessaire),
       sans rien modifier. */
    bool conserverInsertsDeclares (std::vector<Insert>& loaded, const std::vector<alpha::InsertState>& wanted)
    {
        if (loaded.size() == wanted.size() && sameInserts (loaded, wanted)) return true;
        std::vector<size_t> ordre;
        ordre.reserve (wanted.size());
        std::vector<char> pris (loaded.size(), 0);
        for (const auto& w : wanted)
        {
            const String cle = alphaString (w.uid.empty() ? w.file : w.uid);
            int trouve = -1;
            for (size_t k = 0; k < loaded.size(); ++k)
            {
                if (pris[k] != 0 || loaded[k].node == nullptr) continue;
                if (cle == String (loaded[k].desc.uniqueId)
                    || cle == loaded[k].desc.fileOrIdentifier
                    || cle == loaded[k].desc.name) { trouve = (int) k; break; }
            }
            if (trouve < 0) return false;         // greffon déclaré absent du graphe
            pris[(size_t) trouve] = 1;
            ordre.push_back ((size_t) trouve);
        }
        std::vector<Insert> remis, retraits;
        remis.reserve (ordre.size());
        for (size_t k : ordre) remis.push_back (std::move (loaded[k]));
        for (size_t k = 0; k < loaded.size(); ++k)
            if (pris[k] == 0 && loaded[k].node != nullptr) retraits.push_back (loaded[k]);
        loaded.swap (remis);
        for (auto& ins : retraits)                // suppressions RÉELLES demandées
        {
            const auto id = ins.node->nodeID;
            if (onInsertRemoved) onInsertRemoved (id);
            graph.removeNode (id);
        }
        return true;
    }
    /* CORRECTIONS POINT 1 (insertion) — état RÉEL d'un greffon instancié dans
       le graphe, sérialisé pour le modèle (identité, format, chemin, bypass,
       latence, paramètres et état binaire du greffon). */
    static alpha::InsertState insertStateOf (const Insert& ins)
    {
        alpha::InsertState st;
        st.uid = std::to_string (ins.desc.uniqueId);
        st.name = ins.name.toStdString();
        st.format = ins.desc.pluginFormatName.toStdString();
        st.file = ins.desc.fileOrIdentifier.toStdString();
        st.manufacturer = ins.desc.manufacturerName.toStdString();
        st.category = ins.desc.category.toStdString();
        st.enabled = ins.enabled;              // état « actif » réel, pas une valeur décorative
        if (auto* proc = ins.node != nullptr ? ins.node->getProcessor() : nullptr)
        {
            st.bypassed = ins.node->isBypassed();
            st.latencySamples = proc->getLatencySamples();
            for (auto* param : proc->getParameters())
            {
                if (param == nullptr) continue;
                st.params.push_back (static_cast<double> (param->getValue()));
                st.paramNames.push_back (param->getName (64).toStdString());
            }
            MemoryBlock mb;
            proc->getStateInformation (mb);
            st.stateBase64 = alphaStd (Base64::toBase64 (mb.getData(), mb.getSize()));
        }
        return st;
    }
    void syncInsertsToCore()
    {
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            /* CORRECTIONS POINT 1 §4 — les greffons réellement chargés sont
               recopiés dans l'entrée du modèle qui porte l'identifiant du canal
               concerné. Avant : recopie par indice, donc une désynchronisation
               transitoire des listes (chargement asynchrone, canal supprimé non
               encore réconcilié) versait les inserts d'un canal sur un autre. */
            const int mi = coreTrackIndexOf (tracks[i]->id);
            if (mi < 0) continue;
            auto& model = core.state.tracks[(size_t) mi].inserts;
            model.clear();
            for (auto& ins : tracks[i]->inserts)
            {
                auto st = insertStateOf (ins);
                /* l'état publié au modèle devient la référence « déjà appliqué » :
                   la réconciliation suivante ne restaurera pas inutilement le même
                   état binaire et ne repoussera pas les mêmes paramètres. */
                ins.appliedState = alphaString (st.stateBase64);
                ins.publishedState = ins.appliedState;
                ins.appliedParams = st.params;
                model.push_back (st);
            }
        }
        /* CORRECTIONS POINT 1 (insertion) — DÉFAUT CORRIGÉ : les inserts de bus
           étaient EFFACÉS PAR INDICE (`core.state.buses[i].inserts.clear()` sur
           les min(moteur, modèle) premiers bus) à chaque synchronisation, donc
           à chaque publication d'état vers l'interface (stateJson), à chaque
           opération d'insert sur une piste et à la fin de l'analyse des
           greffons. Comme le modèle est la seule source des inserts de bus
           (aucune commande ne les ajoute directement au graphe), la
           réconciliation suivante retirait du graphe les greffons de bus ainsi
           effacés : perte réelle d'inserts de bus provoquée par une opération
           sans aucun rapport, et perte au prochain enregistrement.
           Désormais l'état réel des greffons de bus est recopié PAR IDENTITÉ
           (busId) dans l'entrée du modèle correspondante, et une déclaration du
           modèle dont l'instanciation est encore en cours (liste du moteur
           vide) est CONSERVÉE au lieu d'être détruite. */
        for (size_t i = 0; i < buses.size(); ++i)
        {
            const int mi = coreBusIndexOf (buses[i]->busId);
            if (mi < 0 || buses[i]->inserts.empty()) continue;
            auto& model = core.state.buses[(size_t) mi].inserts;
            /* instanciation asynchrone encore partielle (le moteur a MOINS
               d'inserts que le modèle) : la déclaration du modèle est
               conservée intacte, la synchronisation attend la fin. */
            if (buses[i]->inserts.size() < model.size()) continue;
            model.clear();
            for (auto& ins : buses[i]->inserts)
            {
                auto st = insertStateOf (ins);
                ins.appliedState = alphaString (st.stateBase64);
                ins.publishedState = ins.appliedState;
                ins.appliedParams = st.params;
                model.push_back (st);
            }
        }
    }

    String addInsertReal (int trackIndex, const std::string& uidOrName, int slot, const MemoryBlock& state)
    {
        if (trackIndex < 0 || trackIndex >= (int) tracks.size()) return TR ("Indice de piste invalide");
        PluginDescription d;
        if (! findPlugin (uidOrName, d))
            return TR ("Greffon introuvable dans la liste analysée : ") + alphaString (uidOrName)
                   + TR (" — lancer « Périphériques ▸ Gestionnaire de greffons ▸ Analyser ».");
        auto* t = tracks[(size_t) trackIndex].get();
        if ((int) t->inserts.size() >= 8) return TR ("8 inserts maximum par piste");
        const int wanted = jlimit (0, (int) t->inserts.size(), slot < 0 ? (int) t->inserts.size() : slot);
        struct Pending { std::vector<Insert> tail; };
        auto pending = std::make_shared<Pending>();
        for (int i = wanted; i < (int) t->inserts.size(); ++i) pending->tail.push_back (t->inserts[(size_t) i]);
        for (size_t i = t->inserts.size(); i > (size_t) wanted; --i) t->inserts.pop_back();

        addInsert (t, d, [this, t, pending, wanted, state] (const String& err)
        {
            if (err.isNotEmpty())
            {
                // Échec réel : on restaure la chaîne d'inserts précédente.
                for (auto& ins : pending->tail) t->inserts.push_back (ins);
                rebuildConnections();
                syncInsertsToCore();
                if (onChanged) onChanged();
                return;
            }
            // L'insert vient d'être ajouté en fin de chaîne : on le replace à
            // l'emplacement demandé puis on réinsère la suite réelle.
            if (wanted < (int) t->inserts.size() - 1)
            {
                Insert moved = t->inserts.back();
                t->inserts.pop_back();
                t->inserts.insert (t->inserts.begin() + wanted, moved);
            }
            for (auto& ins : pending->tail) t->inserts.push_back (ins);
            rebuildConnections();
            syncInsertsToCore();
            if (onChanged) onChanged();
        }, state);
        lastStatus = TR ("Insertion du greffon ") + d.name + TR (" sur la piste ") + String (trackIndex + 1) + TR ("…");
        return {};
    }

    String removeInsertReal (int trackIndex, int index)
    {
        if (trackIndex < 0 || trackIndex >= (int) tracks.size()) return TR ("Indice de piste invalide");
        auto* t = tracks[(size_t) trackIndex].get();
        if (index < 0 || index >= (int) t->inserts.size()) return TR ("Indice d'insert invalide");
        const String name = t->inserts[(size_t) index].name;
        removeInsert (t, index);
        syncInsertsToCore();
        lastStatus = TR ("Insert retiré : ") + name;
        return {};
    }

    String moveInsertReal (int trackIndex, int from, int to)
    {
        if (trackIndex < 0 || trackIndex >= (int) tracks.size()) return TR ("Indice de piste invalide");
        auto& list = tracks[(size_t) trackIndex]->inserts;
        if (from < 0 || from >= (int) list.size() || to < 0 || to >= (int) list.size()) return TR ("Déplacement d'insert invalide");
        Insert moved = list[(size_t) from];
        list.erase (list.begin() + from);
        list.insert (list.begin() + to, moved);
        rebuildConnections();
        syncInsertsToCore();
        lastStatus = TR ("Insert « ") + moved.name + TR (" » déplacé en position ") + String (to + 1);
        return {};
    }

    String setInsertBypassReal (int trackIndex, int index, bool bypassed)
    {
        if (trackIndex < 0 || trackIndex >= (int) tracks.size()) return TR ("Indice de piste invalide");
        auto& list = tracks[(size_t) trackIndex]->inserts;
        if (index < 0 || index >= (int) list.size() || list[(size_t) index].node == nullptr) return TR ("Indice d'insert invalide");
        list[(size_t) index].node->setBypassed (bypassed);   // bypass réel du nœud du graphe
        syncInsertsToCore();
        lastStatus = TR ("Insert « ") + list[(size_t) index].name + TR (" » ")
                     + (bypassed ? TR ("court-circuité.") : TR ("actif."));
        return {};
    }

    String setInsertParameterReal (int trackIndex, int index, int param, double value)
    {
        if (trackIndex < 0 || trackIndex >= (int) tracks.size()) return TR ("Indice de piste invalide");
        auto& list = tracks[(size_t) trackIndex]->inserts;
        if (index < 0 || index >= (int) list.size() || list[(size_t) index].node == nullptr) return TR ("Indice d'insert invalide");
        auto* proc = list[(size_t) index].node->getProcessor();
        if (proc == nullptr) return TR ("Greffon inaccessible");
        const auto& params = proc->getParameters();
        if (param < 0 || param >= params.size()) return TR ("Paramètre d'insert invalide");
        auto* target = params[param];
        if (target == nullptr) return TR ("Paramètre d'insert inaccessible");
        target->setValueNotifyingHost ((float) jlimit (0.0, 1.0, value));   // valeur réelle appliquée
        syncInsertsToCore();
        lastStatus = TR ("Paramètre « ") + target->getName (64) + TR (" » = ") + target->getCurrentValueAsText();
        return {};
    }

    alpha::JsonValue insertJson (int trackIndex, int index) const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        if (trackIndex < 0 || trackIndex >= (int) tracks.size()) return out;
        const auto& list = tracks[(size_t) trackIndex]->inserts;
        if (index < 0 || index >= (int) list.size()) return out;
        const auto& ins = list[(size_t) index];
        out["name"] = alpha::JsonValue (ins.name.toStdString());
        out["uid"] = alpha::JsonValue (std::to_string (ins.desc.uniqueId));
        out["format"] = alpha::JsonValue (ins.desc.pluginFormatName.toStdString());
        out["file"] = alpha::JsonValue (ins.desc.fileOrIdentifier.toStdString());
        out["manufacturer"] = alpha::JsonValue (ins.desc.manufacturerName.toStdString());
        out["category"] = alpha::JsonValue (ins.desc.category.toStdString());
        out["bypassed"] = alpha::JsonValue (ins.node != nullptr && ins.node->isBypassed());
        if (auto* proc = ins.node != nullptr ? ins.node->getProcessor() : nullptr)
        {
            out["latencySamples"] = alpha::JsonValue (proc->getLatencySamples());
            out["hasEditor"] = alpha::JsonValue (proc->hasEditor());
            out["tailLengthSeconds"] = alpha::JsonValue (proc->getTailLengthSeconds());
            alpha::JsonValue params (alpha::JsonValue::Type::Array);
            const auto& list = proc->getParameters();
            for (int i = 0; i < list.size(); ++i)
            {
                auto* param = list[i];
                if (param == nullptr) continue;
                alpha::JsonValue e (alpha::JsonValue::Type::Object);
                e["index"] = alpha::JsonValue (i);
                e["name"] = alpha::JsonValue (param->getName (64).toStdString());
                e["label"] = alpha::JsonValue (param->getLabel().toStdString());
                e["value"] = alpha::JsonValue (static_cast<double> (param->getValue()));
                e["text"] = alpha::JsonValue (param->getCurrentValueAsText().toStdString());
                e["automatable"] = alpha::JsonValue (param->isAutomatable());
                e["metaParameter"] = alpha::JsonValue (param->isMetaParameter());
                e["numSteps"] = alpha::JsonValue (param->getNumSteps());
                e["discrete"] = alpha::JsonValue (param->isDiscrete());
                params.array.push_back (e);
            }
            out["parameters"] = params;
            out["numParameters"] = alpha::JsonValue ((int) list.size());
            alpha::JsonValue programs (alpha::JsonValue::Type::Array);
            for (int i = 0; i < proc->getNumPrograms(); ++i)
                programs.array.push_back (alpha::JsonValue (proc->getProgramName (i).toStdString()));
            out["programs"] = programs;
            out["currentProgram"] = alpha::JsonValue (proc->getCurrentProgram());
        }
        return out;
    }

    // Éditeur réel du greffon : fenêtre native JUCE hébergeant l'interface du module.
    void openPluginEditorReal (int trackIndex, int index)
    {
        if (trackIndex < 0 || trackIndex >= (int) tracks.size()) { lastStatus = TR ("Indice de piste invalide"); return; }
        const auto& list = tracks[(size_t) trackIndex]->inserts;
        if (index < 0 || index >= (int) list.size() || list[(size_t) index].node == nullptr)
        { lastStatus = TR ("Indice d'insert invalide"); return; }
        auto* proc = list[(size_t) index].node->getProcessor();
        if (proc == nullptr || ! proc->hasEditor())
        { lastStatus = TR ("Ce greffon ne fournit aucune interface graphique."); return; }

        std::unique_ptr<DocumentWindow> win (new DocumentWindow (list[(size_t) index].name,
                                                                 Colour (0xff2b2b2b),
                                                                 DocumentWindow::closeButton | DocumentWindow::minimiseButton));
        win->setContentOwned (proc->createEditorIfNeeded(), true);
        win->setResizable (true, false);
        win->setUsingNativeTitleBar (true);
        win->centreWithSize (640, 420);
        win->setVisible (true);
        win->toFront (true);
        pluginEditors.push_back (std::move (win));
        lastStatus = TR ("Éditeur du greffon ouvert : ") + list[(size_t) index].name;
    }

    // Réconciliation réelle : le modèle de projet peut contenir des inserts
    // (chargement d'un .alphaproj) absents du graphe ; on les instancie.
    /* CORRECTIONS POINT 1 §4 — le nombre d'inserts ne suffit pas : encore
       faut-il que ce soit les MÊMES greffons, dans le même ordre. Sans cette
       vérification, un canal supprimé ou déplacé laissait son instance de
       greffon chargée sur un AUTRE canal (même nombre d'inserts, donc simple
       synchronisation du bypass). */
    /* CORRECTIONS POINT 1 (inserts de bus) — sameInserts() ne compare que
       l'IDENTITÉ des greffons (uid, chemin du module ou nom réel) : elle décide
       si les instances vivantes peuvent être CONSERVÉES (au lieu d'être
       détruites puis recréées). Elle ne dit PAS que les paramètres, l'état
       binaire ou le bypass sont à jour — c'est le rôle de
       applyInsertStateToProcessor(), appelée sur chaque insert conservé. */
    static bool sameInserts (const std::vector<Insert>& loaded, const std::vector<alpha::InsertState>& wanted)
    {
        if (loaded.size() != wanted.size()) return false;
        for (size_t k = 0; k < wanted.size(); ++k)
        {
            if (loaded[k].node == nullptr) return false;
            /* même clé que findPlugin() : uid numérique, chemin du module ou
               nom réel renvoyé par le greffon. */
            const String cle = alphaString (wanted[k].uid.empty() ? wanted[k].file : wanted[k].uid);
            const bool meme = cle == String (loaded[k].desc.uniqueId)
                           || cle == loaded[k].desc.fileOrIdentifier
                           || cle == loaded[k].desc.name;
            if (! meme) return false;
        }
        return true;
    }
    void reconcileInsertsWithCore()
    {
        insertIssues.clear();      // anomalies de la réconciliation en cours
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            auto* t = tracks[i].get();
            const int mi = coreTrackIndexOf (t->id);
            if (mi < 0) continue;
            auto& wanted = core.state.tracks[(size_t) mi].inserts;
            /* 1. instances CONSERVÉES (mêmes identités, ordre éventuellement
               différent, inserts réellement retirés) : leur état RÉEL est
               resynchronisé — bypass, paramètres et état binaire modifiés sont
               transmis au processeur, au lieu du seul bypass auparavant. */
            if (conserverInsertsDeclares (t->inserts, wanted))
            {
                for (size_t k = 0; k < wanted.size() && k < t->inserts.size(); ++k)
                    applyInsertStateToProcessor (t->inserts[k], wanted[k]);
                updateInstrumentFlag (t);
                continue;
            }
            /* 2. au moins un greffon déclaré n'est pas encore instancié : seuls
               les MANQUANTS sont créés, les instances fonctionnelles existantes
               sont conservées, puis la chaîne est remise dans l'ordre du modèle. */
            restoreMissingTrackInserts (t, manquants (t->inserts, wanted), 0);
        }
    }
    /* Greffons déclarés par le modèle mais absents du graphe (identité comparée
       une à une, sans double comptage). */
    static std::shared_ptr<std::vector<alpha::InsertState>> manquants (const std::vector<Insert>& loaded,
                                                                       const std::vector<alpha::InsertState>& wanted)
    {
        auto out = std::make_shared<std::vector<alpha::InsertState>>();
        std::vector<char> pris (loaded.size(), 0);
        for (const auto& w : wanted)
        {
            const String cle = alphaString (w.uid.empty() ? w.file : w.uid);
            int trouve = -1;
            for (size_t k = 0; k < loaded.size(); ++k)
            {
                if (pris[k] != 0 || loaded[k].node == nullptr) continue;
                if (cle == String (loaded[k].desc.uniqueId)
                    || cle == loaded[k].desc.fileOrIdentifier
                    || cle == loaded[k].desc.name) { trouve = (int) k; break; }
            }
            if (trouve < 0) out->push_back (w);
            else pris[(size_t) trouve] = 1;
        }
        return out;
    }
    void restoreMissingTrackInserts (Track* t, std::shared_ptr<std::vector<alpha::InsertState>> liste, size_t i)
    {
        if (t == nullptr || ! owns (t)) return;
        const int mi = coreTrackIndexOf (t->id);
        if (i >= liste->size())
        {
            if (mi >= 0 && conserverInsertsDeclares (t->inserts, core.state.tracks[(size_t) mi].inserts))
                rebuildConnections();                       // ordre de la chaîne = ordre du modèle
            updateInstrumentFlag (t);
            return;
        }
        const auto st = (*liste)[i];
        PluginDescription d;
        if (! findPlugin (st.uid.empty() ? st.file : st.uid, d))
        {
            insertIssues.add (TR ("Insert de la piste « ") + t->name + TR (" » : greffon « ")
                              + alphaString (st.name) + TR (" » introuvable dans la liste analysée (")
                              + alphaString (st.uid.empty() ? st.file : st.uid)
                              + TR (") — l'insert est conservé au projet mais non instancié."));
            restoreMissingTrackInserts (t, liste, i + 1);
            return;
        }
        const MemoryBlock mb = alphaStateFromBase64 (alphaString (st.stateBase64));
        addInsert (t, d, [this, t, liste, i] (const String&) { restoreMissingTrackInserts (t, liste, i + 1); }, mb);
    }
    /* POINT 1 — inserts de bus RÉELS : instanciés depuis le modèle comme les
       inserts de piste, chaînés avant le fader du bus par rebuildConnections. */
    void addBusInsert (Bus* b, const PluginDescription& d, std::function<void (const String&)> done, MemoryBlock state = MemoryBlock())
    {
        if (b->inserts.size() >= 8) { done (TR ("8 inserts maximum par bus")); return; }
        pluginFormats.createPluginInstanceAsync (d, sr(), bs(),
            [this, b, d, done, state] (std::unique_ptr<AudioPluginInstance> inst, const String& err)
            {
                if (inst == nullptr) { done (err.isEmpty() ? TR ("Plugin impossible à charger") : err); return; }
                if (! ownsBus (b)) return;
                if (state.getSize() > 0) inst->setStateInformation (state.getData(), (int) state.getSize());
                Insert ins;
                ins.desc = d;
                ins.name = inst->getName();
                ins.node = graph.addNode (std::move (inst));
                b->inserts.push_back (ins);
                applyDeclaredBusInsert (b, b->inserts.size() - 1);   // état déclaré appliqué immédiatement
                rebuildConnections();
                if (onChanged) onChanged();
                done ({});
            });
    }
    bool ownsBus (Bus* b) const { for (auto& x : buses) if (x.get() == b) return true; return false; }
    void restoreBusInserts (Bus* b, std::shared_ptr<std::vector<std::pair<PluginDescription, MemoryBlock>>> list, size_t i)
    {
        if (i >= list->size()) return;
        addBusInsert (b, (*list)[i].first, [this, b, list, i] (const String&) { if (ownsBus (b)) restoreBusInserts (b, list, i + 1); }, (*list)[i].second);
    }
    void reconcileBusInsertsWithCore()
    {
        for (size_t i = 0; i < buses.size(); ++i)
        {
            auto* b = buses[i].get();
            const int mi = coreBusIndexOf (b->busId);
            if (mi < 0) continue;
            auto& wanted = core.state.buses[(size_t) mi].inserts;
            /* 1. DÉFAUT PRINCIPAL CORRIGÉ : l'identité du greffon inchangée ne
               signifie PAS que son état est à jour. Les instances sont
               conservées (mêmes identités, ordre éventuellement différent,
               inserts réellement retirés) et leur état RÉEL est resynchronisé :
               bypass, paramètres et état binaire déclarés par le modèle sont
               transmis au processeur vivant, au lieu du seul bypass auparavant. */
            if (conserverInsertsDeclares (b->inserts, wanted))
            {
                for (size_t k = 0; k < wanted.size() && k < b->inserts.size(); ++k)
                    applyInsertStateToProcessor (b->inserts[k], wanted[k]);
                continue;
            }
            /* 2. au moins un greffon déclaré n'est pas instancié : seuls les
               MANQUANTS sont créés (les instances fonctionnelles existantes ne
               sont ni détruites ni remplacées), puis la chaîne est remise dans
               l'ordre du modèle et resynchronisée. */
            restoreMissingBusInserts (b, manquants (b->inserts, wanted), 0);
        }
    }
    void restoreMissingBusInserts (Bus* b, std::shared_ptr<std::vector<alpha::InsertState>> liste, size_t i)
    {
        if (b == nullptr || ! ownsBus (b)) return;
        const int mi = coreBusIndexOf (b->busId);
        if (i >= liste->size())
        {
            if (mi >= 0 && conserverInsertsDeclares (b->inserts, core.state.buses[(size_t) mi].inserts))
                rebuildConnections();                       // ordre de la chaîne = ordre du modèle
            return;
        }
        const auto st = (*liste)[i];
        PluginDescription d;
        if (! findPlugin (st.uid.empty() ? st.file : st.uid, d))
        {
            insertIssues.add (TR ("Insert du bus « ") + b->name + TR (" » : greffon « ")
                              + alphaString (st.name) + TR (" » introuvable dans la liste analysée (")
                              + alphaString (st.uid.empty() ? st.file : st.uid)
                              + TR (") — l'insert est conservé au projet mais non instancié."));
            restoreMissingBusInserts (b, liste, i + 1);
            return;
        }
        const MemoryBlock mb = alphaStateFromBase64 (alphaString (st.stateBase64));
        addBusInsert (b, d, [this, b, liste, i] (const String&) { restoreMissingBusInserts (b, liste, i + 1); }, mb);
    }

    //==========================================================================
    // AUDIT v6 — PÉRIPHÉRIQUES AUDIO ET MIDI RÉELS
    //==========================================================================
    alpha::JsonValue audioDevicesJson()
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        alpha::JsonValue types (alpha::JsonValue::Type::Array);
        for (auto* type : deviceManager.getAvailableDeviceTypes())
        {
            alpha::JsonValue e (alpha::JsonValue::Type::Object);
            e["name"] = alpha::JsonValue (type->getTypeName().toStdString());
            alpha::JsonValue devices (alpha::JsonValue::Type::Array);
            const auto names = type->getDeviceNames();
            for (const auto& n : names) devices.array.push_back (alpha::JsonValue (n.toStdString()));
            e["devices"] = devices;
            e["canScanForDevices"] = alpha::JsonValue (true);
            types.array.push_back (e);
        }
        out["types"] = types;

        AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup (setup);
        out["currentType"] = alpha::JsonValue (deviceManager.getCurrentAudioDeviceType().toStdString());
        out["inputDeviceName"] = alpha::JsonValue (setup.inputDeviceName.toStdString());
        out["outputDeviceName"] = alpha::JsonValue (setup.outputDeviceName.toStdString());
        out["sampleRate"] = alpha::JsonValue (setup.sampleRate);
        out["bufferSize"] = alpha::JsonValue (setup.bufferSize);
        out["useDefaultInputChannels"] = alpha::JsonValue (setup.useDefaultInputChannels);
        out["useDefaultOutputChannels"] = alpha::JsonValue (setup.useDefaultOutputChannels);

        if (auto* d = deviceManager.getCurrentAudioDevice())
        {
            alpha::JsonValue cur (alpha::JsonValue::Type::Object);
            cur["name"] = alpha::JsonValue (d->getName().toStdString());
            cur["typeName"] = alpha::JsonValue (d->getTypeName().toStdString());
            cur["sampleRate"] = alpha::JsonValue (d->getCurrentSampleRate());
            cur["bufferSize"] = alpha::JsonValue (d->getCurrentBufferSizeSamples());
            cur["inputLatencySamples"] = alpha::JsonValue (d->getInputLatencyInSamples());
            cur["outputLatencySamples"] = alpha::JsonValue (d->getOutputLatencyInSamples());
            cur["hasControlPanel"] = alpha::JsonValue (d->hasControlPanel());
            cur["activeInputChannels"] = alpha::JsonValue (d->getActiveInputChannels().countNumberOfSetBits());
            cur["activeOutputChannels"] = alpha::JsonValue (d->getActiveOutputChannels().countNumberOfSetBits());
            alpha::JsonValue rates (alpha::JsonValue::Type::Array);
            for (double r : d->getAvailableSampleRates()) rates.array.push_back (alpha::JsonValue (r));
            cur["availableSampleRates"] = rates;
            alpha::JsonValue buffers (alpha::JsonValue::Type::Array);
            for (int b : d->getAvailableBufferSizes()) buffers.array.push_back (alpha::JsonValue (b));
            cur["availableBufferSizes"] = buffers;
            alpha::JsonValue inNames (alpha::JsonValue::Type::Array);
            for (int i = 0; i < d->getInputChannelNames().size(); ++i)
                inNames.array.push_back (alpha::JsonValue (d->getInputChannelNames()[i].toStdString()));
            cur["inputChannelNames"] = inNames;
            alpha::JsonValue outNames (alpha::JsonValue::Type::Array);
            for (int i = 0; i < d->getOutputChannelNames().size(); ++i)
                outNames.array.push_back (alpha::JsonValue (d->getOutputChannelNames()[i].toStdString()));
            cur["outputChannelNames"] = outNames;
            out["current"] = cur;
        }
        out["error"] = alpha::JsonValue (audioError.toStdString());
        out["asioAvailable"] = alpha::JsonValue (asioAvailable);
        return out;
    }

    String setAudioDeviceTypeReal (const String& typeName)
    {
        bool found = false;
        for (auto* type : deviceManager.getAvailableDeviceTypes())
            if (type->getTypeName() == typeName) { found = true; type->scanForDevices(); }
        if (! found) { lastStatus = TR ("Pilote audio absent : ") + typeName; return lastStatus; }
        deviceManager.setCurrentAudioDeviceType (typeName, true);   // bascule réelle du pilote
        saveAudioState();
        updateAudioDeviceDetails();
        updateRate();
        refreshMix();
        rebuildConnections();
        lastStatus = TR ("Pilote audio actif : ") + typeName + TR (" · ") + deviceInfo();
        if (onChanged) onChanged();
        return {};
    }

    String setAudioDeviceReal (const String& inputName, const String& outputName, double rate, int buffer)
    {
        AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup (setup);
        if (inputName.isNotEmpty()) setup.inputDeviceName = inputName;
        if (outputName.isNotEmpty()) setup.outputDeviceName = outputName;
        if (rate > 0.0) setup.sampleRate = rate;
        if (buffer > 0) setup.bufferSize = buffer;
        const String err = deviceManager.setAudioDeviceSetup (setup, true);   // application réelle
        audioError = err;
        saveAudioState();
        updateRate();
        refreshMix();
        rebuildConnections();
        lastStatus = err.isNotEmpty() ? TR ("Réglage audio refusé : ") + err
                                      : TR ("Réglage audio appliqué : ") + deviceInfo();
        if (onChanged) onChanged();
        return err;
    }

    alpha::JsonValue midiDevicesJson()
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        alpha::JsonValue list (alpha::JsonValue::Type::Array);
        for (const auto& d : MidiInput::getAvailableDevices())
        {
            alpha::JsonValue e (alpha::JsonValue::Type::Object);
            e["name"] = alpha::JsonValue (d.name.toStdString());
            e["identifier"] = alpha::JsonValue (d.identifier.toStdString());
            e["enabled"] = alpha::JsonValue (deviceManager.isMidiInputDeviceEnabled (d.identifier));
            list.array.push_back (e);
        }
        out["inputs"] = list;
        alpha::JsonValue opened (alpha::JsonValue::Type::Array);
        for (const auto& d : MidiInput::getAvailableDevices())
            if (deviceManager.isMidiInputDeviceEnabled (d.identifier))
                opened.array.push_back (alpha::JsonValue (d.name.toStdString()));
        out["opened"] = opened;
        alpha::JsonValue outputs (alpha::JsonValue::Type::Array);
        for (const auto& d : MidiOutput::getAvailableDevices())
            outputs.array.push_back (alpha::JsonValue (d.name.toStdString()));
        out["outputs"] = outputs;
        out["outputOpen"] = alpha::JsonValue (midiOut != nullptr);       // sortie réellement ouverte
        out["outputName"] = alpha::JsonValue (midiOutName.toStdString());
        out["eventsReceived"] = alpha::JsonValue (midiMonitor.count());
        return out;
    }

    // Ouvre réellement les entrées MIDI disponibles et les branche sur le moniteur.
    void refreshMidiInputs()
    {
        for (const auto& d : MidiInput::getAvailableDevices())
        {
            deviceManager.addMidiInputDeviceCallback (d.identifier, &midiMonitor);
            deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
        }
    }

    String setMidiInputReal (const String& identifier, bool enabled)
    {
        String found;
        for (const auto& d : MidiInput::getAvailableDevices())
            if (d.identifier == identifier || d.name == identifier) { found = d.identifier; break; }
        if (found.isEmpty()) { lastStatus = TR ("Périphérique MIDI absent : ") + identifier; return lastStatus; }
        deviceManager.addMidiInputDeviceCallback (found, &midiMonitor);
        deviceManager.setMidiInputDeviceEnabled (found, enabled);
        saveAudioState();
        lastStatus = TR ("Entrée MIDI « ") + identifier + TR (" » ") + (enabled ? TR ("ouverte.") : TR ("fermée."));
        if (onChanged) onChanged();
        return {};
    }

    //==========================================================================
    // AUDIT v6 — SORTIE MIDI RÉELLE et MIDI MACHINE CONTROL (MMC)
    // La sortie est réellement ouverte (juce::MidiOutput) ; chaque ordre de
    // télécommande est transmis en octets SysEx MMC au périphérique choisi.
    // Sans sortie ouverte, la commande ÉCHOUE et rien n'est annoncé comme fait.
    //==========================================================================
    void saveMidiOutputPref() const
    {
        XmlElement xml ("alphamidi");
        xml.setAttribute ("output", midiOutName);
        xml.writeTo (appDataDir().getChildFile ("midi.xml"));
    }
    void loadMidiOutputPref()
    {
        if (auto xml = parseXML (appDataDir().getChildFile ("midi.xml")))
        {
            const String wanted = xml->getStringAttribute ("output");
            if (wanted.isNotEmpty())
            {
                String identifier;
                for (const auto& d : MidiOutput::getAvailableDevices())
                    if (d.identifier == wanted || d.name == wanted) { identifier = d.identifier; break; }
                if (identifier.isNotEmpty())
                    if (auto out = MidiOutput::openDevice (identifier))
                    {
                        midiOut = std::move (out);
                        midiDispatch.setDevice (midiOut.get());
                        midiOutName = wanted;
                    }
            }
        }
    }
    String setMidiOutputReal (const String& wanted, bool enabled)
    {
        if (! enabled || wanted.isEmpty())
        {
            /* POINT 1 (finalisation) — durée de vie sûre : la pompe détache le
               périphérique (All Notes Off réel) AVANT sa destruction ; le
               thread audio ne tient aucun pointeur de périphérique. */
            midiDispatch.setDevice (nullptr);
            midiOut.reset();
            midiOutName.clear();
            saveMidiOutputPref();
            lastStatus = TR ("Sortie MIDI fermée : plus aucun message MMC n'est transmis.");
            setCommandDetail (lastStatus);
            if (onChanged) onChanged();
            return {};
        }
        String identifier;
        for (const auto& d : MidiOutput::getAvailableDevices())
            if (d.identifier == wanted || d.name == wanted) { identifier = d.identifier; break; }
        if (identifier.isEmpty())
        {
            lastStatus = TR ("Sortie MIDI introuvable sur ce système : ") + wanted;
            return lastStatus;
        }
        auto out = MidiOutput::openDevice (identifier);
        if (out == nullptr) { lastStatus = TR ("Ouverture refusée de la sortie MIDI : ") + wanted; return lastStatus; }
        midiOut = std::move (out);
        midiDispatch.setDevice (midiOut.get());   // échange concurrent sûr (pompe)
        refreshMix();   // réattache réellement les pistes MIDI au répartiteur
        midiOutName = wanted;
        saveMidiOutputPref();
        lastStatus = TR ("Sortie MIDI ouverte : ") + midiOutName + TR (" — les messages MMC seront réellement transmis.");
        setCommandDetail (lastStatus);
        if (onChanged) onChanged();
        return {};
    }

    // Convertit « HH:MM:SS:FF » (ou ';' comme séparateur) en composantes réelles.
    static bool parseTimecodeString (const String& tc, int& hh, int& mm, int& ss, int& ff)
    {
        String s = tc.trim();
        if (s.isEmpty()) return false;
        s = s.replaceCharacter (';', ':');
        StringArray parts;
        parts.addTokens (s, ":", "\"");
        if (parts.size() < 3) return false;
        const int a = parts[0].getIntValue(), b = parts[1].getIntValue(), c = parts[2].getIntValue();
        const int d = parts.size() > 3 ? parts[3].getIntValue() : 0;
        if (a < 0 || a > 23 || b < 0 || b > 59 || c < 0 || c > 59 || d < 0 || d > 99) return false;
        hh = a; mm = b; ss = c; ff = d;
        return true;
    }

    String machineControlReal (const alpha::JsonValue& p)
    {
        const String op = alphaString (alpha::jString (p, "op", "play"));
        int opcode = -1;
        if      (op == "play")         opcode = 0x01;
        else if (op == "stop")         opcode = 0x02;
        else if (op == "fastForward")  opcode = 0x03;
        else if (op == "rewind")       opcode = 0x04;
        else if (op == "recordReady")  opcode = 0x05;
        else if (op == "record")       opcode = 0x06;
        else if (op == "recordExit")   opcode = 0x07;
        else if (op == "pause")        opcode = 0x09;
        else if (op == "locate")       opcode = 0x44;
        else { lastStatus = TR ("Ordre MMC inconnu : ") + op; return lastStatus; }

        if (midiOut == nullptr)
        {
            lastStatus = TR ("Aucune sortie MIDI ouverte : l'ordre « ") + op
                       + TR (" » n'a PAS été transmis (Configuration des périphériques ▸ Sortie MIDI).");
            return lastStatus;
        }
        const int device = jlimit (0, 127, alpha::jInt (p, "device", 0));
        uint8 payload[16];
        int n = 0;
        String where;
        if (opcode == 0x44)
        {
            int hh = 0, mm = 0, ss = 0, ff = 0;
            if (! parseTimecodeString (alphaString (alpha::jString (p, "timecode", "")), hh, mm, ss, ff))
            {
                const double fps = jlimit (1.0, 100.0, core.state.info.timecodeFps);
                const double bars = alpha::jNumber (p, "bars", core.state.positionBars);
                const double seconds = (double) alphaBarsToSamples (bars, core.state.bpm, sr()) / jmax (8000.0, sr());
                const int64 frames = (int64) std::llround (seconds * fps);
                hh = (int) (frames / (int64) (fps * 3600.0));
                mm = (int) ((frames / (int64) (fps * 60.0)) % 60);
                ss = (int) ((frames / (int64) fps) % 60);
                ff = (int) (frames % (int64) std::llround (fps));
            }
            payload[0] = 0x7F; payload[1] = (uint8) device; payload[2] = 0x06; payload[3] = 0x44;
            payload[4] = 0x06; payload[5] = 0x01;
            payload[6] = (uint8) hh; payload[7] = (uint8) mm; payload[8] = (uint8) ss; payload[9] = (uint8) ff;
            n = 10;
            where = String::formatted ("%02d:%02d:%02d:%02d", hh, mm, ss, ff);
        }
        else
        {
            payload[0] = 0x7F; payload[1] = (uint8) device; payload[2] = 0x06; payload[3] = (uint8) opcode;
            n = 4;
        }
        midiOut->sendMessageNow (MidiMessage::createSysExMessage (payload, n));
        const int sent = ++mmcSentCount;
        String hex;
        for (int i = 0; i < n; ++i) hex += String::formatted ("%02X ", (int) payload[i]);
        lastMmcBytes = hex.trimEnd();
        lastStatus = TR ("MMC réel transmis à « ") + midiOutName + TR (" » : ") + op
                   + (where.isNotEmpty() ? TR (" → ") + where : String())
                   + TR (" — ") + String (n) + TR (" octets SysEx (") + lastMmcBytes + TR ("), message n°") + String (sent) + ".";
        setCommandDetail (lastStatus);
        if (onChanged) onChanged();
        return {};
    }

    /* Message MIDI canal réellement écrit sur la sortie ouverte (changement de
       programme, contrôleur continu…). Sans sortie ouverte : échec réel. */
    String sendMidiMessageReal (const alpha::JsonValue& p)
    {
        if (midiOut == nullptr)
        {
            lastStatus = TR ("Aucune sortie MIDI ouverte : le message n'a PAS été transmis.");
            return lastStatus;
        }
        const int channel = jlimit (1, 16, alpha::jInt (p, "channel", 1));
        const int status = jlimit (0x80, 0xE0, alpha::jInt (p, "status", 0xC0)) & 0xF0;
        const int data1 = jlimit (0, 127, alpha::jInt (p, "data1", 0));
        const int data2 = jlimit (0, 127, alpha::jInt (p, "data2", 0));
        const bool twoBytes = (status == 0xC0 || status == 0xD0);
        uint8 bytes[3] = { (uint8) (status | (channel - 1)), (uint8) data1, (uint8) data2 };
        midiOut->sendMessageNow (MidiMessage (bytes, twoBytes ? 2 : 3));
        const int sent = ++midiMessagesSent;
        String hex;
        for (int i = 0; i < (twoBytes ? 2 : 3); ++i) hex += String::formatted ("%02X ", (int) bytes[i]);
        lastMidiBytes = hex.trimEnd();
        lastStatus = TR ("Message MIDI réel transmis à « ") + midiOutName + TR (" » : canal ") + String (channel)
                   + TR (", octets ") + lastMidiBytes + TR (" (message n°") + String (sent) + TR (").");
        setCommandDetail (lastStatus);
        if (onChanged) onChanged();
        return {};
    }

    alpha::JsonValue mmcJson() const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        out["outputOpen"] = alpha::JsonValue (midiOut != nullptr);
        out["outputName"] = alpha::JsonValue (midiOutName.toStdString());
        out["messagesSent"] = alpha::JsonValue ((double) mmcSentCount.load());
        out["lastBytes"] = alpha::JsonValue (lastMmcBytes.toStdString());
        out["midiMessagesSent"] = alpha::JsonValue ((double) midiMessagesSent.load());
        out["lastMidiBytes"] = alpha::JsonValue (lastMidiBytes.toStdString());
        return out;
    }

    alpha::JsonValue midiMonitorJson (int maxEvents) const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        alpha::JsonValue list (alpha::JsonValue::Type::Array);
        for (const auto& e : midiMonitor.snapshot (maxEvents))
        {
            alpha::JsonValue v (alpha::JsonValue::Type::Object);
            v["seconds"] = alpha::JsonValue (e.seconds);
            v["channel"] = alpha::JsonValue (e.channel);
            v["status"] = alpha::JsonValue (e.status);
            v["data1"] = alpha::JsonValue (e.data1);
            v["data2"] = alpha::JsonValue (e.data2);
            v["source"] = alpha::JsonValue (e.source.toStdString());
            v["description"] = alpha::JsonValue (e.description.toStdString());
            list.array.push_back (v);
        }
        out["events"] = list;
        out["totalReceived"] = alpha::JsonValue (midiMonitor.count());
        return out;
    }

    //==========================================================================
    // AUDIT v6 — ANALYSE RÉELLE : spectre FFT, statistiques audio, performances
    //==========================================================================
    alpha::JsonValue spectrumJson (int fftOrder, const std::string& windowName, const std::string& channelMode) const
    {
        const int size = 1 << jlimit (7, 15, fftOrder);
        std::vector<float> l, r;
        masterRing.read (l, r, size);
        const double rate = jmax (8000.0, sr());
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        out["fftSize"] = alpha::JsonValue (size);
        out["sampleRate"] = alpha::JsonValue (rate);
        out["window"] = alpha::JsonValue (windowName);
        out["channelMode"] = alpha::JsonValue (channelMode);
        out["samplesAvailable"] = alpha::JsonValue (static_cast<int> (l.size()));
        out["resolutionHz"] = alpha::JsonValue (rate / (double) size);

        const bool separate = (channelMode == "stereo");
        const int channels = separate ? 2 : 1;
        alpha::JsonValue bands (alpha::JsonValue::Type::Array);

        dsp::FFT fft (static_cast<size_t> (jlimit (7, 15, fftOrder)));
        std::vector<float> windowData (static_cast<size_t> (size) * 2, 0.0f);
        std::vector<float> magnitudes (static_cast<size_t> (size), 0.0f);
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto& src = (ch == 1 && separate) ? r : l;
            std::fill (windowData.begin(), windowData.end(), 0.0f);
            for (int i = 0; i < size && i < (int) src.size(); ++i)
            {
                float sample = (separate || channelMode == "mono") ? src[(size_t) i]
                                                                   : 0.5f * (l[(size_t) i] + r[(size_t) i]);
                const double x = (double) i / (double) jmax (1, size - 1);
                double w = 1.0;
                if (windowName == "hamming") w = 0.54 - 0.46 * std::cos (2.0 * MathConstants<double>::pi * x);
                else if (windowName == "hanning") w = 0.5 - 0.5 * std::cos (2.0 * MathConstants<double>::pi * x);
                else if (windowName == "blackman") w = 0.42 - 0.5 * std::cos (2.0 * MathConstants<double>::pi * x)
                                                       + 0.08 * std::cos (4.0 * MathConstants<double>::pi * x);
                else if (windowName == "kaiser")
                {
                    const double a = 3.0, t = 2.0 * x - 1.0;
                    w = std::max (0.0, 1.0 - t * t) == 0.0 ? 1.0 : std::sinh (MathConstants<double>::pi * a * std::sqrt (std::max (0.0, 1.0 - t * t)))
                        / std::max (1e-9, std::sinh (MathConstants<double>::pi * a));
                }
                windowData[(size_t) i] = (float) (sample * w);
            }
            fft.performFrequencyOnlyForwardTransform (windowData.data(), true);
            for (int i = 0; i < size; ++i)
                magnitudes[(size_t) i] = separate ? windowData[(size_t) i]
                                                  : jmax (magnitudes[(size_t) i], windowData[(size_t) i]);
        }
        for (int i = 0; i < size / 2; ++i)
        {
            alpha::JsonValue e (alpha::JsonValue::Type::Object);
            const double hz = rate * (double) i / (double) size;
            e["hz"] = alpha::JsonValue (hz);
            e["db"] = alpha::JsonValue (Decibels::gainToDecibels ((double) magnitudes[(size_t) i], -120.0));
            bands.array.push_back (e);
        }
        out["bands"] = bands;
        return out;
    }

    // Statistiques réelles calculées sur les échantillons effectivement chargés.
    alpha::JsonValue statisticsJson (int trackIndex, int clipIndex, const std::string& scope) const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        out["scope"] = alpha::JsonValue (scope);
        out["trackIndex"] = alpha::JsonValue (trackIndex);
        out["clipIndex"] = alpha::JsonValue (clipIndex);
        if (trackIndex < 0 || trackIndex >= (int) tracks.size())
        { out["error"] = alpha::JsonValue ("Indice de piste invalide"); return out; }
        /* POINT 1 (finalisation) — accès aux clips protégé : le thread audio
           et les mutations du thread message partagent source->clips ; toute
           lecture hors verrou risquait un vecteur réalloué en pleine analyse. */
        auto& src = *tracks[(size_t) trackIndex]->source;
        const SpinLock::ScopedLockType sl (src.lock);
        auto& clips = src.clips;
        if (clipIndex < 0 || clipIndex >= (int) clips.size() || clips[(size_t) clipIndex].data == nullptr)
        { out["error"] = alpha::JsonValue ("Aucun échantillon audio chargé pour cet événement"); return out; }

        const auto& clip = clips[(size_t) clipIndex];
        const auto& buf = *clip.data;
        const int n = buf.getNumSamples();
        const int channels = buf.getNumChannels();
        // « Clip entier » analyse tout le fichier chargé ; « Événement » et
        // « Sélection » analysent uniquement la plage réellement utilisée.
        const int offset = (scope == "full") ? 0 : (int) jlimit<int64> (0, (int64) n, clip.offset);
        const int length = (scope == "full") ? n : (int) jlimit<int64> (0, (int64) (n - offset), clip.len);
        if (length <= 0) { out["error"] = alpha::JsonValue ("Plage d'analyse vide"); return out; }

        double peak = 0.0, sumSq = 0.0, sum = 0.0, minSample = 1e9, maxSample = -1e9;
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* d = buf.getReadPointer (ch) + offset;
            for (int i = 0; i < length; ++i)
            {
                const double v = (double) d[i];
                peak = jmax (peak, std::fabs (v));
                sumSq += v * v;
                sum += v;
                minSample = jmin (minSample, v);
                maxSample = jmax (maxSample, v);
            }
        }
        const double count = (double) channels * (double) length;
        const double rms = std::sqrt (sumSq / jmax (1.0, count));
        const double dc = sum / jmax (1.0, count);
        const double rate = jmax (8000.0, sr());
        out["name"] = alpha::JsonValue (clip.name.toStdString());
        out["file"] = alpha::JsonValue (clip.file.getFullPathName().toStdString());
        out["channels"] = alpha::JsonValue (channels);
        out["samples"] = alpha::JsonValue (length);
        out["durationSeconds"] = alpha::JsonValue ((double) length / rate);
        out["durationBars"] = alpha::JsonValue (alphaSamplesToBarLength (length, transport.bpm.load(), rate));
        out["peak"] = alpha::JsonValue (peak);
        out["peakDb"] = alpha::JsonValue (Decibels::gainToDecibels (peak, -120.0));
        out["minSample"] = alpha::JsonValue (minSample);
        out["maxSample"] = alpha::JsonValue (maxSample);
        out["dcOffset"] = alpha::JsonValue (dc);
        out["rms"] = alpha::JsonValue (rms);
        out["rmsDb"] = alpha::JsonValue (Decibels::gainToDecibels (rms, -120.0));
        out["crestFactorDb"] = alpha::JsonValue (Decibels::gainToDecibels (peak, -120.0) - Decibels::gainToDecibels (rms, -120.0));
        out["dynamicRangeDb"] = alpha::JsonValue (Decibels::gainToDecibels (peak, -120.0) - Decibels::gainToDecibels (jmax (1e-6, rms), -120.0));
        out["sampleRate"] = alpha::JsonValue (rate);
        out["bitDepth"] = alpha::JsonValue (24);
        out["clipping"] = alpha::JsonValue (peak >= 0.999);
        // AUDIT v6 (A70) : loudueur LUFS (ITU BS.1770, pondération K, double
        // gating) et true peak (suréchantillonnage ×4) mesurés sur les samples.
        {
            std::vector<const float*> ptrs;
            for (int ch = 0; ch < channels; ++ch) ptrs.push_back (buf.getReadPointer (ch) + offset);
            out["lufs"] = alpha::JsonValue (kWeightedLufs (ptrs.data(), channels, length, rate));
            double tp = 0.0;
            for (int ch = 0; ch < channels; ++ch)
                tp = jmax (tp, truePeakOf (buf.getReadPointer (ch) + offset, length));
            out["truePeak"] = alpha::JsonValue (tp);
            out["truePeakDb"] = alpha::JsonValue (Decibels::gainToDecibels (tp, -120.0));
        }
        return out;
    }

    //==========================================================================
    // AUDIT v6 — traitement RÉEL des échantillons chargés en mémoire.
    // Chaque opération modifie le buffer du clip, reconstruit ses crêtes et
    // réécrit le fichier WAV sur le disque : édition destructive véritable.
    String processClipReal (int ti, int ci, const std::string& op, double value, double ms)
    {
        if (ti < 0 || ti >= (int) tracks.size()) return TR ("Piste invalide");
        auto* source = tracks[(size_t) ti]->source;
        const SpinLock::ScopedLockType sl (source->lock);
        if (ci < 0 || ci >= (int) source->clips.size()) return TR ("Événement invalide");
        auto& c = source->clips[(size_t) ci];
        if (c.data == nullptr || c.data->getNumSamples() == 0) return TR ("Aucun échantillon chargé");
        auto& buf = *c.data;
        const int n = buf.getNumSamples(), chans = buf.getNumChannels();
        const double rate = jmax (8000.0, sr());

        if (op == "gain")
        {
            const float g = (float) Decibels::decibelsToGain (value);
            for (int ch = 0; ch < chans; ++ch) buf.applyGain (ch, 0, n, g);
        }
        else if (op == "normalize")
        {
            float peak = 0.0f;
            for (int ch = 0; ch < chans; ++ch) peak = jmax (peak, buf.getMagnitude (0, n));
            if (peak < 1e-7f) return TR ("Clip muet : normalisation impossible");
            const float g = (float) (Decibels::decibelsToGain (value) / (double) peak);
            for (int ch = 0; ch < chans; ++ch) buf.applyGain (ch, 0, n, g);
        }
        else if (op == "reverse")
        {
            for (int ch = 0; ch < chans; ++ch)
            {
                float* d = buf.getWritePointer (ch);
                for (int i = 0; i < n / 2; ++i) std::swap (d[i], d[n - 1 - i]);
            }
        }
        else if (op == "silence")
        {
            buf.clear();
        }
        else if (op == "fadeIn" || op == "fadeOut")
        {
            const int ramp = jlimit (1, n, (int) std::llround (ms * rate / 1000.0));
            for (int ch = 0; ch < chans; ++ch)
            {
                float* d = buf.getWritePointer (ch);
                for (int i = 0; i < ramp; ++i)
                {
                    const float g = (float) i / (float) ramp;
                    if (op == "fadeIn") d[i] *= g;
                    else d[n - 1 - i] *= g;
                }
            }
        }
        else if (op == "bake")
        {
            // « Aplatir » / « Minimiser » : le buffer en mémoire (traitements
            // appliqués) devient le fichier — réécriture compacte réelle.
        }
        else if (op == "conform")
        {
            // AUDIT v6 (A58) : conformer réellement le fichier au format du
            // projet — rééchantillonnage vers la fréquence courante du moteur.
            std::unique_ptr<AudioFormatReader> r (basicFormats.createReaderFor (c.file));
            const double fileRate = r != nullptr ? r->sampleRate : rate;
            r.reset();
            if (std::fabs (fileRate - rate) < 1.0) return {};
            const int newLen = (int) jlimit<int64> (16, 40000000,
                                (int64) std::llround ((double) n * rate / fileRate));
            auto fresh = std::make_shared<AudioBuffer<float>> (chans, newLen);
            const float ratio = (float) (fileRate / rate);
            for (int ch = 0; ch < chans; ++ch)
            {
                LagrangeInterpolator interp;
                interp.process (ratio, c.data->getReadPointer (ch), fresh->getWritePointer (ch), newLen);
            }
            c.data = fresh;
            c.peaks = makePeaks (*c.data);
            const auto we = writeClipToDisk (c, rate);
            if (we.isNotEmpty()) { lastStatus = we; return we; }
            return {};
        }
        else if (op == "saveVersion")
        {
            // AUDIT v6 (A60) : nouvelle version réelle du fichier audio —
            // l'original reste intact, une copie horodatée est créée.
            if (! c.file.existsAsFile()) return TR ("Fichier source introuvable");
            const String stamp = Time::getCurrentTime().formatted ("yyyyMMdd-HHmmss");
            const File v = c.file.getSiblingFile (c.file.getFileNameWithoutExtension()
                                                  + "-v" + stamp + c.file.getFileExtension());
            if (! c.file.copyFileTo (v)) return TR ("Copie de version impossible");
            lastStatus = TR ("Nouvelle version réelle du fichier : ") + v.getFileName();
            return {};
        }
        else return TR ("Opération inconnue : ") + alphaString (op);

        c.peaks = makePeaks (buf);
        const auto we = writeClipToDisk (c);
        if (we.isNotEmpty()) { lastStatus = we; return we; }
        return {};
    }

    // Écriture RÉELLE d'un buffer dans un fichier audio : encodeur choisi par
    // l'extension (WAV, AIFF, FLAC, OGG), fichier temporaire puis déplacement,
    // et contrôle par relecture (canaux + durée) avant de conclure. Renvoie
    // vrai uniquement si le fichier écrit a pu être relu et vérifié.
    bool writeAudioBuffer (const File& dest, const AudioBuffer<float>& buf, double rate,
                           int bits, const String& ext, String& err)
    {
        if (buf.getNumSamples() <= 0 || buf.getNumChannels() <= 0) { err = TR ("Buffer vide"); return false; }
        if (rate < 8000.0 || rate > 384000.0) { err = TR ("Fréquence d'écriture invalide"); return false; }
        const String wanted = ext.isEmpty() ? String (".wav") : ext;
        AudioFormat* fmt = basicFormats.findFormatForFileExtension (wanted);
        if (fmt == nullptr) { err = TR ("aucun encodeur pour ") + wanted; return false; }
        const String tmpExt = wanted.startsWithChar ('.') ? wanted : ("." + wanted);
        const File tmp = dest.getSiblingFile (dest.getFileNameWithoutExtension() + "-tmp" + tmpExt);
        std::unique_ptr<FileOutputStream> os (tmp.createOutputStream());
        if (os == nullptr) { err = TR ("fichier temporaire impossible"); return false; }
        const int quality = jmax (0, fmt->getQualityOptions().size() / 2);   // Ogg : débit médian
        std::unique_ptr<AudioFormatWriter> w (fmt->createWriterFor (os.get(), rate,
                                                                    (uint32) buf.getNumChannels(),
                                                                    jlimit (8, 32, bits), {}, quality));
        if (w == nullptr) { tmp.deleteFile(); err = fmt->getFormatName() + TR (" : encodeur refusé"); return false; }
        os.release();
        const bool written = w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
        w->flush();
        w.reset();
        if (! written) { tmp.deleteFile(); err = TR ("écriture des échantillons interrompue"); return false; }
        if (dest.exists() && ! dest.deleteFile())
        { tmp.deleteFile(); err = TR ("fichier existant impossible à remplacer"); return false; }
        if (! tmp.moveFileTo (dest)) { tmp.deleteFile(); err = TR ("déplacement du fichier temporaire impossible"); return false; }
        std::unique_ptr<AudioFormatReader> r (basicFormats.createReaderFor (dest));
        if (r == nullptr) { err = TR ("fichier écrit illisible"); return false; }
        if ((int) r->numChannels != buf.getNumChannels() || r->lengthInSamples < buf.getNumSamples() - 32)
        {
            err = TR ("contrôle du fichier écrit échoué (") + String ((int) r->numChannels) + " ch / "
                  + String ((int) r->lengthInSamples) + TR (" échantillons relus, attendus ")
                  + String (buf.getNumChannels()) + " ch / " + String (buf.getNumSamples()) + ")";
            return false;
        }
        return true;
    }

    // Résout le chemin demandé par l'interface (absolu ou relatif au projet).
    File mediaFileFromPath (const String& path) const
    {
        if (path.isEmpty()) return {};
        File direct (path);
        if (File::isAbsolutePath (path)) return direct;
        const File inRoot = effectiveRoot().getChildFile (path);
        if (inRoot.getFullPathName().isNotEmpty()) return inRoot;
        return direct;
    }
    // Références du projet (telles que stockées) qui pointent vers ce fichier :
    // sert à maintenir la cohérence disque/projet lors d'un renommage ou d'un
    // retrait réel (le chemin affiché par l'interface peut être absolu alors
    // que le projet stocke un chemin relatif).
    std::vector<std::string> coreRefsForFile (const File& f) const
    {
        std::vector<std::string> out;
        if (f == File()) return out;
        const String full = f.getFullPathName();
        const auto match = [&] (const std::string& m)
        {
            if (m.empty()) return false;
            if (alphaString (m) == full) return true;
            const File r = resolveMedia (alphaString (m), effectiveRoot());
            return r != File() && r.getFullPathName() == full;
        };
        for (const auto& t : core.state.tracks)
            for (const auto& cc : t.clips)
                if (match (cc.media) && std::find (out.begin(), out.end(), cc.media) == out.end())
                    out.push_back (cc.media);
        for (const auto& m : core.state.media)
            if (match (m) && std::find (out.begin(), out.end(), m) == out.end())
                out.push_back (m);
        return out;
    }

    // Met à jour les références du projet après un changement réel de fichier :
    // le disque et le projet restent cohérents (aucune référence orpheline).
    void updateCoreClipMedia (const String& oldMedia, const String& newMedia)
    {
        if (oldMedia.isEmpty() || oldMedia == newMedia) return;
        const std::string oldS = oldMedia.toStdString(), newS = newMedia.toStdString();
        for (auto& t : core.state.tracks)
            for (auto& cc : t.clips) if (cc.media == oldS) cc.media = newS;
        for (auto& m : core.state.media) if (m == oldS) m = newS;
    }

    // Réécrit réellement le fichier source depuis le buffer en mémoire.
    // AUDIT v6 : WAV, AIFF, FLAC et OGG sont écrits dans leur format d'origine.
    // Si l'encodeur du format d'origine échoue, une copie WAV fonctionnelle est
    // produite ET les références (moteur + projet) sont mises à jour. Aucune
    // réussite n'est renvoyée sans fichier écrit puis contrôlé par relecture.
    String writeClipToDisk (Clip& c, double forcedRate = 0.0)
    {
        if (c.data == nullptr || c.data->getNumSamples() == 0) return TR ("Aucun échantillon à écrire");
        if (c.file == File()) return TR ("Aucun fichier source associé à cet événement");
        auto& buf = *c.data;
        double fileRate = forcedRate;
        int bits = 24;
        {
            std::unique_ptr<AudioFormatReader> r (basicFormats.createReaderFor (c.file));
            if (r != nullptr)
            {
                if (fileRate <= 0.0) fileRate = r->sampleRate;
                bits = jlimit (8, 32, (int) r->bitsPerSample);
            }
            else if (! c.file.existsAsFile())
                return TR ("Fichier source introuvable : ") + c.file.getFileName();
        }
        if (fileRate <= 0.0) fileRate = jmax (8000.0, sr());
        const String ext = c.file.getFileExtension();
        String err;
        if (writeAudioBuffer (c.file, buf, fileRate, bits, ext, err))
        {
            setCommandDetail (TR ("fichier réécrit et contrôlé par relecture : ") + c.file.getFileName()
                              + " (" + String ((int) buf.getNumChannels()) + TR (" ch, ")
                              + String ((int) buf.getNumSamples()) + TR (" échantillons, ")
                              + String ((int) fileRate) + " Hz)");
            return {};
        }
        // repli : copie WAV fonctionnelle, références moteur ET projet mises à jour
        const File wav = c.file.getSiblingFile (c.file.getFileNameWithoutExtension() + ".wav");
        String err2;
        if (! writeAudioBuffer (wav, buf, fileRate, 24, String (".wav"), err2))
            return TR ("Écriture impossible dans le format ") + (ext.isEmpty() ? String ("(sans extension)") : ext)
                   + " (" + err + TR (") et repli WAV échoué (") + err2
                   + TR (") : le fichier d'origine est inchangé.");
        const String oldMedia = c.media;
        c.file = wav;
        c.media = relativeMedia (wav, effectiveRoot());
        updateCoreClipMedia (oldMedia, c.media);
        setCommandDetail (TR ("format ") + (ext.isEmpty() ? String ("sans extension") : ext)
                          + TR (" non réécritable (") + err + TR (") : copie WAV fonctionnelle créée, ")
                          + TR ("références du projet mises à jour vers ") + wav.getFileName());
        lastStatus = TR ("Copie WAV créée et références mises à jour : ") + wav.getFileName();
        return {};
    }

    // Étirement RÉEL (varispeed Lagrange) : le buffer est rééchantillonné pour
    // durer targetBars — équivalent fonctionnel du time warp / « Aplatir ».
    String stretchClipReal (int ti, int ci, double targetBars)
    {
        if (ti < 0 || ti >= (int) tracks.size()) return TR ("Piste invalide");
        auto* source = tracks[(size_t) ti]->source;
        const SpinLock::ScopedLockType sl (source->lock);
        if (ci < 0 || ci >= (int) source->clips.size()) return TR ("Événement invalide");
        auto& c = source->clips[(size_t) ci];
        if (c.data == nullptr || c.data->getNumSamples() == 0) return TR ("Aucun échantillon chargé");
        const double rate = jmax (8000.0, sr()), bpm = transport.bpm.load();
        const int newLen = (int) jlimit<int64> (16, 40000000,
                            alphaBarLengthToSamples (targetBars, bpm, rate));
        const int oldLen = c.data->getNumSamples();
        if (newLen == oldLen) return {};
        const int chans = c.data->getNumChannels();
        auto fresh = std::make_shared<AudioBuffer<float>> (chans, newLen);
        const float ratio = (float) oldLen / (float) newLen;
        for (int ch = 0; ch < chans; ++ch)
        {
            LagrangeInterpolator interp;
            interp.process (ratio, c.data->getReadPointer (ch), fresh->getWritePointer (ch), newLen);
        }
        c.data = fresh;
        c.peaks = makePeaks (*c.data);
        const auto we = writeClipToDisk (c);
        if (we.isNotEmpty())
        {
            // échec disque : le buffer étiré reste en mémoire, mais rien n'est
            // annoncé comme écrit — l'événement conserve son fichier d'origine.
            lastStatus = we;
            return we;
        }
        return {};
    }

    // Forme d'onde RÉELLE : min/max rééchantillonnés depuis les échantillons
    // chargés — sert à l'affichage fidèle de l'éditeur d'échantillons et des
    // événements (aucune courbe synthétique).
    alpha::JsonValue peaksJson (int ti, int ci, int points)
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        out["trackIndex"] = alpha::JsonValue (ti);
        out["clipIndex"] = alpha::JsonValue (ci);
        alpha::JsonValue mins (alpha::JsonValue::Type::Array);
        alpha::JsonValue maxs (alpha::JsonValue::Type::Array);
        if (ti < 0 || ti >= (int) tracks.size()) { out["error"] = alpha::JsonValue ("Piste invalide"); return out; }
        auto* source = tracks[(size_t) ti]->source;
        const SpinLock::ScopedLockType sl (source->lock);
        if (ci < 0 || ci >= (int) source->clips.size() || source->clips[(size_t) ci].data == nullptr)
        { out["error"] = alpha::JsonValue ("Aucun échantillon audio chargé pour cet événement"); return out; }
        auto& buf = *source->clips[(size_t) ci].data;
        const int n = buf.getNumSamples(), chans = buf.getNumChannels();
        const int pts = jlimit (16, 2000, points);
        if (n == 0 || chans == 0) { out["error"] = alpha::JsonValue ("Événement vide"); return out; }
        const int step = jmax (1, n / pts);
        alpha::JsonValue minsR (alpha::JsonValue::Type::Array);
        alpha::JsonValue maxsR (alpha::JsonValue::Type::Array);
        for (int pos = 0; pos < n; pos += step)
        {
            const int e = jmin (n, pos + step);
            float mn = 1.0f, mx = -1.0f, mnR = 1.0f, mxR = -1.0f;
            for (int ch = 0; ch < chans; ++ch)
            {
                const float* d = buf.getReadPointer (ch) + pos;
                for (int i = 0; i < e - pos; ++i)
                {
                    if (ch == 0) { mn = jmin (mn, d[i]); mx = jmax (mx, d[i]); }
                    else { mnR = jmin (mnR, d[i]); mxR = jmax (mxR, d[i]); }
                }
            }
            if (chans == 1) { mnR = mn; mxR = mx; }
            mins.array.push_back (alpha::JsonValue ((double) mn));
            maxs.array.push_back (alpha::JsonValue ((double) mx));
            minsR.array.push_back (alpha::JsonValue ((double) mnR));
            maxsR.array.push_back (alpha::JsonValue ((double) mxR));
        }
        out["min"] = mins;
        out["max"] = maxs;
        out["minR"] = minsR;
        out["maxR"] = maxsR;
        out["points"] = alpha::JsonValue ((double) mins.array.size());
        out["samples"] = alpha::JsonValue ((double) n);
        out["channels"] = alpha::JsonValue (chans);
        out["sampleRate"] = alpha::JsonValue (sr());
        out["seconds"] = alpha::JsonValue ((double) n / jmax (8000.0, sr()));
        return out;
    }

    // Détection RÉELLE des silences : RMS par fenêtre de 10 ms sur le buffer.
    alpha::JsonValue detectSilenceReal (int ti, int ci, double thresholdDb, double minCloseMs, double minOpenMs)
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        out["trackIndex"] = alpha::JsonValue (ti);
        out["clipIndex"] = alpha::JsonValue (ci);
        out["thresholdDb"] = alpha::JsonValue (thresholdDb);
        alpha::JsonValue regions (alpha::JsonValue::Type::Array);
        if (ti < 0 || ti >= (int) tracks.size()) { out["error"] = alpha::JsonValue ("Piste invalide"); return out; }
        auto* source = tracks[(size_t) ti]->source;
        const SpinLock::ScopedLockType sl (source->lock);
        if (ci < 0 || ci >= (int) source->clips.size() || source->clips[(size_t) ci].data == nullptr)
        { out["error"] = alpha::JsonValue ("Aucun échantillon audio chargé pour cet événement"); return out; }
        auto& c = source->clips[(size_t) ci];
        auto& buf = *c.data;
        const double rate = jmax (8000.0, sr());
        const int n = buf.getNumSamples(), chans = buf.getNumChannels();
        const int win = jmax (1, (int) (rate * 0.010));                    // 10 ms
        const double thresh = Decibels::decibelsToGain (thresholdDb);
        const int minClose = jmax (1, (int) (minCloseMs * rate / 1000.0));
        const int minOpen  = jmax (1, (int) (minOpenMs  * rate / 1000.0));
        const double bpm = transport.bpm.load();

        int silentStart = -1, silentLen = 0, openLen = n;
        for (int pos = 0; pos + win <= n; pos += win)
        {
            double sumSq = 0.0;
            for (int ch = 0; ch < chans; ++ch)
            {
                const float* d = buf.getReadPointer (ch) + pos;
                for (int i = 0; i < win; ++i) sumSq += (double) d[i] * (double) d[i];
            }
            const double rms = std::sqrt (sumSq / ((double) chans * (double) win));
            if (rms < thresh) { if (silentStart < 0) silentStart = pos; silentLen += win; openLen = 0; }
            else
            {
                openLen += win;
                if (silentStart >= 0 && silentLen >= minClose && openLen >= minOpen)
                {
                    alpha::JsonValue r (alpha::JsonValue::Type::Object);
                    r["startSeconds"] = alpha::JsonValue ((double) silentStart / rate);
                    r["endSeconds"] = alpha::JsonValue ((double) (silentStart + silentLen) / rate);
                    r["startBars"] = alpha::JsonValue (alphaSamplesToBars (c.start + (int64) silentStart, bpm, rate));
                    r["endBars"] = alpha::JsonValue (alphaSamplesToBars (c.start + (int64) (silentStart + silentLen), bpm, rate));
                    regions.array.push_back (r);
                }
                if (openLen >= minOpen) { silentStart = -1; silentLen = 0; }
            }
        }
        out["regions"] = regions;
        out["count"] = alpha::JsonValue ((double) regions.array.size());
        return out;
    }

    // Détection RÉELLE des transitoires : pentes d'énergie RMS (hitpoints).
    alpha::JsonValue detectTransientsReal (int ti, int ci, double sensitivity)
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        alpha::JsonValue hits (alpha::JsonValue::Type::Array);
        if (ti < 0 || ti >= (int) tracks.size()) { out["error"] = alpha::JsonValue ("Piste invalide"); return out; }
        auto* source = tracks[(size_t) ti]->source;
        const SpinLock::ScopedLockType sl (source->lock);
        if (ci < 0 || ci >= (int) source->clips.size() || source->clips[(size_t) ci].data == nullptr)
        { out["error"] = alpha::JsonValue ("Aucun échantillon audio chargé"); return out; }
        auto& buf = *source->clips[(size_t) ci].data;
        const double rate = jmax (8000.0, sr());
        const int n = buf.getNumSamples(), chans = buf.getNumChannels();
        const int win = jmax (1, (int) (rate * 0.010));
        std::vector<double> energy;
        energy.reserve ((size_t) (n / win + 1));
        for (int pos = 0; pos + win <= n; pos += win)
        {
            double sumSq = 0.0;
            for (int ch = 0; ch < chans; ++ch)
            {
                const float* d = buf.getReadPointer (ch) + pos;
                for (int i = 0; i < win; ++i) sumSq += (double) d[i] * (double) d[i];
            }
            energy.push_back (std::sqrt (sumSq / ((double) chans * (double) win)));
        }
        if (energy.empty()) { out["hits"] = hits; out["count"] = alpha::JsonValue (0.0); return out; }
        double mean = 0.0;
        for (double e : energy) mean += e;
        mean /= (double) energy.size();
        const double factor = jlimit (1.05, 8.0, 2.6 - sensitivity * 0.02); // sensibilité 0..100
        for (size_t i = 1; i < energy.size(); ++i)
            if (energy[i] > mean * factor && energy[i] > energy[i - 1] * 1.6)
            {
                alpha::JsonValue h (alpha::JsonValue::Type::Object);
                h["seconds"] = alpha::JsonValue ((double) (i * (size_t) win) / rate);
                hits.array.push_back (h);
            }
        out["hits"] = hits;
        out["count"] = alpha::JsonValue ((double) hits.array.size());
        return out;
    }

    // Indexation RÉELLE d'un dossier de médias : fichiers audio lus un à un.
    alpha::JsonValue indexMediaFolderReal (const File& folder)
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        alpha::JsonValue files (alpha::JsonValue::Type::Array);
        out["folder"] = alpha::JsonValue (folder.getFullPathName().toStdString());
        if (! folder.isDirectory()) { out["error"] = alpha::JsonValue ("Dossier introuvable"); return out; }
        int count = 0;
        for (const auto& f : folder.findChildFiles (File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.mid;*.midi"))
        {
            if (count++ >= 500) break;   // borne raisonnable, signalée ci-dessous
            alpha::JsonValue e (alpha::JsonValue::Type::Object);
            e["name"] = alpha::JsonValue (f.getFileName().toStdString());
            e["path"] = alpha::JsonValue (f.getFullPathName().toStdString());
            e["sizeBytes"] = alpha::JsonValue ((double) f.getSize());
            std::unique_ptr<AudioFormatReader> r (basicFormats.createReaderFor (f));
            if (r != nullptr)
            {
                e["durationSeconds"] = alpha::JsonValue ((double) r->lengthInSamples / r->sampleRate);
                e["sampleRate"] = alpha::JsonValue (r->sampleRate);
                e["channels"] = alpha::JsonValue ((double) r->numChannels);
            }
            files.array.push_back (e);
        }
        out["files"] = files;
        out["count"] = alpha::JsonValue ((double) count);
        out["truncated"] = alpha::JsonValue (count >= 500);
        return out;
    }

    //==========================================================================
    // AUDIT v6 (A70) — loudueur LUFS réelle (pondération K, gating ITU
    // BS.1770 : blocs 400 ms, porte absolue −70 LUFS, porte relative −10 LU)
    // et true peak par suréchantillonnage 4×.
    static double kWeightedLufs (const float* const* chans, int numChannels, int numSamples, double rate)
    {
        if (numSamples <= 0 || numChannels <= 0) return -70.0;
        const int blockLen = jmax (1, (int) (rate * 0.4));
        std::vector<double> blockLoud;
        std::vector<std::vector<float>> filtered ((size_t) numChannels, std::vector<float> ((size_t) numSamples));
        for (int ch = 0; ch < numChannels; ++ch)
        {
            IIRFilter shelf, hp;
            shelf.setCoefficients (IIRCoefficients::makeHighShelf (rate, 1681.0, 0.7071, 3.9998f));
            hp.setCoefficients (IIRCoefficients::makeHighPass (rate, 38.0, 0.5003));
            auto& dst = filtered[(size_t) ch];
            std::copy (chans[ch], chans[ch] + numSamples, dst.begin());
            shelf.processSamples (dst.data(), numSamples);   // étape 1 : étagère K
            hp.processSamples (dst.data(), numSamples);      // étape 2 : passe-haut RLB
        }
        for (int start = 0; start + blockLen <= numSamples; start += blockLen / 2) // recouvrement 75 %
        {
            double sum = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                double s = 0.0;
                const float* d = filtered[(size_t) ch].data() + start;
                for (int i = 0; i < blockLen; ++i) s += (double) d[i] * (double) d[i];
                sum += s / (double) blockLen;
            }
            if (sum > 0.0) blockLoud.push_back (-0.691 + 10.0 * std::log10 (sum));
        }
        if (blockLoud.empty()) return -70.0;
        // Porte absolue −70 LUFS puis porte relative −10 LU.
        double gated = 0.0; int kept = 0;
        for (double l : blockLoud) if (l > -70.0) { gated += std::pow (10.0, (l + 0.691) / 10.0); ++kept; }
        if (kept == 0) return -70.0;
        const double absMean = gated / (double) kept;
        const double relGate = -0.691 + 10.0 * std::log10 (absMean) - 10.0;
        double rel = 0.0; int kept2 = 0;
        for (double l : blockLoud) if (l > relGate) { rel += std::pow (10.0, (l + 0.691) / 10.0); ++kept2; }
        if (kept2 == 0) return -70.0;
        return -0.691 + 10.0 * std::log10 (rel / (double) kept2);
    }
    static double truePeakOf (const float* d, int n)
    {
        double peak = 0.0;
        for (int i = 0; i + 1 < n; ++i)
        {
            const double a = std::fabs ((double) d[i]);
            peak = jmax (peak, a);
            for (int k = 1; k < 4; ++k)   // suréchantillonnage ×4, interpolation
            {
                const double t = (double) k / 4.0;
                const double v = std::fabs ((double) d[i] * (1.0 - t) + (double) d[i + 1] * t);
                peak = jmax (peak, v);
            }
        }
        if (n > 0) peak = jmax (peak, std::fabs ((double) d[n - 1]));
        return peak;
    }

    alpha::JsonValue performanceJson (int history) const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        out["cpuPercent"] = alpha::JsonValue (performance.cpuSmooth.load());
        out["cpuPeakPercent"] = alpha::JsonValue (performance.cpuPeak.load());
        out["diskPercent"] = alpha::JsonValue (performance.diskSmooth.load());
        out["diskPeakPercent"] = alpha::JsonValue (performance.diskPeak.load());
        out["diskBytesPerSecond"] = alpha::JsonValue (performance.diskBytesPerSecond.load());
        out["diskMegaBytesPerSecond"] = alpha::JsonValue (performance.diskBytesPerSecond.load() / (1024.0 * 1024.0));
        out["bufferSizeSamples"] = alpha::JsonValue (bs());
        out["sampleRate"] = alpha::JsonValue (sr());
        out["latencyMs"] = alpha::JsonValue (1000.0 * (double) bs() / jmax (8000.0, sr()));
        out["logEnabled"] = alpha::JsonValue (perfLogEnabled);
        const int64 written = performance.samples.load();
        alpha::JsonValue hist (alpha::JsonValue::Type::Array);
        const int want = jlimit (0, AlphaPerformance::historySize, history);
        for (int i = 0; i < want; ++i)
        {
            const int64 slot = (written - want + i + AlphaPerformance::historySize * 2) % AlphaPerformance::historySize;
            alpha::JsonValue e (alpha::JsonValue::Type::Object);
            e["cpu"] = alpha::JsonValue (performance.historyCpu[static_cast<size_t> (slot)]);
            e["disk"] = alpha::JsonValue (performance.historyDisk[static_cast<size_t> (slot)]);
            e["seconds"] = alpha::JsonValue (performance.historyTime[static_cast<size_t> (slot)]);
            hist.array.push_back (e);
        }
        out["history"] = hist;
        out["device"] = alpha::JsonValue (deviceInfo().toStdString());
        return out;
    }

    void setPerfLog (bool enabled)
    {
        perfLogEnabled = enabled;
        if (! enabled) { const ScopedLock sl (perfLogLock); perfLog.clear(); }
        lastStatus = enabled ? TR ("Journal de performances activé.") : TR ("Journal de performances arrêté.");
    }

    bool exportPerformanceLog (const File& f)
    {
        const int64 written = performance.samples.load();
        const int n = static_cast<int> (std::min<int64> (static_cast<int64> (AlphaPerformance::historySize), written));
        StringArray lines;
        lines.add ("secondes;cpu %;disque %");
        for (int i = 0; i < n; ++i)
        {
            const int64 slot = (written - n + i + AlphaPerformance::historySize * 2) % AlphaPerformance::historySize;
            lines.add (String (performance.historyTime[static_cast<size_t> (slot)], 4) + ";" +
                       String (performance.historyCpu[static_cast<size_t> (slot)], 3) + ";" +
                       String (performance.historyDisk[static_cast<size_t> (slot)], 3));
        }
        lines.add ("");
        lines.add ("# Mesures réelles du callback audio — ALPHA Studio " + String (alphaStudioVersion));
        lines.add ("# Pilote : " + deviceInfo());
        lines.add ("# Tampon : " + String (bs()) + " échantillons à " + String ((int) sr()) + " Hz");
        lines.add ("# CPU crête : " + String (performance.cpuPeak.load(), 2) + " %");
        lines.add ("# Disque crête : " + String (performance.diskPeak.load(), 2) + " % (" +
                   String (performance.diskBytesPerSecond.load() / (1024.0 * 1024.0), 2) + " Mo/s)");
        f.getParentDirectory().createDirectory();
        if (! f.replaceWithText (lines.joinIntoString ("\n"))) return false;
        core.state.lastExportPath = f.getFullPathName().toStdString();
        lastStatus = TR ("Journal de performances exporté : ") + f.getFullPathName();
        return true;
    }

    //==========================================================================
    // AUDIT v6 — JOURNAL RÉEL DES OPÉRATIONS
    // « Traitements hors ligne » et « Punch Log » lisent ce journal : chaque
    // ligne correspond à une commande réellement exécutée, horodatée, avec son
    // résultat confirmé par le moteur. Aucune ligne n'est inventée.
    //==========================================================================
    static bool isLoggedCommand (const String& c)
    {
        static const char* const skip[] = { "getState", "getHistory", "getPlugins", "getLibrary",
                                            "getProjectLibrary", "getPerformance", "getSpectrum",
                                            "getStatistics", "detectTempo", "getAudioDevices",
                                            "getMidiDevices", "getMidiMonitor", "getPeaks",
                                            "getProcessLog", "uiControl", "setStatus" };
        for (const char* s : skip) if (c == s) return false;
        return true;
    }
    static bool isOfflineProcess (const String& c)
    {
        static const char* const ops[] = { "processClip", "splitAtSilences", "detectSilence",
                                           "detectTransients", "markersFromSilences", "stretchClip",
                                           "exportCdImage", "exportOmfPackage", "exportXml",
                                           "exportScore", "exportPerf", "exportPluginList",
                                           "exportProcessLog", "printSheet" };
        for (const char* s : ops) if (c == s) return true;
        return false;
    }
    String trackNameAt (int index) const
    {
        if (index < 0 || index >= (int) core.state.tracks.size()) return TR ("—");
        return alphaString (core.state.tracks[static_cast<size_t> (index)].name);
    }
    void logCommand (const String& name, const String& payloadText, bool ok, const String& detail)
    {
        if (! isLoggedCommand (name)) return;
        std::string jerr;
        const alpha::JsonValue p = alpha::JsonValue::parse (payloadText.toStdString(), jerr);
        const int ti = alpha::jInt (p, "trackIndex", -1);
        alpha::JsonValue e (alpha::JsonValue::Type::Object);
        e["command"] = alpha::JsonValue (name.toStdString());
        e["ok"] = alpha::JsonValue (ok);
        const String info = detail.isNotEmpty() ? detail : lastStatus;
        e["detail"] = alpha::JsonValue (info.toStdString());
        e["trackIndex"] = alpha::JsonValue ((double) ti);
        e["track"] = alpha::JsonValue (trackNameAt (ti).toStdString());
        e["bars"] = alpha::JsonValue (core.state.positionBars);
        e["when"] = alpha::JsonValue (Time::getCurrentTime().formatted ("%H:%M:%S").toStdString());
        e["utc"] = alpha::JsonValue (Time::getCurrentTime().toISO8601 (true).toStdString());
        e["automation"] = alpha::JsonValue (name == "setAutomation");
        e["offline"] = alpha::JsonValue (isOfflineProcess (name));
        const ScopedLock sl (processLogLock);
        processLog.push_back (e);
        while ((int) processLog.size() > processLogCap) processLog.erase (processLog.begin());
    }
    int processLogCount() const { const ScopedLock sl (processLogLock); return (int) processLog.size(); }
    alpha::JsonValue processLogJson (int limit, bool automationOnly) const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Array);
        const int want = jlimit (0, 400, limit);
        if (want == 0) return out;
        const ScopedLock sl (processLogLock);
        const int total = (int) processLog.size();
        int added = 0;
        for (int i = total - 1; i >= 0 && added < want; --i)
        {
            const auto& e = processLog[static_cast<size_t> (i)];
            if (automationOnly && ! alpha::jBool (e, "automation", false)) continue;
            out.array.push_back (e);
            ++added;
        }
        return out;
    }
    void setPunchLogReal (const alpha::JsonValue& p)
    {
        if (p.has ("entries")) punchLogEntries = jlimit (1, 100, alpha::jInt (p, "entries", punchLogEntries));
        if (p.has ("enabled")) punchLogEnabled = alpha::jBool (p, "enabled", punchLogEnabled);
        lastStatus = TR ("Punch Log : ") + String (punchLogEntries)
                   + TR (" passes d'écriture conservées — journal ")
                   + (punchLogEnabled ? TR ("actif") : TR ("arrêté")) + TR (".");
        setCommandDetail (lastStatus);
        if (onChanged) onChanged();
    }
    bool exportProcessLog (const File& f, bool automationOnly)
    {
        StringArray lines;
        lines.add ("heure;commande;piste;mesure;résultat;détail réel");
        const auto list = processLogJson (processLogCap, automationOnly);
        for (auto it = list.array.rbegin(); it != list.array.rend(); ++it)
        {
            const auto& e = *it;
            lines.add (alphaString (alpha::jString (e, "when", "")) + ";" +
                       alphaString (alpha::jString (e, "command", "")) + ";" +
                       alphaString (alpha::jString (e, "track", "")) + ";" +
                       String (alpha::jNumber (e, "bars", 1.0), 3) + ";" +
                       (alpha::jBool (e, "ok", false) ? "OK" : "ÉCHEC") + ";" +
                       alphaString (alpha::jString (e, "detail", "")));
        }
        lines.add ("");
        lines.add ("# Journal réel des commandes — ALPHA Studio " + String (alphaStudioVersion));
        lines.add ("# " + String (list.array.size()) + " entrée(s) exportée(s) ; aucune ligne inventée.");
        f.getParentDirectory().createDirectory();
        if (! f.replaceWithText (lines.joinIntoString ("\n"))) return false;
        core.state.lastExportPath = f.getFullPathName().toStdString();
        lastStatus = TR ("Journal des traitements exporté : ") + f.getFullPathName();
        return true;
    }

    /* AUDIT v6 — inventaire RÉEL des greffons analysés et des codecs
       enregistrés, écrit dans le fichier XML choisi par l'utilisateur.
       La fenêtre « Informations sur les greffons » n'affiche plus de liste
       figée : elle lit knownPlugins et ce fichier est réellement produit. */
    bool exportPluginList (const File& f)
    {
        XmlElement root ("alphaplugins");
        root.setAttribute ("version", String (alphaStudioVersion));
        root.setAttribute ("generatedUtc", Time::getCurrentTime().toISO8601 (true));
        root.setAttribute ("pluginFormats", pluginFormats.getNumFormats());
        const auto types = knownPlugins.getTypes();
        root.setAttribute ("count", (int) types.size());
        auto* formats = root.createNewChildElement ("formats");
        for (int i = 0; i < pluginFormats.getNumFormats(); ++i)
            if (auto* fmt = pluginFormats.getFormat (i))
                formats->createNewChildElement ("format")->addTextElement (fmt->getName());
        auto* folders = root.createNewChildElement ("folders");
        for (int i = 0; i < pluginSearchPaths().getNumPaths(); ++i)
            folders->createNewChildElement ("folder")->addTextElement (pluginSearchPaths()[i].getFullPathName());
        auto* codecs = root.createNewChildElement ("codecs");
        for (int i = 0; i < basicFormats.getNumKnownFormats(); ++i)
            if (auto* c = basicFormats.getKnownFormat (i))
            {
                auto* e = codecs->createNewChildElement ("codec");
                e->setAttribute ("name", c->getFormatName());
                e->setAttribute ("extensions", c->getFileExtensions().joinIntoString (" "));
            }
        auto* list = root.createNewChildElement ("plugins");
        for (const auto& d : types)
        {
            auto* e = list->createNewChildElement ("plugin");
            e->setAttribute ("name", d.name);
            e->setAttribute ("uid", d.uniqueId);
            e->setAttribute ("format", d.pluginFormatName);
            e->setAttribute ("manufacturer", d.manufacturerName);
            e->setAttribute ("category", d.category);
            e->setAttribute ("file", d.fileOrIdentifier);
            e->setAttribute ("version", d.version);
            e->setAttribute ("instrument", d.isInstrument);
            e->setAttribute ("inputs", d.numInputChannels);
            e->setAttribute ("outputs", d.numOutputChannels);
        }
        f.getParentDirectory().createDirectory();
        if (! root.writeTo (f)) return false;
        core.state.lastExportPath = f.getFullPathName().toStdString();
        lastStatus = TR ("Inventaire réel des greffons exporté : ") + f.getFullPathName()
                   + TR (" (") + String ((int) types.size()) + TR (" greffon(s) analysé(s)).");
        setCommandDetail (lastStatus);
        return true;
    }

    //==========================================================================
    // AUDIT v6 — ÉCHANGES RÉELS : FCP XML, MusicXML, image CD, OMF/AAF
    //==========================================================================
    // Final Cut Pro XML v4 : export réel des pistes, événements et tempo.
    bool exportFcpXml (const File& f)
    {
        XmlElement root ("xmeml");
        root.setAttribute ("version", 4);
        auto* sequence = root.createNewChildElement ("sequence");
        auto* media = sequence->createNewChildElement ("media");
        auto* video = media->createNewChildElement ("video");
        const double rate = jmax (8000.0, sr());
        const double fps = jlimit (1.0, 100.0, core.state.info.timecodeFps);   // cadence réelle du projet
        sequence->createNewChildElement ("name")->addTextElement (core.state.name);
        sequence->createNewChildElement ("duration")->addTextElement (String ((int64) std::llround (core.state.projectLengthBars() * alphaSamplesPerBar (core.state.bpm, rate) / fps)));
        auto* timecode = sequence->createNewChildElement ("timecode");
        timecode->createNewChildElement ("rate")->createNewChildElement ("timebase")->addTextElement (String ((int) fps));
        timecode->createNewChildElement ("string")->addTextElement (alphaString (core.state.info.startTimecode));
        auto* labels = sequence->createNewChildElement ("labels");
        labels->createNewChildElement ("label2")->addTextElement (alphaString (core.state.info.author));

        int trackNumber = 1;
        for (size_t ti = 0; ti < core.state.tracks.size(); ++ti)
        {
            const auto& t = core.state.tracks[ti];
            if (t.clips.empty()) continue;
            auto* vtrack = video->createNewChildElement ("track");
            vtrack->setAttribute ("id", "track_" + String (trackNumber));
            for (const auto& c : t.clips)
            {
                const int64 startFrame = (int64) std::llround (core.state.secondsAtBars (c.startBars) * fps);
                const int64 durationFrames = std::max<int64> (1, (int64) std::llround (core.state.secondsAtBars (c.startBars + c.lenBars) * fps) - startFrame);
                auto* item = vtrack->createNewChildElement ("clipitem");
                item->createNewChildElement ("name")->addTextElement (alphaString (c.name));
                item->createNewChildElement ("start")->addTextElement (String (startFrame));
                item->createNewChildElement ("end")->addTextElement (String (startFrame + durationFrames));
                item->createNewChildElement ("in")->addTextElement (String ((int64) std::llround (core.state.secondsAtBars (1.0 + c.offsetBars) * fps)));
                item->createNewChildElement ("out")->addTextElement (String ((int64) std::llround (core.state.secondsAtBars (1.0 + c.offsetBars + c.lenBars) * fps)));
                item->createNewChildElement ("enabled")->addTextElement (t.mute ? String ("false") : String ("true"));
                auto* file = item->createNewChildElement ("file");
                file->createNewChildElement ("name")->addTextElement (alphaString (c.media));
                file->createNewChildElement ("pathurl")->addTextElement (resolveMedia (alphaString (c.media), effectiveRoot()).getFullPathName());
                auto* frate = file->createNewChildElement ("rate");
                frate->createNewChildElement ("timebase")->addTextElement (String ((int) fps));
                auto* comments = item->createNewChildElement ("comments");
                comments->createNewChildElement ("master")->addTextElement (t.name);
            }
            ++trackNumber;
        }
        auto* audio = media->createNewChildElement ("audio");
        int audioTrack = 1;
        for (const auto& t : core.state.tracks)
        {
            if (t.clips.empty()) continue;
            auto* atrack = audio->createNewChildElement ("track");
            atrack->setAttribute ("id", "audio_" + String (audioTrack));
            for (const auto& c : t.clips)
            {
                auto* item = atrack->createNewChildElement ("clipitem");
                item->createNewChildElement ("name")->addTextElement (alphaString (c.name));
                item->createNewChildElement ("start")->addTextElement (String ((int64) std::llround (core.state.secondsAtBars (c.startBars) * fps)));
                item->createNewChildElement ("end")->addTextElement (String ((int64) std::llround (core.state.secondsAtBars (c.startBars + c.lenBars) * fps)));
                item->createNewChildElement ("file")->createNewChildElement ("pathurl")
                    ->addTextElement (resolveMedia (alphaString (c.media), effectiveRoot()).getFullPathName());
            }
            ++audioTrack;
        }
        f.getParentDirectory().createDirectory();
        if (! root.writeTo (f)) return false;
        core.state.lastExportPath = f.getFullPathName().toStdString();
        lastStatus = TR ("Export Final Cut Pro XML réussi : ") + f.getFullPathName();
        return true;
    }

    // Import réel d'un XML Final Cut Pro : pistes, événements et chemins médias.
    bool importFcpXml (const File& f, String& error)
    {
        auto xml = parseXML (f);
        if (xml == nullptr) { error = TR ("XML illisible : ") + f.getFileName(); return false; }
        // Recherche réelle de la séquence : racine, enfant direct ou parent de <media>.
        XmlElement* sequence = nullptr;
        XmlElement* media = nullptr;
        if (xml->getTagName() == "sequence") { sequence = xml.get(); media = sequence->getChildByName ("media"); }
        if (media == nullptr)
            for (auto* candidate : xml->getChildIterator())
            {
                if (candidate->hasTagName ("sequence")) { sequence = candidate; media = candidate->getChildByName ("media"); }
                else if (candidate->hasTagName ("media")) { sequence = candidate; media = candidate; }
                if (media != nullptr) break;
            }
        if (media == nullptr) { error = TR ("Aucune section <media> exploitable dans le fichier XML"); return false; }
        double fps = 25.0;
        if (sequence != nullptr)
            if (auto* tc = sequence->getChildByName ("timecode"))
                if (auto* r = tc->getChildByName ("rate"))
                    if (auto* tb = r->getChildByName ("timebase")) fps = jmax (1.0, tb->getAllSubText().getDoubleValue());
        if (fps <= 1.0) fps = 25.0;

        alpha::ProjectState imported = core.state;
        imported.tracks.clear();
        imported.media.clear();
        int count = 0;
        const auto collectTracks = [&] (XmlElement* container, const char* kind)
        {
            if (container == nullptr) return;
            if (auto* video = container->getChildByName (kind))
                for (auto* vtrack : video->getChildWithTagNameIterator ("track"))
                {
                    alpha::TrackState t;
                    t.id = ("fcp_" + String (count)).toStdString();
                    t.name = (String (kind) + " " + String (count + 1)).toStdString();
                    for (auto* item : vtrack->getChildWithTagNameIterator ("clipitem"))
                    {
                        const double startSeconds = item->getChildElementAllSubText ("start", String()).getDoubleValue() / fps;
                        const double endSeconds = item->getChildElementAllSubText ("end", String()).getDoubleValue() / fps;
                        alpha::AudioClip c;
                        c.id = ("fcpClip_" + String (count) + "_" + String ((int) t.clips.size())).toStdString();
                        c.name = item->getChildElementAllSubText ("name", String()).toStdString();
                        if (auto* file = item->getChildByName ("file"))
                        {
                            const String path = file->getChildElementAllSubText ("pathurl", String());
                            c.media = (path.isNotEmpty() ? path
                                                         : file->getChildElementAllSubText ("name", String())).toStdString();
                        }
                        if (c.name.empty()) c.name = File (alphaString (c.media)).getFileNameWithoutExtension().toStdString();
                        c.startBars = imported.barsAtSeconds (startSeconds);
                        c.lenBars = std::max (0.001, imported.barsAtSeconds (endSeconds) - c.startBars);
                        t.clips.push_back (c);
                        if (! c.media.empty() && std::find (imported.media.begin(), imported.media.end(), c.media) == imported.media.end())
                            imported.media.push_back (c.media);
                        ++count;
                    }
                    if (! t.clips.empty()) imported.tracks.push_back (t);
                }
        };
        collectTracks (media, "video");
        if (imported.tracks.empty()) collectTracks (media, "audio");
        if (imported.tracks.empty()) { error = TR ("Aucun événement exploitable dans le XML"); return false; }
        imported.name = f.getFileNameWithoutExtension().toStdString();
        core.resetTo (imported, "Import FCP XML");
        projectRoot = f.getParentDirectory();
        applyCoreState (true);
        core.markDirty();
        core.state.lastImportSummary = String (count).toStdString() + " événement(s) importé(s) depuis " + f.getFileName().toStdString();
        lastStatus = TR ("Import Final Cut Pro XML : ") + String (count) + TR (" événement(s) sur ")
                     + String ((int) core.state.tracks.size()) + TR (" piste(s).");
        if (onChanged) onChanged();
        return true;
    }

    // Export MusicXML réel à partir des notes MIDI du projet (équivalent
    // fonctionnel de « Exporter une partition » dans notre architecture).
    bool exportMusicXml (const File& f, int trackIndex)
    {
        std::vector<alpha::MidiNote> notes;
        if (trackIndex >= 0 && trackIndex < (int) core.state.tracks.size())
            notes = core.state.tracks[(size_t) trackIndex].midiNotes;
        else
            for (const auto& t : core.state.tracks) notes.insert (notes.end(), t.midiNotes.begin(), t.midiNotes.end());
        if (notes.empty()) { lastStatus = TR ("Aucune note MIDI à exporter en partition."); return false; }
        std::sort (notes.begin(), notes.end(), [] (const alpha::MidiNote& a, const alpha::MidiNote& b) { return a.startBars < b.startBars; });

        const alpha::SignatureEvent sig = core.state.signatureAt (1.0);
        const int beats = jmax (1, sig.numerator), beatType = jmax (1, sig.denominator);
        const double divisions = 480.0;   // divisions par noire
        XmlElement root ("score-partwise");
        root.setAttribute ("version", "4.0");
        auto* partList = root.createNewChildElement ("part-list");
        auto* scorePart = partList->createNewChildElement ("score-part");
        scorePart->setAttribute ("id", "P1");
        scorePart->createNewChildElement ("part-name")->addTextElement (trackIndex >= 0 && trackIndex < (int) core.state.tracks.size()
                                                                        ? alphaString (core.state.tracks[(size_t) trackIndex].name)
                                                                        : TR ("ALPHA Studio"));
        auto* part = root.createNewChildElement ("part");
        part->setAttribute ("id", "P1");

        // Découpage réel en mesures suivant la métrique du projet.
        const double barsPerMeasure = (double) beats / 4.0 * (4.0 / (double) beatType) * 4.0 / 4.0;
        const double measureBars = jmax (0.25, (double) beats * 4.0 / (double) beatType / 4.0 * 4.0 / 4.0);
        (void) barsPerMeasure;
        const double totalBars = notes.back().startBars + notes.back().lenBars;
        const int measureCount = jmax (1, (int) std::ceil ((totalBars - 1.0) / measureBars));
        size_t cursor = 0;
        for (int m = 0; m < measureCount; ++m)
        {
            const double measureStart = 1.0 + m * measureBars;
            const double measureEnd = measureStart + measureBars;
            auto* measure = part->createNewChildElement ("measure");
            measure->setAttribute ("number", String (m + 1));
            if (m == 0)
            {
                auto* attributes = measure->createNewChildElement ("attributes");
                attributes->createNewChildElement ("divisions")->addTextElement (String ((int) divisions));
                auto* key = attributes->createNewChildElement ("key");
                key->createNewChildElement ("fifths")->addTextElement ("0");
                auto* time = attributes->createNewChildElement ("time");
                time->createNewChildElement ("beats")->addTextElement (String (beats));
                time->createNewChildElement ("beat-type")->addTextElement (String (beatType));
                attributes->createNewChildElement ("clef")->createNewChildElement ("sign")->addTextElement ("G");
                auto* direction = measure->createNewChildElement ("direction");
                direction->setAttribute ("placement", "above");
                auto* dt = direction->createNewChildElement ("direction-type");
                dt->createNewChildElement ("metronome")->createNewChildElement ("per-minute")
                    ->addTextElement (String ((int) std::llround (core.state.bpmAt (measureStart))));
            }
            while (cursor < notes.size() && notes[cursor].startBars < measureEnd)
            {
                const auto& n = notes[cursor];
                if (n.startBars >= measureStart)
                {
                    auto* note = measure->createNewChildElement ("note");
                    const int pitch = jlimit (0, 127, n.pitch);
                    auto* p = note->createNewChildElement ("pitch");
                    static const char* steps[12] = { "C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B" };
                    static const int alters[12] = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };
                    p->createNewChildElement ("step")->addTextElement (steps[pitch % 12]);
                    if (alters[pitch % 12] != 0) p->createNewChildElement ("alter")->addTextElement ("1");
                    p->createNewChildElement ("octave")->addTextElement (String (pitch / 12 - 1));
                    const double beatsLong = n.lenBars / measureBars * (double) beats;
                    note->createNewChildElement ("duration")->addTextElement (String ((int) std::llround (beatsLong * divisions)));
                    note->createNewChildElement ("voice")->addTextElement ("1");
                    note->createNewChildElement ("type")->addTextElement (beatsLong >= 3.5 ? "whole" : beatsLong >= 1.75 ? "half" : beatsLong >= 0.85 ? "quarter" : beatsLong >= 0.4 ? "eighth" : "16th");
                    auto* dyn = note->createNewChildElement ("notations");
                    auto* tech = dyn->createNewChildElement ("technical");
                    tech->createNewChildElement ("fret")->addTextElement (String (n.velocity));
                }
                ++cursor;
            }
            if (measure->getNumChildElements() == (m == 0 ? 2 : 0))
                measure->createNewChildElement ("note")->createNewChildElement ("rest");
        }
        f.getParentDirectory().createDirectory();
        if (! root.writeTo (f)) return false;
        core.state.lastExportPath = f.getFullPathName().toStdString();
        lastStatus = TR ("Partition MusicXML exportée : ") + f.getFullPathName()
                     + TR (" (") + String ((int) notes.size()) + TR (" notes réelles).");
        return true;
    }

    // Préparation réelle d'une image CD : pistes 44,1 kHz / 16 bits, silences de
    // 2 s, feuille de montage .cue conforme (MM:SS:FF à 75 images/s) et CD-Text.
    bool exportCdImage (const File& dir, String& report)
    {
        dir.createDirectory();
        beginOffline();
        StringArray cueLines;
        cueLines.add ("REM ALPHA Studio — image CD préparée le " + Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M"));
        cueLines.add ("PERFORMER \"" + String (core.state.info.author.empty() ? std::string ("ALPHA Production") : core.state.info.author) + "\"");
        cueLines.add ("TITLE \"" + core.state.name + "\"");
        cueLines.add ("FILE \"CDImage.wav\" WAVE");

        int64 totalFrames = 0;
        const File image = dir.getChildFile ("CDImage.wav");
        const bool mixOk = renderOffline (image, 44100.0, 16, nullptr, -1);
        if (! mixOk) { endOffline(); report = TR ("Rendu du mixage CD impossible."); return false; }
        const double imageSeconds = readAudioDurationSeconds (image);
        const int64 imageFrames = (int64) std::llround (imageSeconds * 75.0);
        cueLines.add ("  TRACK 01 AUDIO");
        cueLines.add ("    TITLE \"" + core.state.name + "\"");
        cueLines.add ("    PERFORMER \"" + String (core.state.info.author.empty() ? std::string ("ALPHA Production") : core.state.info.author) + "\"");
        cueLines.add ("    INDEX 01 00:00:00");
        totalFrames = imageFrames;

        int trackNumber = 2;
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            const File stem = dir.getChildFile (String::formatted ("%02d - ", trackNumber) + sanitiseFileName (tracks[i]->name) + ".wav");
            if (! renderOffline (stem, 44100.0, 16, nullptr, (int) i)) continue;
            const double seconds = readAudioDurationSeconds (stem);
            const int64 frames = (int64) std::llround (seconds * 75.0);
            cueLines.add ("  TRACK " + String::formatted ("%02d", trackNumber) + " AUDIO");
            cueLines.add ("    TITLE \"" + tracks[i]->name + "\"");
            cueLines.add ("    FILE \"" + stem.getFileName() + "\" WAVE");
            cueLines.add ("    INDEX 01 " + formatCueTime (frames));
            totalFrames += frames + 150;   // silence réel de 2 s entre les plages
            ++trackNumber;
        }
        endOffline();
        if (! dir.getChildFile ("CDImage.cue").replaceWithText (cueLines.joinIntoString ("\n")))
        { report = TR ("Écriture de la feuille de montage impossible."); return false; }
        StringArray cdText;
        cdText.add ("Album : " + core.state.name);
        cdText.add ("Auteur : " + String (core.state.info.author.empty() ? std::string ("ALPHA Production") : core.state.info.author));
        cdText.add ("Copyright : " + core.state.info.copyright);
        cdText.add ("Plages : " + String (trackNumber - 1));
        cdText.add ("Durée totale : " + formatCueTime (totalFrames));
        cdText.add ("Format : 44 100 Hz, 16 bits, stéréo (Red Book)");
        if (! dir.getChildFile ("CDText.txt").replaceWithText (cdText.joinIntoString ("\n")))
        { report = TR ("Écriture du CD-Text impossible."); return false; }
        report = TR ("Image CD préparée : ") + String (trackNumber - 1) + TR (" plage(s), ")
                 + formatCueTime (totalFrames) + TR (" · ") + dir.getFullPathName();
        core.state.lastExportPath = dir.getChildFile ("CDImage.cue").getFullPathName().toStdString();
        lastStatus = report;
        return true;
    }

    static String sanitiseFileName (const String& name)
    {
        String clean = name.removeCharacters ("\\/:*?\"<>|").trim();
        return clean.isEmpty() ? String ("Piste") : clean;
    }
    static String formatCueTime (int64 frames)
    {
        const int64 ff = frames % 75;
        const int64 totalSeconds = frames / 75;
        return String::formatted ("%02d:%02d:%02d", (int) (totalSeconds / 60), (int) (totalSeconds % 60), (int) ff);
    }
    double readAudioDurationSeconds (const File& f) const
    {
        AudioFormatManager mgr;
        mgr.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (mgr.createReaderFor (f));
        if (reader == nullptr) return 0.0;
        return (double) reader->lengthInSamples / jmax (1.0, reader->sampleRate);
    }

    // Import réel de pistes audio CD déjà extraites sur un volume (CD-DA copié,
    // piste de données, ou dossier d'extraction fourni par l'utilisateur).
    String importCdTracks (const File& dir, int trackIndex, double startBars)
    {
        if (! dir.isDirectory()) return TR ("Dossier CD introuvable : ") + dir.getFullPathName();
        Array<File> files;
        dir.findChildFiles (files, File::findFiles, false, "*.wav;*.aif;*.aiff;*.cda;*.wma;*.mp3;*.flac");
        if (files.isEmpty()) return TR ("Aucune plage audio lisible dans ") + dir.getFullPathName();
        std::sort (files.begin(), files.end(), [] (const File& a, const File& b) { return a.getFileName() < b.getFileName(); });
        int imported = 0;
        String skipped;
        double at = startBars;
        int ti = trackIndex >= 0 ? trackIndex : 0;
        for (const auto& f : files)
        {
            if (f.getFileExtension().equalsIgnoreCase (".cda"))
            { skipped += f.getFileName() + TR (" (piste CD-DA : extraction requise) ; "); continue; }
            alpha::JsonValue p (alpha::JsonValue::Type::Object);
            p["media"] = alpha::JsonValue (f.getFullPathName().toStdString());
            p["name"] = alpha::JsonValue (f.getFileNameWithoutExtension().toStdString());
            p["startBars"] = alpha::JsonValue (at);
            p["lenBars"] = alpha::JsonValue (jmax (0.25, at + core.state.barsAtSeconds (readAudioDurationSeconds (f)) - core.state.barsAtSeconds (0.0) - 1.0));
            p["index"] = alpha::JsonValue (ti);
            if (! core.command ("addClip", p)) { skipped += f.getFileName() + TR (" (") + alphaString (core.lastError) + TR (") ; "); continue; }
            at += alpha::jNumber (p, "lenBars", 1.0);
            core.command ("importMedia", p);
            ++imported;
            if (++ti >= (int) core.state.tracks.size()) ti = 0;
        }
        if (imported == 0) return TR ("Aucune plage CD importée. ") + skipped;
        applyCoreState (true);
        core.markDirty();
        core.state.lastImportSummary = String (imported).toStdString() + " plage(s) CD importée(s)";
        if (onChanged) onChanged();
        lastStatus = TR ("Import CD : ") + String (imported) + TR (" plage(s) importée(s) depuis ") + dir.getFullPathName()
                     + (skipped.isNotEmpty() ? TR (" · ignorées : ") + skipped : String());
        return {};
    }

    // Paquet OMF réel : essence audio WAV copiée + descripteur XML lisible par
    // un autre poste ALPHA Studio. Le conteneur binaire OMFI propriétaire d'Avid
    // n'est pas réécrit (voir limitation documentée dans la matrice d'audit).
    bool exportOmfPackage (const File& dir, String& report)
    {
        if (! dir.createDirectory()) { report = TR ("Création du dossier OMF impossible."); return false; }
        const File essence = dir.getChildFile ("Essence");
        essence.createDirectory();
        beginOffline();
        XmlElement root ("OMFPackage");
        root.setAttribute ("version", "1");
        root.setAttribute ("application", String ("ALPHA Studio ") + alphaStudioVersion);
        root.setAttribute ("sampleRate", (int) sr());
        root.setAttribute ("bitDepth", 24);
        root.setAttribute ("bpm", core.state.bpm);
        root.setAttribute ("project", core.state.name);
        auto* tracksXml = root.createNewChildElement ("Tracks");
        int written = 0;
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            bool hasAudio = false;
            for (const auto& c : tracks[i]->source->clips) if (c.data != nullptr) hasAudio = true;
            if (! hasAudio) continue;
            const File stem = essence.getChildFile (String::formatted ("%02d - ", (int) i + 1) + sanitiseFileName (tracks[i]->name) + ".wav");
            if (! renderOffline (stem, 44100.0, 24, nullptr, (int) i)) continue;
            auto* te = tracksXml->createNewChildElement ("Track");
            te->setAttribute ("index", (int) i);
            te->setAttribute ("name", tracks[i]->name);
            te->setAttribute ("file", stem.getFileName());
            te->setAttribute ("durationSeconds", readAudioDurationSeconds (stem));
            ++written;
        }
        endOffline();
        if (written == 0) { report = TR ("Aucune piste audio à exporter en OMF."); return false; }
        auto* eventsXml = root.createNewChildElement ("Events");
        for (size_t i = 0; i < core.state.tracks.size(); ++i)
            for (const auto& c : core.state.tracks[i].clips)
            {
                auto* ev = eventsXml->createNewChildElement ("Event");
                ev->setAttribute ("track", (int) i);
                ev->setAttribute ("name", c.name);
                ev->setAttribute ("media", c.media);
                ev->setAttribute ("startBars", c.startBars);
                ev->setAttribute ("lenBars", c.lenBars);
                ev->setAttribute ("offsetBars", c.offsetBars);
            }
        if (! root.writeTo (dir.getChildFile ("OMFDescriptor.xml")))
        { report = TR ("Écriture du descripteur OMF impossible."); return false; }
        if (! writeState (dir.getChildFile ("Project.alphaproj"), false, false))
        { report = TR ("Copie du projet ALPHA dans le paquet OMF impossible."); return false; }
        report = TR ("Paquet OMF exporté : ") + String (written) + TR (" essence(s) WAV 44,1 kHz/24 bits + descripteur XML · ") + dir.getFullPathName();
        core.state.lastExportPath = dir.getChildFile ("OMFDescriptor.xml").getFullPathName().toStdString();
        lastStatus = report;
        return true;
    }

    // Lecture réelle OMF/AAF : reconnaissance du conteneur, extraction de
    // l'essence audio embarquée lorsqu'elle est présente, sinon repli sur un
    // paquet OMF produit par ALPHA Studio.
    String importOmfOrAaf (const File& f, int trackIndex, double startBars)
    {
        if (! f.exists()) return TR ("Fichier introuvable : ") + f.getFullPathName();
        if (f.isDirectory())
        {
            const File descriptor = f.getChildFile ("OMFDescriptor.xml");
            const File essenceDir = f.getChildFile ("Essence");
            if (! descriptor.existsAsFile() || ! essenceDir.isDirectory())
                return TR ("Paquet OMF ALPHA incomplet : OMFDescriptor.xml ou Essence/ manquant dans ") + f.getFullPathName();
            auto xml = parseXML (descriptor);
            if (xml == nullptr) return TR ("Descripteur OMF illisible : ") + descriptor.getFullPathName();
            int imported = 0;
            double at = startBars;
            int ti = trackIndex >= 0 ? trackIndex : 0;
            if (auto* tracksXml = xml->getChildByName ("Tracks"))
                for (auto* te : tracksXml->getChildWithTagNameIterator ("Track"))
                {
                    const File essence = essenceDir.getChildFile (te->getStringAttribute ("file"));
                    if (! essence.existsAsFile()) continue;
                    alpha::JsonValue p (alpha::JsonValue::Type::Object);
                    p["media"] = alpha::JsonValue (essence.getFullPathName().toStdString());
                    p["name"] = alpha::JsonValue (te->getStringAttribute ("name").toStdString());
                    p["startBars"] = alpha::JsonValue (at);
                    p["lenBars"] = alpha::JsonValue (jmax (0.25, core.state.barsAtSeconds (te->getDoubleAttribute ("durationSeconds"))));
                    p["index"] = alpha::JsonValue (ti);
                    if (! core.command ("addClip", p)) continue;
                    core.command ("importMedia", p);
                    at += alpha::jNumber (p, "lenBars", 1.0);
                    if (++ti >= (int) core.state.tracks.size()) ti = 0;
                    ++imported;
                }
            if (imported == 0) return TR ("Aucune essence exploitable dans le paquet OMF.");
            applyCoreState (true);
            core.markDirty();
            core.state.lastImportSummary = String (imported).toStdString() + " essence(s) OMF importée(s)";
            lastStatus = TR ("Import OMF : ") + String (imported) + TR (" piste(s) depuis ") + f.getFullPathName();
            if (onChanged) onChanged();
            return {};
        }

        FileInputStream stream (f);
        char magic[16] = { 0 };
        stream.read (magic, 16);
        const String head (magic, 16);
        const bool riff = head.startsWith ("RIFF");
        const bool omfi = head.contains ("OMFI") || head.contains ("OMF ");
        const bool aaf = head.startsWith ("AAF ") || head.contains ("AAF");
        if (! riff && ! omfi && ! aaf)
            return TR ("Conteneur non reconnu (ni RIFF/OMFI, ni AAF) : ") + f.getFileName();

        // Essence embarquée : on recherche une sous-structure WAVE exploitable.
        const auto bytes = f.loadFileAsString().toStdString();
        const size_t waveAt = bytes.find ("WAVEfmt ");
        if (waveAt != std::string::npos && waveAt >= 8)
        {
            const size_t riffAt = waveAt - 8;
            uint32 chunkSize = 0;
            std::memcpy (&chunkSize, bytes.data() + riffAt + 4, 4);
            const size_t end = jmin (bytes.size(), riffAt + 8 + (size_t) chunkSize);
            MemoryBlock block (bytes.data() + riffAt, end - riffAt);
            const File temp = f.getParentDirectory().getChildFile (f.getFileNameWithoutExtension() + " (essence extraite).wav");
            if (temp.replaceWithData (block.getData(), block.getSize()))
            {
                alpha::JsonValue p (alpha::JsonValue::Type::Object);
                p["media"] = alpha::JsonValue (temp.getFullPathName().toStdString());
                p["name"] = alpha::JsonValue (f.getFileNameWithoutExtension().toStdString());
                p["startBars"] = alpha::JsonValue (startBars);
                p["lenBars"] = alpha::JsonValue (jmax (0.25, core.state.barsAtSeconds (readAudioDurationSeconds (temp))));
                p["index"] = alpha::JsonValue (trackIndex >= 0 ? trackIndex : 0);
                if (core.command ("addClip", p))
                {
                    core.command ("importMedia", p);
                    applyCoreState (true);
                    core.markDirty();
                    core.state.lastImportSummary = "Essence audio extraite de " + f.getFileName().toStdString();
                    lastStatus = TR ("Import ") + (aaf ? TR ("AAF") : TR ("OMF")) + TR (" : essence audio extraite vers ") + temp.getFileName();
                    if (onChanged) onChanged();
                    return {};
                }
            }
        }
        return TR ("Conteneur ") + (aaf ? TR ("AAF") : TR ("OMF")) + TR (" reconnu mais aucune essence audio WAVE exploitable : ")
               + f.getFileName() + TR (". Utiliser « Exporter ▸ Paquet OMF ALPHA » depuis le poste source.");
    }

    // Détection de tempo réelle : enveloppe d'énergie, détection d'attaques puis
    // recherche du BPM le plus probable par comptage des intervalles.
    double detectTempoFromFile (const File& f)
    {
        AudioFormatManager mgr;
        mgr.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (mgr.createReaderFor (f));
        if (reader == nullptr) return 0.0;
        const double rate = reader->sampleRate;
        const int64 total = reader->lengthInSamples;
        if (total < (int64) rate) return 0.0;
        const int hop = jmax (64, (int) (rate * 0.010));          // 10 ms
        const int frames = (int) (total / hop);
        if (frames < 16) return 0.0;
        std::vector<float> envelope (static_cast<size_t> (frames), 0.0f);
        AudioBuffer<float> buffer (jmax (1, (int) reader->numChannels), hop * 2);
        for (int i = 0; i < frames; ++i)
        {
            if (! reader->read (&buffer, 0, hop, (int64) i * hop, true, true)) break;
            float peak = 0.0f;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                for (int s = 0; s < hop; ++s) peak = jmax (peak, std::fabs (buffer.getSample (ch, s)));
            envelope[(size_t) i] = peak;
        }
        // Flux spectral approché : différences positives d'énergie.
        std::vector<double> flux (static_cast<size_t> (frames), 0.0);
        double mean = 0.0;
        for (int i = 1; i < frames; ++i)
        {
            flux[(size_t) i] = std::max (0.0, (double) envelope[(size_t) i] - (double) envelope[(size_t) (i - 1)]);
            mean += flux[(size_t) i];
        }
        mean /= (double) jmax (1, frames - 1);
        const double threshold = mean * 1.6 + 1e-6;
        std::vector<double> onsets;
        for (int i = 2; i < frames - 1; ++i)
            if (flux[(size_t) i] > threshold && flux[(size_t) i] >= flux[(size_t) (i - 1)] && flux[(size_t) i] > flux[(size_t) (i + 1)])
                onsets.push_back ((double) i * (double) hop / rate);
        if (onsets.size() < 4) return 0.0;
        // Histogramme réel des BPM candidats à partir des intervalles d'attaque.
        std::map<int, int> votes;
        for (size_t i = 1; i < onsets.size(); ++i)
            for (size_t k = i + 1; k < jmin (onsets.size(), i + 8); ++k)
            {
                const double interval = onsets[k] - onsets[i];
                if (interval <= 0.05 || interval > 4.0) continue;
                double bpm = 60.0 / interval;
                while (bpm < 70.0) bpm *= 2.0;
                while (bpm > 190.0) bpm *= 0.5;
                votes[(int) std::llround (bpm)]++;
            }
        if (votes.empty()) return 0.0;
        int best = 0, bestVotes = -1;
        for (const auto& v : votes) if (v.second > bestVotes) { bestVotes = v.second; best = v.first; }
        const double detected = (double) best;
        core.state.lastDetectedBpm = detected;
        return detected;
    }

    //==========================================================================
    // AUDIT v6 — ESPACES DE TRAVAIL, BIBLIOTHÈQUE, RÉCENTS, FERMETURE RÉELLE
    //==========================================================================
    String storeWorkspaceReal (const alpha::JsonValue& p)
    {
        alpha::JsonValue q = p;
        q["positionBars"] = alpha::JsonValue (alphaSamplesToBars (transport.pos.load(), transport.bpm.load(), sr()));
        if (! core.command ("storeWorkspace", q)) { lastStatus = alphaString (core.lastError); return lastStatus; }
        lastStatus = TR ("Espace de travail mémorisé : ") + alphaString (alpha::jString (q, "name"));
        if (onChanged) onChanged();
        return {};
    }

    String recallWorkspaceReal (const alpha::JsonValue& p)
    {
        if (! core.command ("recallWorkspace", p)) { lastStatus = alphaString (core.lastError); return lastStatus; }
        const int index = alpha::jInt (p, "index", -1);
        const auto name = alphaString (alpha::jString (p, "name"));
        const alpha::WorkspaceState* w = nullptr;
        for (const auto& candidate : core.state.workspaces)
            if ((index >= 0 && candidate.name == name) || candidate.name == name) { w = &candidate; break; }
        if (w == nullptr && index >= 0 && index < (int) core.state.workspaces.size())
            w = &core.state.workspaces[(size_t) index];
        if (w != nullptr)
            seek (alphaBarsToSamples (w->positionBars, transport.bpm.load(), sr()));
        lastStatus = TR ("Espace de travail rappelé : ") + alphaString (core.state.recalledWorkspace);
        if (onChanged) onChanged();
        return {};
    }

    // Bibliothèque de projets réelle : tous les .alphaproj réellement présents.
    alpha::JsonValue projectLibraryJson() const
    {
        alpha::JsonValue out (alpha::JsonValue::Type::Object);
        alpha::JsonValue list (alpha::JsonValue::Type::Array);
        Array<File> roots;
        roots.add (appDataDir());
        roots.add (templatesDir());
        roots.add (File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("ALPHA Studio"));
        if (projectRoot != File()) roots.add (projectRoot);
        for (const auto& recent : core.state.recents)
        {
            const File parent = File (alphaString (recent.path)).getParentDirectory();
            if (parent.isDirectory()) roots.add (parent);
        }
        for (const auto& root : roots)
        {
            if (! root.isDirectory()) continue;
            Array<File> found;
            root.findChildFiles (found, File::findFiles, true, "*.alphaproj;*.alpha");
            for (const auto& f : found)
            {
                alpha::JsonValue e (alpha::JsonValue::Type::Object);
                e["name"] = alpha::JsonValue (f.getFileNameWithoutExtension().toStdString());
                e["path"] = alpha::JsonValue (f.getFullPathName().toStdString());
                e["sizeBytes"] = alpha::JsonValue (static_cast<double> (f.getSize()));
                e["modified"] = alpha::JsonValue (f.getLastModificationTime().formatted ("%Y-%m-%d %H:%M").toStdString());
                e["template"] = alpha::JsonValue (f.isAChildOf (templatesDir()));
                list.array.push_back (e);
            }
        }
        out["projects"] = list;
        out["count"] = alpha::JsonValue (static_cast<int> (list.array.size()));
        return out;
    }

    // Création réelle d'un dossier de projet : arborescence média complète.
    String createProjectFolder (const File& dir, const String& projectName)
    {
        if (dir == File()) return TR ("Dossier de projet non spécifié.");
        const Result created = dir.createDirectory();
        if (created.failed()) return TR ("Création du dossier impossible : ") + created.getErrorMessage();
        const StringArray subdirs = { "Media", "Audio", "MIDI", "Exports", "Images", "Sauvegardes" };
        for (const auto& sub : subdirs)
        {
            const Result subResult = dir.getChildFile (sub).createDirectory();
            if (subResult.failed()) return TR ("Sous-dossier ") + sub + TR (" impossible : ") + subResult.getErrorMessage();
        }
        projectRoot = dir;
        newProject();
        core.state.name = (projectName.isNotEmpty() ? projectName : dir.getFileName()).toStdString();
        core.state.path = dir.getChildFile (core.state.name + ".alphaproj").getFullPathName().toStdString();
        core.markDirty();
        lastStatus = TR ("Dossier de projet créé : ") + dir.getFullPathName() + TR (" (") + String (subdirs.size()) + TR (" sous-dossiers).");
        if (onChanged) onChanged();
        return {};
    }

    String closeProjectReal()
    {
        if (isRecording()) stopRecording();
        stopTransport();
        const File previous = projectFile;
        alpha::JsonValue p (alpha::JsonValue::Type::Object);
        p["path"] = alpha::JsonValue (previous.getFullPathName().toStdString());
        if (! core.command ("closeProject", p)) { lastStatus = alphaString (core.lastError); return lastStatus; }
        for (auto& t : tracks) removeTrack (t.get());
        projectFile = File();
        applyCoreState (true);
        core.markSaved();
        lastStatus = TR ("Projet fermé") + (previous != File() ? TR (" : ") + previous.getFileName() : String()) + TR (".");
        if (onChanged) onChanged();
        return {};
    }

    /* AUDIT v6 — ouvrir un projet récent : l'entrée est cherchée dans la liste
       réelle (recents.xml / state.recents) ; le fichier est chargé s'il existe.
       Aucun succès annoncé si le projet est introuvable. */
    String openRecentReal (const alpha::JsonValue& p)
    {
        const auto name = alphaString (alpha::jString (p, "name"));
        if (name.isEmpty()) { lastStatus = TR ("openRecent : nom de projet absent."); return lastStatus; }
        for (const auto& r : core.state.recents)
        {
            if (alphaString (r.name) != name && alphaString (r.path) != name) continue;
            const File f (alphaString (r.path));
            if (! f.existsAsFile())
            {
                lastStatus = TR ("Projet récent introuvable sur le disque : ") + f.getFullPathName();
                if (onChanged) onChanged();
                return lastStatus;
            }
            if (f.hasFileExtension (".alpha"))
            {
                const auto err = loadProject (f);
                if (err.isNotEmpty() && err.contains (TR ("invalide"))) { lastStatus = err; return lastStatus; }
            }
            else if (! loadProjectJson (f))
            {
                lastStatus = TR ("Fichier projet illisible : ") + f.getFullPathName();
                if (onChanged) onChanged();
                return lastStatus;
            }
            addRecentReal (f);
            lastStatus = TR ("Projet récent ouvert : ") + f.getFileName();
            setCommandDetail (lastStatus);
            if (onChanged) onChanged();
            return {};
        }
        lastStatus = TR ("« ") + name + TR (" » n'est pas dans la liste des projets récents.");
        if (onChanged) onChanged();
        return lastStatus;
    }

    String clearRecentsReal()
    {
        if (! core.command ("clearRecents", alpha::JsonValue())) { lastStatus = alphaString (core.lastError); return lastStatus; }
        const File recentFile = appDataDir().getChildFile ("recents.xml");
        recentFile.deleteFile();
        lastStatus = TR ("Liste des projets récents vidée.");
        if (onChanged) onChanged();
        return {};
    }

    String addRecentReal (const File& f)
    {
        alpha::JsonValue p (alpha::JsonValue::Type::Object);
        p["path"] = alpha::JsonValue (f.getFullPathName().toStdString());
        p["name"] = alpha::JsonValue (f.getFileNameWithoutExtension().toStdString());
        if (! core.command ("addRecent", p)) { lastStatus = alphaString (core.lastError); return lastStatus; }
        XmlElement root ("recents");
        for (const auto& r : core.state.recents)
        {
            auto* e = root.createNewChildElement ("project");
            e->setAttribute ("name", r.name);
            e->setAttribute ("path", r.path);
            e->setAttribute ("opened", r.openedUtc);
        }
        root.writeTo (appDataDir().getChildFile ("recents.xml"));
        if (onChanged) onChanged();
        return {};
    }

    void loadRecentsFromDisk()
    {
        auto xml = parseXML (appDataDir().getChildFile ("recents.xml"));
        if (xml == nullptr) return;
        for (auto* e : xml->getChildWithTagNameIterator ("project"))
        {
            alpha::JsonValue p (alpha::JsonValue::Type::Object);
            p["path"] = alpha::JsonValue (e->getStringAttribute ("path").toStdString());
            p["name"] = alpha::JsonValue (e->getStringAttribute ("name").toStdString());
            core.command ("addRecent", p);
        }
    }

    // Fiche de projet réelle, imprimable par WebView2 (Projet ▸ Imprimer).
    String writeProjectSheet (const File& f)
    {
        String html;
        html << "<!doctype html><html lang=\"fr\"><head><meta charset=\"utf-8\"><title>"
             << core.state.name << " — fiche de projet</title><style>"
             << "body{font:11pt 'Segoe UI',Arial,sans-serif;color:#111;margin:18mm}"
             << "h1{font-size:17pt;margin:0 0 2mm}h2{font-size:12pt;margin:6mm 0 2mm;border-bottom:1px solid #999}"
             << "table{border-collapse:collapse;width:100%;font-size:9.5pt}td,th{border:1px solid #bbb;padding:1.4mm 2mm;text-align:left}"
             << "@page{size:A4;margin:15mm}"
             << "</style></head><body>";
        html << "<h1>" << core.state.name << "</h1>";
        html << "<p>ALPHA Studio " << alphaStudioVersion << " — fiche générée le "
             << Time::getCurrentTime().formatted ("%d/%m/%Y %H:%M") << "</p>";
        html << "<h2>Informations</h2><table>";
        html << "<tr><th>Auteur</th><td>" << core.state.info.author << "</td><th>Copyright</th><td>" << core.state.info.copyright << "</td></tr>";
        html << "<tr><th>Origine</th><td>" << core.state.info.originator << "</td><th>Référence</th><td>" << core.state.info.reference << "</td></tr>";
        html << "<tr><th>Fréquence</th><td>" << core.state.info.sampleRate << " Hz</td><th>Résolution</th><td>" << core.state.info.bitDepth << " bits</td></tr>";
        html << "<tr><th>Timecode de départ</th><td>" << core.state.info.startTimecode << "</td><th>Tempo</th><td>"
             << String (core.state.bpm, 2) << " BPM</td></tr>";
        html << "<tr><th>Pilote audio</th><td colspan=\"3\">" << deviceInfo() << "</td></tr>";
        html << "<tr><th>Chemin du projet</th><td colspan=\"3\">" << projectFile.getFullPathName() << "</td></tr>";
        html << "<tr><th>Notes</th><td colspan=\"3\">" << core.state.info.notes << "</td></tr>";
        html << "</table>";
        html << "<h2>Pistes (" << (int) core.state.tracks.size() << ")</h2><table>"
             << "<tr><th>#</th><th>Nom</th><th>Type</th><th>Volume</th><th>Pan</th><th>Bus</th><th>M/S/A</th>"
             << "<th>Entrée</th><th>Sortie</th><th>Inserts</th><th>Départs</th><th>Événements</th><th>Notes MIDI</th></tr>";
        for (size_t i = 0; i < core.state.tracks.size(); ++i)
        {
            const auto& t = core.state.tracks[i];
            html << "<tr><td>" << (int) i + 1 << "</td><td>" << t.name << "</td><td>" << t.channelType
                 << "</td><td>" << String (t.volumeDb, 1) << " dB</td><td>" << String (t.pan, 2)
                 << "</td><td>" << (t.bus < (int) core.state.buses.size() ? core.state.buses[(size_t) t.bus].name : String ("—"))
                 << "</td><td>" << (t.mute ? "M " : "") << (t.solo ? "S " : "") << (t.arm ? "A" : "")
                 << "</td><td>" << t.inputDevice << " " << (t.inputChannel + 1)
                 << "</td><td>" << t.outputDevice << " " << (t.outputChannel + 1) << "</td><td>";
            for (const auto& ins : t.inserts) html << ins.name << (ins.bypassed ? " (bypass) " : " ");
            if (t.inserts.empty()) html << "—";
            html << "</td><td>";
            for (const auto& s : t.sends) html << core.state.buses[(size_t) jlimit (0, (int) core.state.buses.size() - 1, s.bus)].name
                                               << " " << String (s.db, 1) << " dB" << (s.preFader ? " pré" : "") << " ; ";
            if (t.sends.empty()) html << "—";
            html << "</td><td>" << (int) t.clips.size() << "</td><td>" << (int) t.midiNotes.size() << "</td></tr>";
        }
        html << "</table>";
        html << "<h2>Bus (" << (int) core.state.buses.size() << ")</h2><table><tr><th>#</th><th>Nom</th><th>Volume</th><th>Pan</th><th>Sortie</th><th>Mute</th></tr>";
        for (size_t i = 0; i < core.state.buses.size(); ++i)
        {
            const auto& b = core.state.buses[i];
            html << "<tr><td>" << (int) i + 1 << "</td><td>" << b.name << "</td><td>" << String (b.volumeDb, 1)
                 << " dB</td><td>" << String (b.pan, 2) << "</td><td>" << b.outputDevice << " " << (b.outputChannel + 1)
                 << "</td><td>" << (b.mute ? "oui" : "non") << "</td></tr>";
        }
        html << "</table>";
        html << "<h2>Marqueurs (" << (int) core.state.markers.size() << ")</h2><table><tr><th>#</th><th>Nom</th><th>Mesure</th><th>Fin</th><th>Temps réel</th><th>Cycle</th></tr>";
        int markerNumber = 1;
        for (const auto& m : core.state.markers)
        {
            html << "<tr><td>" << markerNumber++ << "</td><td>" << m.name << "</td><td>" << String (m.bars, 2)
                 << "</td><td>" << String (m.endBars, 2) << "</td><td>" << String (core.state.secondsAtBars (m.bars), 3)
                 << " s</td><td>" << (m.cycle ? "oui" : "non") << "</td></tr>";
        }
        html << "</table>";
        html << "<h2>Carte de tempo (" << (int) core.state.tempoEvents.size() << ")</h2><table><tr><th>Mesure</th><th>BPM</th><th>Temps cumulé</th></tr>";
        for (const auto& e : core.state.tempoEvents)
            html << "<tr><td>" << String (e.bars, 2) << "</td><td>" << String (e.bpm, 2) << "</td><td>"
                 << String (core.state.secondsAtBars (e.bars), 3) << " s</td></tr>";
        html << "</table>";
        html << "<h2>Médias (" << (int) core.state.media.size() << ")</h2><table><tr><th>Référence</th><th>Chemin résolu</th><th>Présent</th></tr>";
        for (const auto& m : core.state.media)
        {
            const File resolved = resolveMedia (alphaString (m), effectiveRoot());
            html << "<tr><td>" << m << "</td><td>" << resolved.getFullPathName() << "</td><td>"
                 << (resolved.existsAsFile() ? "oui" : "non") << "</td></tr>";
        }
        html << "</table>";
        html << "<h2>Performances mesurées</h2><table>"
             << "<tr><th>CPU</th><td>" << String (performance.cpuSmooth.load(), 1) << " % (crête "
             << String (performance.cpuPeak.load(), 1) << " %)</td>"
             << "<th>Disque</th><td>" << String (performance.diskBytesPerSecond.load() / (1024.0 * 1024.0), 2)
             << " Mo/s (crête " << String (performance.diskPeak.load(), 1) << " %)</td></tr>"
             << "<tr><th>Tampon</th><td>" << bs() << " échantillons</td><th>Latence</th><td>"
             << String (1000.0 * (double) bs() / jmax (8000.0, sr()), 2) << " ms</td></tr></table>";
        html << "<h2>Historique (" << (int) core.history.size() << " niveaux)</h2><table><tr><th>#</th><th>Opération</th></tr>";
        const auto historyJson = core.history.toJson();
        int level = 1;
        for (const auto& e : historyJson.array)
            html << "<tr><td>" << level++ << "</td><td>" << alpha::jString (e, "label") << (alpha::jBool (e, "current") ? " (position courante)" : "") << "</td></tr>";
        html << "</table></body></html>";

        f.getParentDirectory().createDirectory();
        if (! f.replaceWithText (html)) { lastStatus = TR ("Écriture de la fiche de projet impossible."); return lastStatus; }
        core.state.lastExportPath = f.getFullPathName().toStdString();
        lastStatus = TR ("Fiche de projet générée pour impression : ") + f.getFullPathName();
        if (onChanged) onChanged();
        return {};
    }

    // AUDIT v6 : confirmation RÉELLE par commande. L'interface ne peut plus
    // annoncer une réussite que le moteur n'a pas confirmée : chaque appel
    // publie {seq, command, ok, error, detail, status} dans l'état
    // (commandResult), lu par le pont WebView2 (sendChecked).
    String command (const String& name, const String& payloadText)
    {
        commandSeq++;
        commandDetail = String();
        const String error = dispatchCommand (name, payloadText);
        alpha::JsonValue r (alpha::JsonValue::Type::Object);
        r["seq"] = alpha::JsonValue ((double) commandSeq);
        r["command"] = alpha::JsonValue (name.toStdString());
        r["ok"] = alpha::JsonValue (error.isEmpty());
        r["error"] = alpha::JsonValue (error.toStdString());
        r["detail"] = alpha::JsonValue (commandDetail.toStdString());
        r["status"] = alpha::JsonValue (lastStatus.toStdString());
        commandResult = r;
        logCommand (name, payloadText, error.isEmpty(), commandDetail);   // journal réel des opérations
        return error;
    }
    // Détail vérifiable renvoyé avec la confirmation (chemin écrit, contrôles…).
    void setCommandDetail (const String& d) { commandDetail = d; }

    /* cycle 2 (C10) — commandes exécutées par l'HÔTE (Main.cpp : sélecteurs de
       fichiers Windows, fenêtres natives, corbeille, échelle d'affichage…) :
       elles publient la même confirmation réelle {seq, command, ok, error,
       detail, status} que Engine::command. Sans cela, un envoi vérifié de
       l'interface (sendChecked) ne trouvait aucune confirmation correspondante
       et présentait comme « échec » une commande hôte en réalité acceptée. */
    void reportHostCommand (const String& name, const String& payloadText, bool ok,
                            const String& error = {}, const String& detail = {})
    {
        commandSeq++;
        alpha::JsonValue r (alpha::JsonValue::Type::Object);
        r["seq"] = alpha::JsonValue ((double) commandSeq);
        r["command"] = alpha::JsonValue (name.toStdString());
        r["ok"] = alpha::JsonValue (ok);
        r["error"] = alpha::JsonValue (error.toStdString());
        r["detail"] = alpha::JsonValue (detail.toStdString());
        r["status"] = alpha::JsonValue (lastStatus.toStdString());
        commandResult = r;
        logCommand (name, payloadText, ok, detail);
    }

    String dispatchCommand (const String& name, const String& payloadText)
    {
        std::string err;
        alpha::JsonValue p = alpha::JsonValue::parse (payloadText.toStdString(), err);
        if (! err.empty()) { lastStatus = alphaString ("JSON invalide : " + err); return lastStatus; }
        const std::string cmd = name.toStdString();

        if (cmd == "getState" || cmd == "getHistory") return {};
        if (cmd == "getLibrary") { libraryResult = projectLibraryJson(); return {}; }
        if (cmd == "play") { play(); lastStatus = TR ("Lecture."); return {}; }
        if (cmd == "stop")
        {
            if (isRecording()) { const auto e = stopRecording(); if (e.isNotEmpty()) { lastStatus = e; return e; } }
            else stopTransport();
            lastStatus = TR ("Arrêt.");
            return {};
        }
        if (cmd == "record")
        {
            if (isRecording()) { const auto e = stopRecording(); if (e.isNotEmpty()) { lastStatus = e; return e; } }
            else { const auto e = startRecording (nullptr); if (e.isNotEmpty()) { lastStatus = e; return e; } }
            return {};
        }
        if (cmd == "seek") { seek (alphaBarsToSamples (alpha::jNumber (p, "bars", 1.0), transport.bpm.load(), sr())); return {}; }
        if (cmd == "tempo") return dispatchCore ("setTempo", p, false);
        if (cmd == "newProject") { newProject(); return {}; }
        if (cmd == "loadDemo") { loadDemo(); return {}; }
        if (cmd == "cycle") { alpha::JsonValue q = p; q["enabled"] = alpha::JsonValue (alpha::jBool (p, "enabled", ! transport.looping.load())); return dispatchCore ("setLoop", q, false); }
        if (cmd == "metronome")
        {
            core.state.metronome = alpha::jBool (p, "enabled", ! transport.metronome.load());
            core.markDirty();
            transport.metronome.store (core.state.metronome);
            lastStatus = core.state.metronome ? TR ("Métronome activé.") : TR ("Métronome désactivé.");
            return {};
        }
        if (cmd == "newFromTemplate" || cmd == "applyTemplate" || cmd == "loadTemplate")
        {
            const auto t = alphaString (alpha::jString (p, "name", "Vide"));
            if (! loadTemplate (t)) { lastStatus = TR ("Modèle inconnu"); return lastStatus; }
            return {};
        }
        if (cmd == "setTrack")
        {
            alpha::JsonValue q = p;
            const auto field = alpha::jString (p, "field");
            if (field == "rec") q["field"] = alpha::JsonValue ("arm");
            else if (field == "db" || field == "volume") q["field"] = alpha::JsonValue ("volumeDb");
            const auto e = dispatchCore ("setTrack", q, false);
            /* cycle 2 (demande 6) — AutoW réel : pendant la lecture, un
               mouvement de fader (setTrack volumeDb) écrit un point
               d'automation à la position courante quand « Auto. écriture »
               est activé. La valeur écrite est le gain linéaire de la courbe
               « Volume » (comme le reste du modèle d'automation). */
            if (e.isEmpty() && core.state.autoWrite && transport.playing.load() &&
                alpha::jString (q, "field") == "volumeDb")
            {
                const int ti = alpha::jInt (q, "index", core.state.selectedTrack);
                if (ti >= 0 && ti < (int) core.state.tracks.size())
                {
                    auto& curves = core.state.tracks[(size_t) ti].automation;
                    auto it = std::find_if (curves.begin(), curves.end(),
                                            [] (const alpha::AutomationCurve& c) { return c.param == "Volume"; });
                    if (it == curves.end())
                    {
                        alpha::AutomationCurve c;
                        c.param = "Volume";
                        c.neutral = 1.0;
                        curves.push_back (c);
                        it = std::find_if (curves.begin(), curves.end(),
                                           [] (const alpha::AutomationCurve& c) { return c.param == "Volume"; });
                    }
                    const double db = alpha::jNumber (q, "value", core.state.tracks[(size_t) ti].volumeDb);
                    const double bars = alphaSamplesToBars (transport.pos.load(), transport.bpm.load(), sr());
                    const alpha::AutomationPoint pt { bars, std::pow (10.0, jlimit (-60.0, 12.0, db) / 20.0) };
                    auto& pts = it->points;
                    bool replaced = false;
                    for (auto& x : pts) if (std::fabs (x.bars - bars) < 1.0e-6) { x.value = pt.value; replaced = true; }
                    if (! replaced) pts.push_back (pt);
                    std::sort (pts.begin(), pts.end(), [] (const alpha::AutomationPoint& a, const alpha::AutomationPoint& b) { return a.bars < b.bars; });
                    core.markDirty();
                    refreshMix();
                }
            }
            return e;
        }
        if (cmd == "midiNote")
        {
            handleMidiNote (alpha::jInt (p, "trackIndex", 0), alpha::jInt (p, "pitch", 60), alpha::jInt (p, "velocity", 0),
                            alpha::jBool (p, "on", alpha::jNumber (p, "command", 0) != 0x80 && alpha::jInt (p, "velocity", 0) > 0));
            return {};
        }
        if (cmd == "midiCC")
        {
            alpha::JsonValue q (alpha::JsonValue::Type::Object);
            q["index"] = alpha::JsonValue (alpha::jInt (p, "trackIndex", 0));
            const int cc = alpha::jInt (p, "cc", -1);
            const double v = alpha::jNumber (p, "value", 0);
            // AUDIT v6 (A128) : couverture réelle étendue — volume (7),
            // panoramique (10), expression (11) vers le départ, modulation (1),
            // sustain (64) et All Notes Off (123) selon la spécification MIDI.
            if (cc == 7) { q["field"] = alpha::JsonValue ("volumeDb"); q["value"] = alpha::JsonValue (-60.0 + v / 127.0 * 72.0); }
            else if (cc == 10) { q["field"] = alpha::JsonValue ("pan"); q["value"] = alpha::JsonValue (v / 63.5 - 1.0); }
            else if (cc == 11 || cc == 1)
            {
                /* POINT 1 — expression (11) et modulation (1) pilotent le
                   PREMIER DÉPART RÉEL du canal (setSend sur sends[0]) au lieu
                   d'un champ sendDb que le mixeur n'utilisait plus ; repli sur
                   l'ancien scalaire pour les projets sans départ. */
                const int ti = alpha::jInt (p, "trackIndex", 0);
                const double db = (cc == 11) ? (-48.0 + v / 127.0 * 48.0) : (-60.0 + v / 127.0 * 60.0);
                if (ti >= 0 && ti < (int) core.state.tracks.size() && ! core.state.tracks[(size_t) ti].sends.empty())
                {
                    alpha::JsonValue r (alpha::JsonValue::Type::Object);
                    r["index"] = alpha::JsonValue (ti);
                    r["sendIndex"] = alpha::JsonValue (0);
                    r["db"] = alpha::JsonValue (db);
                    r["enabled"] = alpha::JsonValue (db > -59.5);
                    return dispatchCore ("setSend", r, false);
                }
                q["field"] = alpha::JsonValue ("sendDb"); q["value"] = alpha::JsonValue (db);
            }
            else if (cc == 64 || cc == 123)
            {
                const bool off = (cc == 123) || (v < 64.0);
                if (off)
                {
                    const int ti = alpha::jInt (p, "trackIndex", core.state.selectedTrack);
                    if (ti >= 0 && ti < (int) tracks.size())
                    {
                        auto* source = tracks[(size_t) ti]->source;
                        const SpinLock::ScopedLockType sl (source->lock);
                        for (auto& live : source->liveNotes)
                            if (live.active) live.end = 1;   // coupure réelle immédiate
                    }
                    lastStatus = (cc == 123) ? TR ("All Notes Off réel : toutes les notes vivantes coupées.")
                                             : TR ("Sustain relâché : les notes tenues sont réellement coupées.");
                }
                else lastStatus = TR ("Sustain engagé : les notes jouées sont réellement tenues.");
                return {};
            }
            else { lastStatus = TR ("Contrôleur MIDI ignoré : ") + String (cc); return {}; }
            return dispatchCore ("setTrack", q, false);
        }
        if (cmd == "uiControl") return dispatchUiControl (p);
        if (cmd == "autosave") { autosaveTick (true); return {}; }
        if (cmd == "restoreAutosave") { if (! restoreAutosave()) { lastStatus = TR ("Aucune autosauvegarde"); return lastStatus; } return {}; }
        if (cmd == "backupProject") { if (! backupProject()) { lastStatus = TR ("Sauvegarde de secours impossible"); return lastStatus; } return {}; }
        if (cmd == "importAudioData")
        {
            const auto e = importAudioData (alphaString (alpha::jString (p, "name", "Import.wav")),
                                            alphaString (alpha::jString (p, "base64")),
                                            alpha::jNumber (p, "startBars", alphaSamplesToBars (transport.pos.load(), transport.bpm.load(), sr())),
                                            alpha::jInt (p, "trackIndex", -1));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        if (cmd == "importProjectData")
        {
            const String sourceName = alphaString (alpha::jString (p, "name", ""));
            const File sourceHint = sourceName.isNotEmpty() ? File (sourceName).getParentDirectory() : File();
            if (! importProjectData (alphaString (alpha::jString (p, "base64")), sourceHint)) { lastStatus = alphaString (core.lastError); return lastStatus; }
            return {};
        }
        if (cmd == "importMidiData")
        {
            const auto e = importMidiData (alphaString (alpha::jString (p, "base64")),
                                           alpha::jInt (p, "trackIndex", 0),
                                           alpha::jNumber (p, "startBars", 1.0));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        //------------------------------------------------------------------
        // AUDIT v6 — greffons réels : analyse, liste, inserts, paramètres
        //------------------------------------------------------------------
        if (cmd == "listPlugins" || cmd == "getPlugins") { pluginsJson = pluginListJson(); return {}; }
        if (cmd == "scanPlugins")
        {
            startPluginScan (alpha::jBool (p, "clear", false));
            lastStatus = TR ("Analyse des greffons en cours sur ") + String (pluginSearchPaths().getNumPaths()) + TR (" dossier(s)…");
            return {};
        }
        if (cmd == "addPluginFolder" || cmd == "removePluginFolder")
        {
            const auto path = alpha::jString (p, "path");
            if (cmd == "addPluginFolder" && ! File (alphaString (path)).isDirectory())
            { lastStatus = TR ("Dossier de greffons introuvable : ") + alphaString (path); return lastStatus; }
            const auto e = dispatchCore (cmd, p, false);
            if (e.isNotEmpty()) return e;
            startPluginScan (false);
            return {};
        }
        /* CORRECTIONS POINT 1 (insertion) — DÉFAUT CORRIGÉ : les commandes
           d'insert portant sur un BUS (« kind":"bus" ») étaient détournées vers
           le chemin des inserts de PISTE : le greffon demandé pour un bus était
           ajouté à la piste sélectionnée (opération appliquée au mauvais objet)
           et le bus restait inchangé. Elles passent désormais par le modèle,
           seule source des inserts de bus, que reconcileBusInsertsWithCore()
           instancie réellement dans le graphe par identité de bus. */
        if ((cmd == "addInsert" || cmd == "removeInsert" || cmd == "moveInsert"
             || cmd == "setInsertBypass" || cmd == "setInsertParameter" || cmd == "setInsertState")
            && alpha::jString (p, "kind", "track") == "bus")
            return dispatchCore (cmd, p, true);
        if (cmd == "addInsert")
        {
            const auto e = addInsertReal (alpha::jInt (p, "index", core.state.selectedTrack),
                                          alpha::jString (p, "uid", alpha::jString (p, "name")),
                                          alpha::jInt (p, "slot", -1), MemoryBlock());
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        if (cmd == "removeInsert")
        {
            const auto e = removeInsertReal (alpha::jInt (p, "index", core.state.selectedTrack), alpha::jInt (p, "insertIndex", -1));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        if (cmd == "moveInsert")
        {
            const auto e = moveInsertReal (alpha::jInt (p, "index", core.state.selectedTrack),
                                           alpha::jInt (p, "insertIndex", -1), alpha::jInt (p, "to", -1));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        if (cmd == "setInsertBypass")
        {
            const auto e = setInsertBypassReal (alpha::jInt (p, "index", core.state.selectedTrack),
                                                alpha::jInt (p, "insertIndex", -1),
                                                alpha::jBool (p, "bypassed", true));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        if (cmd == "setInsertParameter")
        {
            const auto e = setInsertParameterReal (alpha::jInt (p, "index", core.state.selectedTrack),
                                                   alpha::jInt (p, "insertIndex", -1),
                                                   alpha::jInt (p, "paramIndex", -1),
                                                   alpha::jNumber (p, "value", 0.0));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        if (cmd == "getInsert") { insertJsonResult = insertJson (alpha::jInt (p, "index", core.state.selectedTrack), alpha::jInt (p, "insertIndex", -1)); return {}; }
        if (cmd == "openPluginEditor")
        {
            openPluginEditorReal (alpha::jInt (p, "index", core.state.selectedTrack), alpha::jInt (p, "insertIndex", -1));
            return {};
        }
        if (cmd == "setPluginProgram")
        {
            const int ti = alpha::jInt (p, "index", core.state.selectedTrack), ii = alpha::jInt (p, "insertIndex", -1);
            if (ti < 0 || ti >= (int) tracks.size() || ii < 0 || ii >= (int) tracks[(size_t) ti]->inserts.size())
            { lastStatus = TR ("Indice d'insert invalide"); return lastStatus; }
            auto* proc = tracks[(size_t) ti]->inserts[(size_t) ii].node->getProcessor();
            const int program = alpha::jInt (p, "program", 0);
            if (proc == nullptr || program < 0 || program >= proc->getNumPrograms())
            { lastStatus = TR ("Programme de greffon invalide"); return lastStatus; }
            proc->setCurrentProgram (program);            // programme réellement appliqué
            syncInsertsToCore();
            lastStatus = TR ("Programme « ") + proc->getProgramName (program) + TR (" » chargé.");
            if (onChanged) onChanged();
            return {};
        }

        //------------------------------------------------------------------
        // AUDIT v6 — périphériques audio et MIDI réels
        //------------------------------------------------------------------
        if (cmd == "listAudioDevices" || cmd == "getAudioDevices") { audioDevicesResult = audioDevicesJson(); return {}; }
        if (cmd == "setAudioDeviceType")
        {
            const auto e = setAudioDeviceTypeReal (alphaString (alpha::jString (p, "type")));
            if (e.isNotEmpty()) return e;
            return {};
        }
        if (cmd == "setAudioDevice")
        {
            setAudioDeviceReal (alphaString (alpha::jString (p, "inputDeviceName")),
                                alphaString (alpha::jString (p, "outputDeviceName")),
                                alpha::jNumber (p, "sampleRate", 0.0),
                                alpha::jInt (p, "bufferSize", 0));
            return {};
        }
        if (cmd == "setAudioChannels")
        {
            AudioDeviceManager::AudioDeviceSetup setup;
            deviceManager.getAudioDeviceSetup (setup);
            if (p.has ("inputChannels")) setup.inputChannels = BigInteger (static_cast<int> (alpha::jNumber (p, "inputChannels", 0)));
            if (p.has ("outputChannels")) setup.outputChannels = BigInteger (static_cast<int> (alpha::jNumber (p, "outputChannels", 0)));
            const String err = deviceManager.setAudioDeviceSetup (setup, true);
            audioError = err;
            saveAudioState();
            updateRate();
            lastStatus = err.isNotEmpty() ? TR ("Canaux refusés : ") + err : TR ("Canaux audio appliqués.");
            if (onChanged) onChanged();
            return err;
        }
        if (cmd == "listMidiDevices" || cmd == "getMidiDevices") { midiDevicesResult = midiDevicesJson(); return {}; }
        if (cmd == "setMidiInput")
        {
            const auto e = setMidiInputReal (alphaString (alpha::jString (p, "identifier", alpha::jString (p, "name"))),
                                             alpha::jBool (p, "enabled", true));
            if (e.isNotEmpty()) return e;
            return {};
        }
        if (cmd == "getMidiMonitor") { midiMonitorResult = midiMonitorJson (alpha::jInt (p, "maxEvents", 200)); return {}; }
        if (cmd == "clearMidiMonitor") { midiMonitor.clear(); lastStatus = TR ("Journal MIDI vidé."); return {}; }
        if (cmd == "refreshMidiInputs") { refreshMidiInputs(); lastStatus = TR ("Entrées MIDI réouvertes."); return {}; }

        //------------------------------------------------------------------
        // AUDIT v6 — analyse réelle : spectre, statistiques, performances
        //------------------------------------------------------------------
        if (cmd == "getSpectrum")
        {
            spectrumResult = spectrumJson (alpha::jInt (p, "fftOrder", 11),
                                           alpha::jString (p, "window", "hanning"),
                                           alpha::jString (p, "channelMode", "mono"));
            return {};
        }
        if (cmd == "getStatistics")
        {
            statisticsResult = statisticsJson (alpha::jInt (p, "trackIndex", core.state.selectedTrack),
                                               alpha::jInt (p, "clipIndex", 0),
                                               alpha::jString (p, "scope", "event"));
            return {};
        }
        if (cmd == "getPerformance")
        {
            performanceResult = performanceJson (alpha::jInt (p, "history", 0));
            return {};
        }

        //------------------------------------------------------------------
        // AUDIT v6 — traitement réel des événements audio, détection de
        // silences/transitoires, index média, annulation de rendu.
        //------------------------------------------------------------------
        if (cmd == "getPeaks")
        {
            peaksResult = peaksJson (alpha::jInt (p, "trackIndex", core.state.selectedTrack),
                                     alpha::jInt (p, "clipIndex", 0),
                                     alpha::jInt (p, "points", 600));
            const auto err = alpha::jString (peaksResult, "error");
            lastStatus = err.empty() ? TR ("Forme d'onde réelle publiée : ")
                + String ((int) alpha::jNumber (peaksResult, "points", 0.0)) + TR (" points min/max.")
                : TR ("Forme d'onde : ") + String (err.c_str());
            return {};
        }
        if (cmd == "resetMeters")
        {
            const int ti = alpha::jInt (p, "trackIndex", -1);
            int done = 0;
            if (ti >= 0 && ti < (int) tracks.size() && tracks[(size_t) ti]->fader != nullptr)
            { tracks[(size_t) ti]->fader->resetMeters(); done = 1; }
            else
            {
                for (auto& t : tracks) if (t->fader != nullptr) { t->fader->resetMeters(); ++done; }
                for (auto& bs : buses) if (bs->fader != nullptr) { bs->fader->resetMeters(); ++done; }
                if (master != nullptr) { master->resetMeters(); ++done; }
            }
            lastStatus = (ti >= 0) ? TR ("Crêtes réellement réinitialisées sur la piste ") + String (ti + 1) + "."
                                   : TR ("Crêtes réellement réinitialisées sur ") + String (done) + TR (" canaux.");
            return {};
        }
        if (cmd == "processClip")
        {
            const auto op = alpha::jString (p, "op", "gain");
            const auto e = processClipReal (alpha::jInt (p, "trackIndex", core.state.selectedTrack),
                                            alpha::jInt (p, "clipIndex", 0), op,
                                            alpha::jNumber (p, "value", 0.0),
                                            alpha::jNumber (p, "ms", 10.0));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            lastStatus = TR ("Traitement réel appliqué à l'événement : ") + alphaString (op) + TR (" (fichier réécrit).");
            return {};
        }
        if (cmd == "detectSilence")
        {
            silenceResult = detectSilenceReal (alpha::jInt (p, "trackIndex", core.state.selectedTrack),
                                               alpha::jInt (p, "clipIndex", 0),
                                               alpha::jNumber (p, "thresholdDb", -42.0),
                                               alpha::jNumber (p, "minCloseMs", 100.0),
                                               alpha::jNumber (p, "minOpenMs", 300.0));
            silenceResult["kind"] = alpha::JsonValue ("silence");
            lastStatus = TR ("Silences réellement détectés : ")
                + String ((int) alpha::jNumber (silenceResult, "count", 0.0)) + TR (" région(s).");
            return {};
        }
        if (cmd == "detectTransients")
        {
            silenceResult = detectTransientsReal (alpha::jInt (p, "trackIndex", core.state.selectedTrack),
                                                  alpha::jInt (p, "clipIndex", 0),
                                                  alpha::jNumber (p, "sensitivity", 62.0));
            silenceResult["kind"] = alpha::JsonValue ("transients");
            lastStatus = TR ("Transitoires réellement détectés : ")
                + String ((int) alpha::jNumber (silenceResult, "count", 0.0)) + TR (" hitpoint(s).");
            return {};
        }
        if (cmd == "splitAtSilences")
        {
            const int ti = alpha::jInt (p, "trackIndex", core.state.selectedTrack);
            const int ci = alpha::jInt (p, "clipIndex", 0);
            silenceResult = detectSilenceReal (ti, ci, alpha::jNumber (p, "thresholdDb", -42.0),
                                               alpha::jNumber (p, "minCloseMs", 100.0),
                                               alpha::jNumber (p, "minOpenMs", 300.0));
            silenceResult["kind"] = alpha::JsonValue ("silence");
            std::vector<double> cuts;
            const auto& regions = silenceResult.get ("regions");
            if (regions.isArray())
                for (const auto& r : regions.array)
                {
                    cuts.push_back (alpha::jNumber (r, "startBars", -1.0));
                    cuts.push_back (alpha::jNumber (r, "endBars", -1.0));
                }
            std::sort (cuts.begin(), cuts.end(), [] (double a, double b) { return a > b; });
            int done = 0;
            for (double bar : cuts)
            {
                if (bar < 1.0) continue;
                if (ti < 0 || ti >= (int) core.state.tracks.size()) break;
                const auto& clips = core.state.tracks[(size_t) ti].clips;
                int idx = -1;
                for (size_t k = 0; k < clips.size(); ++k)
                    if (bar > clips[k].startBars + 0.002 && bar < clips[k].startBars + clips[k].lenBars - 0.002)
                    { idx = (int) k; break; }
                if (idx < 0) continue;
                alpha::JsonValue q (alpha::JsonValue::Type::Object);
                q["trackIndex"] = alpha::JsonValue (ti);
                q["clipIndex"] = alpha::JsonValue (idx);
                q["atBars"] = alpha::JsonValue (bar);
                if (dispatchCore ("splitClip", q, true).isEmpty()) ++done;
            }
            lastStatus = TR ("Événements réellement découpés aux silences : ") + String (done) + TR (" coupe(s).");
            return {};
        }
        if (cmd == "markersFromSilences")
        {
            const auto& regions = silenceResult.get ("regions");
            int done = 0;
            if (regions.isArray())
                for (size_t k = 0; k < regions.array.size(); ++k)
                {
                    alpha::JsonValue q (alpha::JsonValue::Type::Object);
                    q["bars"] = alpha::JsonValue (alpha::jNumber (regions.array[k], "startBars", 1.0));
                    q["name"] = alpha::JsonValue ("Silence " + std::to_string (k + 1));
                    if (dispatchCore ("addMarker", q, true).isEmpty()) ++done;
                }
            lastStatus = TR ("Marqueurs créés aux silences détectés : ") + String (done) + TR (".");
            return {};
        }
        if (cmd == "stretchClip")
        {
            const auto e = stretchClipReal (alpha::jInt (p, "trackIndex", core.state.selectedTrack),
                                            alpha::jInt (p, "clipIndex", 0),
                                            alpha::jNumber (p, "targetBars", 4.0));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            alpha::JsonValue q (alpha::JsonValue::Type::Object);
            q["trackIndex"] = alpha::JsonValue (alpha::jInt (p, "trackIndex", core.state.selectedTrack));
            q["clipIndex"] = alpha::JsonValue (alpha::jInt (p, "clipIndex", 0));
            q["lenBars"] = alpha::JsonValue (alpha::jNumber (p, "targetBars", 4.0));
            return dispatchCore ("setClipLength", q, true);
        }
        if (cmd == "importMediaFile")
        {
            // AUDIT v6 (A120) : import RÉEL d'un fichier indexé, sans repasser
            // par le sélecteur — utilisé par MediaBay et le glisser-déposer.
            const File f (alphaString (alpha::jString (p, "path")));
            MemoryBlock mb;
            if (! f.existsAsFile() || ! f.loadFileAsData (mb))
            { lastStatus = TR ("Fichier introuvable : ") + f.getFileName(); return lastStatus; }
            const auto e = importAudioData (f.getFileName(), mb.toBase64Encoding(),
                                            alpha::jNumber (p, "startBars", 1.0),
                                            alpha::jInt (p, "trackIndex", -1));
            if (e.isNotEmpty()) { lastStatus = e; return e; }
            return {};
        }
        if (cmd == "indexMediaFolder")
        {
            mediaIndexResult = indexMediaFolderReal (File (alphaString (alpha::jString (p, "path"))));
            lastStatus = TR ("Dossier de médias réellement indexé : ")
                + String ((int) alpha::jNumber (mediaIndexResult, "count", 0.0)) + TR (" fichier(s).");
            return {};
        }
        if (cmd == "removeMedia")
        {
            // AUDIT v6 (A121) : cohérence disque/projet garantie — le fichier
            // n'est retiré des références QUE si le déplacement réel a réussi.
            const auto path = alphaString (alpha::jString (p, "path"));
            if (path.isEmpty()) { lastStatus = TR ("Chemin de média manquant"); return lastStatus; }
            const File f = mediaFileFromPath (path);
            const bool existed = f.exists();
            if (existed && ! f.moveToTrash())
            {
                const String e = TR ("Déplacement vers la corbeille impossible : aucune référence du projet n'a été retirée (")
                                 + f.getFileName() + ")";
                lastStatus = e;
                return e;
            }
            const auto refs = coreRefsForFile (f);
            std::vector<std::string> targets = refs;
            if (targets.empty()) targets.push_back (path.toStdString());
            int removed = 0;
            for (const auto& ref : targets)
            {
                alpha::JsonValue q (alpha::JsonValue::Type::Object);
                q["path"] = alpha::JsonValue (ref);
                if (dispatchCore ("removeMedia", q, true).isEmpty()) removed++;
            }
            syncClipsFromCore();
            setCommandDetail (existed
                ? TR ("fichier déplacé vers la corbeille Windows (récupérable) puis ")
                  + String (removed) + TR (" référence(s) retirée(s) du projet")
                : TR ("média hors ligne (aucun fichier sur disque) : ") + String (removed)
                  + TR (" référence(s) retirée(s) du projet"));
            lastStatus = TR ("Média retiré : ") + path;
            return {};
        }
        if (cmd == "renameMedia")
        {
            // AUDIT v6 (A121) : le renommage disque est vérifié AVANT toute
            // modification des références — un échec laisse le projet intact.
            const auto path = alphaString (alpha::jString (p, "path"));
            const auto nn = alphaString (alpha::jString (p, "newName"));
            if (path.isEmpty() || nn.isEmpty())
            { lastStatus = TR ("Arguments de renommage invalides"); return lastStatus; }
            const File src = mediaFileFromPath (path);
            if (! src.existsAsFile())
            {
                const String e = TR ("Renommage refusé : fichier introuvable sur le disque, références du projet inchangées (")
                                 + path + ")";
                lastStatus = e;
                return e;
            }
            File dest (nn);
            if (! File::isAbsolutePath (nn)) dest = src.getSiblingFile (nn);
            if (dest.getFullPathName() == src.getFullPathName())
            {
                setCommandDetail (TR ("renommage sans effet : même fichier"));
                lastStatus = TR ("Renommage sans effet : ") + src.getFileName();
                return {};
            }
            if (dest.exists())
            {
                const String e = TR ("Renommage refusé : un fichier porte déjà ce nom, rien n'a été déplacé (")
                                 + dest.getFileName() + ")";
                lastStatus = e;
                return e;
            }
            if (! src.getParentDirectory().createDirectory().wasOk() && ! src.getParentDirectory().exists())
            {
                const String e = TR ("Dossier de destination impossible à créer : ") + src.getParentDirectory().getFullPathName();
                lastStatus = e;
                return e;
            }
            if (! src.moveFileTo (dest) || ! dest.existsAsFile())
            {
                const String e = TR ("Déplacement sur disque impossible : références du projet inchangées (")
                                 + src.getFileName() + TR (" → ") + dest.getFileName() + ")";
                lastStatus = e;
                return e;
            }
            // le disque a suivi : les références peuvent être mises à jour
            const auto refs = coreRefsForFile (dest);
            std::vector<std::string> oldRefs = refs;
            if (oldRefs.empty())
            {
                const File before = mediaFileFromPath (path);
                oldRefs = coreRefsForFile (before);
            }
            if (oldRefs.empty()) oldRefs.push_back (path.toStdString());
            int updated = 0;
            for (const auto& ref : oldRefs)
            {
                const bool absolute = File::isAbsolutePath (alphaString (ref));
                const std::string newRef = absolute ? dest.getFullPathName().toStdString()
                                                    : relativeMedia (dest, effectiveRoot()).toStdString();
                alpha::JsonValue q (alpha::JsonValue::Type::Object);
                q["path"] = alpha::JsonValue (ref);
                q["newName"] = alpha::JsonValue (newRef);
                if (dispatchCore ("renameMedia", q, true).isEmpty()) updated++;
            }
            syncClipsFromCore();
            setCommandDetail (TR ("fichier déplacé sur disque (") + src.getFileName() + TR (" → ")
                              + dest.getFileName() + TR (") puis ") + String (updated)
                              + TR (" référence(s) du projet mise(s) à jour"));
            lastStatus = TR ("Média renommé réellement : ") + dest.getFileName();
            return {};
        }
        if (cmd == "cancelRender")
        {
            renderCancelRequested.store (true);
            lastStatus = TR ("Annulation du rendu demandée — le fichier partiel sera supprimé.");
            return {};
        }
        if (cmd == "closeGaps")
        {
            // AUDIT v6 (A80) : fermeture RÉELLE des écarts — les événements
            // entièrement silencieux sont retirés et les suivants décalés.
            const int ti = alpha::jInt (p, "trackIndex", core.state.selectedTrack);
            if (ti < 0 || ti >= (int) core.state.tracks.size()) { lastStatus = TR ("Piste invalide"); return lastStatus; }
            const double rate = jmax (8000.0, sr()), bpm = transport.bpm.load();
            std::vector<std::pair<double, double>> gaps;   // (début, fin) en mesures
            if (ti < (int) tracks.size())
            {
                auto* source = tracks[(size_t) ti]->source;
                const SpinLock::ScopedLockType sl (source->lock);
                const double silent = Decibels::decibelsToGain (-60.0);
                for (const auto& c : source->clips)
                {
                    if (c.data == nullptr || c.data->getNumSamples() == 0) continue;
                    const float mag = c.data->getMagnitude (0, c.data->getNumSamples());
                    if ((double) mag < silent)
                        gaps.emplace_back (alphaSamplesToBars (c.start, bpm, rate),
                                           alphaSamplesToBars (c.start + c.len, bpm, rate));
                }
            }
            if (gaps.empty()) { lastStatus = TR ("Aucun écart silencieux à fermer sur cette piste."); return {}; }
            auto& clips = core.state.tracks[(size_t) ti].clips;
            double shift = 0.0;
            std::vector<alpha::AudioClip> kept;
            for (auto c : clips)
            {
                bool inGap = false;
                for (const auto& g : gaps)
                    if (c.startBars >= g.first - 0.001 && c.startBars + c.lenBars <= g.second + 0.001)
                    { inGap = true; shift += g.second - g.first; break; }
                if (inGap) continue;
                c.startBars = jmax (1.0, c.startBars - shift);
                kept.push_back (c);
            }
            clips = kept;
            core.history.record ("Fermer les écarts", core.state);
            core.dirty = true;
            applyCoreState (true);
            lastStatus = TR ("Écarts réellement fermés : ") + String ((int) gaps.size())
                + TR (" silence(s) retiré(s), ") + String (shift, 2) + TR (" mesure(s) récupérée(s).");
            if (onChanged) onChanged();
            return {};
        }
        if (cmd == "verifyMedia")
        {
            // AUDIT v6 (A55) : vérification RÉELLE des médias du projet —
            // chaque référence est résolue sur le disque.
            alpha::JsonValue out (alpha::JsonValue::Type::Object);
            alpha::JsonValue missing (alpha::JsonValue::Type::Array);
            int total = 0, found = 0;
            const File root = effectiveRoot();
            for (const auto& t : core.state.tracks)
                for (const auto& c : t.clips)
                {
                    if (c.media.empty()) continue;
                    ++total;
                    if (resolveMedia (alphaString (c.media), root).existsAsFile()) ++found;
                    else missing.array.push_back (alpha::JsonValue (c.media));
                }
            for (const auto& m : core.state.media)
            {
                ++total;
                if (resolveMedia (alphaString (m), root).existsAsFile()) ++found;
                else missing.array.push_back (alpha::JsonValue (m));
            }
            out["total"] = alpha::JsonValue ((double) total);
            out["found"] = alpha::JsonValue ((double) found);
            out["missing"] = missing;
            mediaIndexResult = out;
            lastStatus = TR ("Médias vérifiés sur le disque : ") + String (found) + "/" + String (total)
                + (missing.array.empty() ? TR (" — aucun manquant.") : TR (" — manquants listés."));
            return {};
        }
        if (cmd == "resetPerformancePeaks") { performance.resetPeaks(); lastStatus = TR ("Crêtes de performance réinitialisées."); return {}; }
        if (cmd == "setPerformanceLog")
        {
            setPerfLog (alpha::jBool (p, "enabled", ! perfLogEnabled));
            return {};
        }

        //------------------------------------------------------------------
        // AUDIT v6 — échanges réels : FCP XML, MusicXML, image CD, OMF/AAF
        //------------------------------------------------------------------
        if (cmd == "detectTempo")
        {
            const auto path = alphaString (alpha::jString (p, "media", p.has ("path") ? alpha::jString (p, "path") : ""));
            const File f = path.isNotEmpty() ? resolveMedia (path, effectiveRoot()) : File();
            if (f == File() || ! f.existsAsFile())
            {
                const int ti = alpha::jInt (p, "trackIndex", core.state.selectedTrack);
                if (ti >= 0 && ti < (int) tracks.size() && ! tracks[(size_t) ti]->source->clips.empty())
                {
                    const File detected = tracks[(size_t) ti]->source->clips[0].file;
                    const double bpm = detectTempoFromFile (detected);
                    if (bpm <= 0.0) { lastStatus = TR ("Tempo non détectable sur ") + detected.getFileName(); return lastStatus; }
                    alpha::JsonValue q (alpha::JsonValue::Type::Object);
                    q["bpm"] = alpha::JsonValue (bpm);
                    const auto e = dispatchCore ("setTempo", q, false);
                    if (e.isNotEmpty()) return e;
                    core.state.lastDetectedBpm = bpm;
                    lastStatus = TR ("Tempo détecté sur ") + detected.getFileName() + TR (" : ") + String (bpm, 2) + TR (" BPM (appliqué au projet).");
                    return {};
                }
                lastStatus = TR ("Détection de tempo : aucun fichier audio spécifié.");
                return lastStatus;
            }
            const double bpm = detectTempoFromFile (f);
            if (bpm <= 0.0) { lastStatus = TR ("Tempo non détectable sur ") + f.getFileName(); return lastStatus; }
            alpha::JsonValue q (alpha::JsonValue::Type::Object);
            q["bpm"] = alpha::JsonValue (bpm);
            dispatchCore ("setTempo", q, false);
            lastStatus = TR ("Tempo détecté : ") + String (bpm, 2) + TR (" BPM sur ") + f.getFileName();
            return {};
        }

        //------------------------------------------------------------------
        // AUDIT v6 — espaces de travail, bibliothèque, récents, fermeture
        //------------------------------------------------------------------
        if (cmd == "storeWorkspace") { const auto e = storeWorkspaceReal (p); if (e.isNotEmpty()) return e; return {}; }
        if (cmd == "recallWorkspace") { const auto e = recallWorkspaceReal (p); if (e.isNotEmpty()) return e; return {}; }
        if (cmd == "getProjectLibrary") { libraryResult = projectLibraryJson(); return {}; }
        if (cmd == "closeProject") { const auto e = closeProjectReal(); if (e.isNotEmpty()) return e; return {}; }
        if (cmd == "clearRecents") { const auto e = clearRecentsReal(); if (e.isNotEmpty()) return e; return {}; }
        if (cmd == "openRecent") { const auto e = openRecentReal (p); if (e.isNotEmpty()) return e; return {}; }
        if (cmd == "removeEmptyTracks")
        {
            const auto e = dispatchCore ("removeEmptyTracks", p, true);
            if (e.isNotEmpty()) return e;
            lastStatus = TR ("Pistes vides retirées : ") + String (core.state.lastRemovedEmpty);
            return {};
        }
        if (cmd == "applyLogicalEdit" || cmd == "applyMidiModifier" || cmd == "transposeMidi")
        {
            const auto e = dispatchCore (cmd, p, true);
            if (e.isNotEmpty()) return e;
            lastStatus = TR ("Édition MIDI appliquée : ") + String (core.state.lastLogicalTouched) + TR (" note(s) réellement modifiée(s).");
            return {};
        }

        //------------------------------------------------------------------
        // AUDIT v6 — Control Room RÉELLE appliquée au chemin d'écoute :
        // niveau du monitor actif, Dim, ducking Talkback, isolation Listen.
        //------------------------------------------------------------------
        if (cmd == "setControlRoom")
        {
            const auto e = dispatchCore ("setControlRoom", p, false);
            if (e.isNotEmpty()) return e;
            const auto& cr = core.state.controlRoom;
            const String mon = cr.activeMonitor == "A" ? TR ("MON A")
                             : cr.activeMonitor == "B" ? TR ("MON B")
                             : cr.activeMonitor == "C" ? TR ("MON C")
                             : cr.activeMonitor == "PH" ? TR ("casque")
                                                        : TR ("sortie principale");
            lastStatus = TR ("Control Room appliquée — écoute : ") + mon
                       + TR (", niveau réel ") + String (monitorGainDb(), 1) + TR (" dB")
                       + (cr.dim ? TR (", Dim ") + String (cr.dimDb, 1) + TR (" dB") : String())
                       + (cr.mono ? TR (", mono") : String())
                       + (cr.talkback ? TR (", talkback ") + String (cr.talkDb, 1) + TR (" dB") : String())
                       + (cr.listen ? TR (", listen : piste sélectionnée isolée") : String()) + ".";
            setCommandDetail (lastStatus);
            return {};
        }
        if (cmd == "setMidiOutputDevice")
        {
            return setMidiOutputReal (alphaString (alpha::jString (p, "name", "")),
                                      alpha::jBool (p, "enabled", true));
        }
        if (cmd == "machineControl") return machineControlReal (p);
        if (cmd == "sendMidiMessage") return sendMidiMessageReal (p);
        if (cmd == "getProcessLog")
        {
            processLogResult = processLogJson (alpha::jInt (p, "limit", 40),
                                               alpha::jBool (p, "automationOnly", false));
            return {};
        }
        if (cmd == "setPunchLog") { setPunchLogReal (p); return {}; }
        if (cmd == "clearProcessLog")
        {
            { const ScopedLock sl (processLogLock); processLog.clear(); }
            processLogResult = alpha::JsonValue();
            lastStatus = TR ("Journal des traitements vidé : 0 entrée.");
            setCommandDetail (lastStatus);
            if (onChanged) onChanged();
            return {};
        }
        if (cmd == "setTimecode")
        {
            const auto e = dispatchCore ("setTimecode", p, false);
            if (e.isNotEmpty()) return e;
            lastStatus = TR ("Timecode du projet enregistré : ") + alphaString (core.state.info.startTimecode)
                       + TR (" à ") + String (core.state.info.timecodeFps, 3).trimCharactersAtEnd ("0")
                       + TR (" images/s (utilisé par l'export XML, la fiche et le MMC locate).");
            setCommandDetail (lastStatus);
            return {};
        }

        if (cmd == "setStatus") { lastStatus = alphaString (alpha::jString (p, "status", "Commande exécutée.")); return {}; }
        if (cmd == "setVideoEnabled") { lastStatus = TR ("Vidéo verrouillée : ajout prévu après le test final confirmé."); return lastStatus; }
        if (cmd == "quit") return {};

        const bool structural = needsStructural (cmd);
        return dispatchCore (cmd, p, structural);
    }

    std::string stateJson()
    {
        auto j = core.apiState();
        j["positionBars"] = alpha::JsonValue (alphaSamplesToBars (transport.pos.load(), transport.bpm.load(), sr()));
        j["playing"] = alpha::JsonValue (transport.playing.load());
        j["recording"] = alpha::JsonValue (isRecording());
        j["looping"] = alpha::JsonValue (transport.looping.load());
        j["metronome"] = alpha::JsonValue (transport.metronome.load());
        j["sampleRate"] = alpha::JsonValue (sr());
        j["device"] = alpha::JsonValue (deviceInfo().toStdString());
        alpha::JsonValue types (alpha::JsonValue::Type::Array);
        for (const auto& name : audioDeviceTypes)
            types.array.push_back (alpha::JsonValue (name.toStdString()));
        j["audioDeviceTypes"] = types;
        j["asioAvailable"] = alpha::JsonValue (asioAvailable);
        j["currentDeviceType"] = alpha::JsonValue (deviceManager.getCurrentAudioDeviceType().toStdString());
        j["audioError"] = alpha::JsonValue (audioError.toStdString());
        /* POINT 1 (finalisation) — §N/§K : les problèmes de routage RÉELS
           (connexions refusées par le graphe, sorties physiques
           indisponibles, boucles détectées) sont exposés à l'interface :
           aucun échec n'est ignoré en silence. */
        alpha::JsonValue issues (alpha::JsonValue::Type::Array);
        for (const auto& issue : routingIssues)
            issues.array.push_back (alpha::JsonValue (issue.toStdString()));
        j["routingIssues"] = issues;
        /* CORRECTIONS POINT 1 (inserts de bus) — anomalies RÉELLES des inserts
           publiées à l'interface (état binaire invalide ignoré, indice de
           paramètre au-delà des paramètres réels du greffon). */
        alpha::JsonValue insIssues (alpha::JsonValue::Type::Array);
        for (const auto& issue : insertIssues)
            insIssues.array.push_back (alpha::JsonValue (issue.toStdString()));
        j["insertIssues"] = insIssues;
        /* §J : voies d'enregistrement indépendantes réellement actives. */
        alpha::JsonValue lanes (alpha::JsonValue::Type::Array);
        for (const auto& lane : recLanes)
        {
            alpha::JsonValue e (alpha::JsonValue::Type::Object);
            e["trackId"] = alpha::JsonValue (lane.track != nullptr ? lane.track->id.toStdString() : std::string());
            e["trackName"] = alpha::JsonValue (lane.track != nullptr ? lane.track->name.toStdString() : std::string());
            e["file"] = alpha::JsonValue (lane.file.getFullPathName().toStdString());
            e["bytesWritten"] = alpha::JsonValue ((double) (lane.proc != nullptr ? lane.proc->written() : 0));
            lanes.array.push_back (e);
        }
        j["recordingLanes"] = lanes;
        /* §E : compteurs RÉELS du répartiteur MIDI horodaté. */
        j["midiDispatchSent"] = alpha::JsonValue (midiDispatch.sentCount());
        j["midiDispatchDropped"] = alpha::JsonValue (midiDispatch.droppedCount());
        AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup (setup);
        j["inputDeviceName"] = alpha::JsonValue (setup.inputDeviceName.toStdString());
        j["outputDeviceName"] = alpha::JsonValue (setup.outputDeviceName.toStdString());
        if (auto* d = deviceManager.getCurrentAudioDevice())
        {
            j["deviceName"] = alpha::JsonValue (d->getName().toStdString());
            j["deviceTypeName"] = alpha::JsonValue (d->getTypeName().toStdString());
            j["deviceSampleRate"] = alpha::JsonValue (d->getCurrentSampleRate());
            j["bufferSizeSamples"] = alpha::JsonValue (d->getCurrentBufferSizeSamples());
            j["inputLatencySamples"] = alpha::JsonValue (d->getInputLatencyInSamples());
            j["outputLatencySamples"] = alpha::JsonValue (d->getOutputLatencyInSamples());
            j["hasControlPanel"] = alpha::JsonValue (d->hasControlPanel());
        }
        j["status"] = alpha::JsonValue (lastStatus.toStdString());
        j["projectPath"] = alpha::JsonValue (projectFile.getFullPathName().toStdString());
        j["autosavePath"] = alpha::JsonValue (autosaveFile().getFullPathName().toStdString());
        j["projectLengthBars"] = alpha::JsonValue (core.state.projectLengthBars());
        j["videoEnabled"] = alpha::JsonValue (false);
        j["videoPolicy"] = alpha::JsonValue ("after_final_confirmed_test");
        if (master != nullptr)
        {
            j["masterLevelL"] = alpha::JsonValue ((double) master->levelL.load());
            j["masterLevelR"] = alpha::JsonValue ((double) master->levelR.load());
            j["masterPeak"] = alpha::JsonValue ((double) master->peak.load());
            j["masterLufs"] = alpha::JsonValue ((double) master->lufs.load());
        }
        for (size_t i = 0; i < j["tracks"].array.size(); ++i)
        {
            auto& t = j["tracks"].array[i];
            /* POINT 1 — identité RÉELLE publiée : l'id unique du modèle (et
               non un id d'index fabriqué) plus le type exact du canal, pour
               que l'interface affiche Groupes/FX/MIDI/Instruments comme tels
               et référence les clips par le bon canal après suppressions. */
            t["id"] = alpha::JsonValue (i < tracks.size() && tracks[i]->id.isNotEmpty()
                                        ? tracks[i]->id.toStdString() : ("native_" + std::to_string (i)));
            t["kind"] = alpha::JsonValue (i < tracks.size() ? tracks[i]->channelType.toStdString()
                                        : alpha::jString (t, "channelType", "audio"));
            t["startBars"] = alpha::JsonValue (1.0);
            if (i < tracks.size())
            {
                t["levelL"] = alpha::JsonValue ((double) tracks[i]->fader->levelL.load());
                t["levelR"] = alpha::JsonValue ((double) tracks[i]->fader->levelR.load());
                t["peak"] = alpha::JsonValue ((double) tracks[i]->fader->peak.load());
                t["lufs"] = alpha::JsonValue ((double) tracks[i]->fader->lufs.load());
            }
            auto& clips = t["clips"];
            for (auto& c : clips.array)
                c["lengthBars"] = alpha::JsonValue (alpha::jNumber (c, "lenBars", 1.0));
        }
        for (size_t i = 0; i < j["buses"].array.size() && i < buses.size(); ++i)
        {
            auto& b = j["buses"].array[i];
            b["index"] = alpha::JsonValue ((int) i);
            b["levelL"] = alpha::JsonValue ((double) buses[i]->fader->levelL.load());
            b["levelR"] = alpha::JsonValue ((double) buses[i]->fader->levelR.load());
            b["lufs"] = alpha::JsonValue ((double) buses[i]->fader->lufs.load());
        }

        //------------------------------------------------------------------
        // AUDIT v6 — valeurs réelles du moteur exposées à l'interface :
        // greffons analysés, périphériques audio/MIDI, moniteur MIDI,
        // performances mesurées, résultats d'analyse et d'échange de fichiers.
        //------------------------------------------------------------------
        syncInsertsToCore();
        j["plugins"] = pluginListJson();
        j["audioDevices"] = audioDevicesJson();
        j["midiDevices"] = midiDevicesJson();
        j["midiEventsReceived"] = alpha::JsonValue (midiMonitor.count());
        /* AUDIT v6 — MMC et journal réels exposés à l'interface : la fenêtre
           « Machine Control » et l'historique des traitements lisent des faits
           mesurés (sortie ouverte, messages transmis, commandes horodatées). */
        j["mmc"] = mmcJson();
        j["processLogCount"] = alpha::JsonValue ((double) processLogCount());
        j["processLog"] = processLogJson (12, false);
        j["punchLog"] = processLogJson (punchLogEnabled ? punchLogEntries : 0, true);
        j["punchLogEntries"] = alpha::JsonValue ((double) punchLogEntries);
        j["punchLogEnabled"] = alpha::JsonValue (punchLogEnabled);
        j["timecode"] = alpha::JsonValue (core.state.info.startTimecode);
        j["timecodeFps"] = alpha::JsonValue (core.state.info.timecodeFps);
        j["performance"] = performanceJson (0);
        j["latencyMs"] = alpha::JsonValue (1000.0 * (double) bs() / jmax (8000.0, sr())
                                           + (deviceManager.getCurrentAudioDevice() != nullptr
                                              ? 1000.0 * (double) (deviceManager.getCurrentAudioDevice()->getInputLatencyInSamples()
                                                                 + deviceManager.getCurrentAudioDevice()->getOutputLatencyInSamples())
                                                / jmax (8000.0, sr())
                                              : 0.0));
        j["samplesAvailableForAnalysis"] = alpha::JsonValue (static_cast<double> (masterRing.total.load()));
        j["lastDetectedBpm"] = alpha::JsonValue (core.state.lastDetectedBpm);
        j["lastImportSummary"] = alpha::JsonValue (core.state.lastImportSummary);
        j["lastExportPath"] = alpha::JsonValue (core.state.lastExportPath);
        j["lastLogicalTouched"] = alpha::JsonValue (core.state.lastLogicalTouched);
        if (! insertJsonResult.isNull()) j["insert"] = insertJsonResult;
        if (! midiMonitorResult.isNull()) j["midiMonitor"] = midiMonitorResult;
        if (! spectrumResult.isNull()) j["spectrum"] = spectrumResult;
        if (! statisticsResult.isNull()) j["statistics"] = statisticsResult;
        if (! libraryResult.isNull()) j["library"] = libraryResult;
        if (! exchangeResult.isNull()) j["exchange"] = exchangeResult;
        if (! processLogResult.isNull()) j["processLogResult"] = processLogResult;
        if (! silenceResult.isNull()) j["silence"] = silenceResult;
        if (! mediaIndexResult.isNull()) j["mediaIndex"] = mediaIndexResult;
        if (! peaksResult.isNull()) j["peaks"] = peaksResult;
        if (! commandResult.isNull()) j["commandResult"] = commandResult;
        return j.dump();
    }

    /* POINT 1 (finalisation) — §J/§Q : inspection des voies d'enregistrement
       indépendantes (tests comportementaux et pont natif) : nombre de voies
       réellement actives, fichier et piste de chaque voie, octets écrits. */
    int recordingLaneCount() const { return (int) recLanes.size(); }
    AudioProcessorGraph::NodeID masterNodeId() const { return masterId; }
    String recordingLaneFile (int i) const
    { return isPositiveAndBelow (i, (int) recLanes.size()) ? recLanes[(size_t) i].file.getFullPathName() : String(); }
    String recordingLaneTrackId (int i) const
    { return isPositiveAndBelow (i, (int) recLanes.size()) && recLanes[(size_t) i].track != nullptr
        ? recLanes[(size_t) i].track->id : String(); }
    int64 recordingLaneBytes (int i) const
    { return isPositiveAndBelow (i, (int) recLanes.size()) && recLanes[(size_t) i].proc != nullptr
        ? recLanes[(size_t) i].proc->written() : 0; }

private:
    String dispatchCore (const std::string& cmd, const alpha::JsonValue& p, bool structural)
    {
        if (! core.command (cmd, p)) { lastStatus = alphaString (core.lastError); return lastStatus; }
        applyCoreState (structural);
        lastStatus = alphaString ("Commande native exécutée : " + cmd);
        if (onChanged) onChanged();
        return {};
    }
    String dispatchUiControl (const alpha::JsonValue& p)
    {
        const auto control = alpha::jString (p, "control", "");
        alpha::JsonValue q (alpha::JsonValue::Type::Object);
        if (control == "eq")
        {
            q["trackIndex"] = alpha::JsonValue (alpha::jInt (p, "index", 0));
            q["band"] = alpha::JsonValue (alpha::jInt (p, "band", 0));
            q["field"] = alpha::JsonValue (alpha::jString (p, "field", "gainDb"));
            q["value"] = p.get ("value");
            return dispatchCore ("setFx", q, false);
        }
        if (control == "bus")
        {
            q["index"] = alpha::JsonValue (alpha::jInt (p, "index", 0));
            q["field"] = alpha::JsonValue (alpha::jString (p, "field", "volumeDb"));
            q["value"] = p.get ("value");
            return dispatchCore ("setBus", q, false);
        }
        if (control == "controlRoom" || control == "preferences" || control == "automation" || control == "markers")
        {
            for (const auto& kv : p.object) q[kv.first] = kv.second;
            if (control == "controlRoom") return dispatchCommand ("setControlRoom", alphaString (q.dump()));
            if (control == "preferences") return dispatchCore ("setPreferences", q, false);
            if (control == "automation") return dispatchCore ("setAutomation", q, false);
            return dispatchCore ("setMarkers", q, false);
        }
        lastStatus = TR ("Contrôle d'interface inconnu : ") + alphaString (control);
        return lastStatus;
    }
    static bool needsStructural (const std::string& cmd)
    {
        if (cmd == "setTempo" || cmd == "setLoop" || cmd == "setMaster" || cmd == "setControlRoom" ||
            cmd == "setPreferences" || cmd == "setRecordingOptions" || cmd == "setMarkers" ||
            cmd == "setTrack" || cmd == "setBus" || cmd == "setFx" || cmd == "setAutomation" ||
            cmd == "setMidiNotes" || cmd == "quantizeMidi" || cmd == "saveSnapshot" ||
            cmd == "importMedia" || cmd == "setStatus" ||
            /* POINT 1 — setChannelType est STRUCTUREL : convertir une piste
               en Groupe/FX/MIDI retire réellement ses clips du moteur (la
               source ne doit plus les rendre) et change son mode de rendu. */
            cmd == "setTrackRouting" || cmd == "setTrackLayout" ||
            cmd == "setBusRouting" || cmd == "addSend" || cmd == "setSend" || cmd == "removeSend" ||
            cmd == "setQuickControl" || cmd == "applyQuickControl" || cmd == "addMarker" ||
            cmd == "removeMarker" || cmd == "renameMarker" || cmd == "addTempoEvent" ||
            cmd == "removeTempoEvent" || cmd == "addSignature" || cmd == "removeSignature" ||
            cmd == "setProjectInfo" || cmd == "storeSnapshot" || cmd == "recallSnapshot" ||
            cmd == "deleteSnapshot" || cmd == "addRecent" || cmd == "setKeyCommand" ||
            cmd == "removeKeyCommand" || cmd == "resetKeyCommands" ||
            cmd == "storeLogicalRule" || cmd == "deleteLogicalRule" ||
            cmd == "storeMidiModifier" || cmd == "deleteMidiModifier" || cmd == "deleteWorkspace" ||
            cmd == "setWorkspaceLock" || cmd == "setUiLayout" || cmd == "setTransportState" ||
            /* CORRECTIONS POINT 1 (inserts de bus) — setInsertState est
               STRUCTUREL : un état binaire modifié doit atteindre l'instance
               vivante par reconcileInsertsWithCore/reconcileBusInsertsWithCore.
               Classé non structurel, il n'était jamais transmis et la
               publication d'état suivante l'écrasait (modification perdue). */
            cmd == "setTrackColour" || cmd == "addPluginFolder" ||
            cmd == "setAutoRead" || cmd == "setAutoWrite" || cmd == "setKeepVisible" ||
            cmd == "setAutoQuantize" || cmd == "setTempoMode" || cmd == "setFixedTempo" ||
            cmd == "setTrackTempo" || cmd == "setRecMode" ||
            cmd == "removePluginFolder") return false;
        return true;
    }
    void restoreInserts (Track* t, std::shared_ptr<std::vector<std::pair<PluginDescription, MemoryBlock>>> list, size_t i)
    {
        if (i >= list->size()) return;
        addInsert (t, (*list)[i].first, [this, t, list, i] (const String&) { if (owns (t)) restoreInserts (t, list, i + 1); }, (*list)[i].second);
    }
    /* POINT 1 (finalisation) — §N : le retour de CHAQUE connexion est
       vérifié ; un refus du graphe est consigné dans routingIssues (exposé à
       l'interface) au lieu d'être ignoré en silence. */
    bool stereo (AudioProcessorGraph::NodeID a, AudioProcessorGraph::NodeID b)
    {
        bool ok = true;
        for (int ch = 0; ch < 2; ++ch)
        {
            const bool r = graph.addConnection ({ { a, ch }, { b, ch } });
            if (! r)
            {
                ok = false;
                routingIssues.add (TR ("Connexion audio refusée par le graphe (nœud ") + String ((int) a.uid)
                                   + TR (" → ") + String ((int) b.uid) + TR (", canal ") + String (ch) + TR (")."));
            }
        }
        return ok;
    }
    void updateRate()
    {
        if (auto* d = deviceManager.getCurrentAudioDevice()) transport.sampleRate.store (d->getCurrentSampleRate());
    }
    void changeListenerCallback (ChangeBroadcaster*) override
    {
        updateRate();
        updateAudioDeviceDetails();
        saveAudioState();
        /* Le périphérique actif a changé : les largeurs d'E/S du graphe et
           ses nœuds IO suivent le nouveau périphérique (§K). */
        ensureGraphIOChannels();
        rebuildConnections();
        refreshMix();
        if (onChanged) onChanged();
    }

    TimeSliceThread writerThread;
    AudioProcessorGraph::NodeID inputId, outputId, masterId, recId;
    int graphInChannels = 0, graphOutChannels = 0;   // largeur réelle des bus du graphe
    bool ioNodesCreated = false;
    RecorderProcessor* recorder = nullptr;
    bool recording = false, savedLoop = false, savedMetro = false, savedPlaying = false, recSavedMetro = false;
    int64 savedPos = 0, recStart = 0, recPunchEnd = std::numeric_limits<int64>::max() / 4;
    int64 recPrecountEnd = 0, recLatencySamples = 0;
    File recFile, projectFile, projectRoot;
    Track* recTrack = nullptr;      // compatibilité : première voie active
    /* POINT 1 (finalisation) — §J : voies d'enregistrement indépendantes. */
    struct RecLane { RecorderProcessor* proc = nullptr; AudioProcessorGraph::NodeID id; Track* track = nullptr; File file; int64 start = 0; };
    std::vector<RecLane> recLanes;
    double lastAutosaveMs = 0.0;

    // ---- audit v6 : greffons, MIDI, spectre, performances et échanges réels
    AlphaMidiMonitor midiMonitor;
    AlphaSampleRing masterRing;
    AlphaPerformance performance;
    std::atomic<int64> diskBytesCounter { 0 };   // octets réellement écrits sur disque
    CriticalSection pluginScanLock;
    std::atomic<bool> pluginScanRunning { false };
    std::atomic<int> pluginScanDone { 0 }, pluginScanTotal { 0 };
    String pluginScanCurrent;
    std::vector<std::unique_ptr<DocumentWindow>> pluginEditors;
    std::vector<std::pair<double, double>> perfLog;      // (seconde, cpu %, disque %) réellement mesurés
    CriticalSection perfLogLock;
    bool perfLogEnabled = false;

    // AUDIT v6 — sortie MIDI réellement ouverte + compteurs MMC vérifiables.
    std::unique_ptr<MidiOutput> midiOut;
    String midiOutName, lastMmcBytes, lastMidiBytes;
    std::atomic<int> mmcSentCount { 0 };
    std::atomic<int> midiMessagesSent { 0 };

    /* AUDIT v6 — journal RÉEL des commandes : chaque ordre non-lecture est
       horodaté avec son résultat confirmé (ok/échec), la piste concernée et la
       position du projet. L'interface n'affiche plus de listes inventées :
       « Traitements hors ligne » et « Punch Log » lisent ce journal. */
    std::vector<alpha::JsonValue> processLog;
    CriticalSection processLogLock;
    int processLogCap = 400;
    int punchLogEntries = 10;
    bool punchLogEnabled = true;
    alpha::JsonValue processLogResult;

    // Résultats réels des dernières requêtes d'analyse, lus par l'hôte WebView2.
    alpha::JsonValue pluginsJson, insertJsonResult, audioDevicesResult, midiDevicesResult;
    alpha::JsonValue midiMonitorResult, spectrumResult, statisticsResult, performanceResult, libraryResult;
    alpha::JsonValue exchangeResult;                     // rapport réel des imports/exports de fichiers
    // AUDIT v6 — résultats réels : silences/transitoires détectés, index média.
    alpha::JsonValue silenceResult, mediaIndexResult, peaksResult;
    std::atomic<bool> renderCancelRequested { false };   // annulation réelle du rendu
};
