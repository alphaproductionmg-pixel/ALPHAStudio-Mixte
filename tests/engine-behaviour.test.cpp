/* ============================================================================
   POINT 1 (finalisation) — TESTS COMPORTEMENTAUX DU MOTEUR (§Q)
   Résultats MESURÉS sur le moteur réel AlphaEngine (aucune regex, aucune
   déclaration basée sur la présence de code) : rendu hors ligne lu et
   mesuré, niveaux de fader lus sur les atomiques du processeur, connexions
   du graphe comptées, enregistrement multi-pistes réel (fichiers écrits et
   réimportés), répartiteur MIDI pompé par son thread, contention de verrou
   sans abandon de bloc.

   Construction (environnement JUCE 8 Linux sans ALSA/X11/freetype — objets
   modules + subsets préparés par le harnais sandbox) :
     g++ -std=c++17 -O1 -pthread -ffunction-sections -fdata-sections \
       -I$X11STUB -I$JUCEBUILD -I$JUCE/modules \
       '-DJUCE_APP_CONFIG_HEADER="AppConfig.h"' -I<racine du dépôt> \
       tests/engine-behaviour.test.cpp et les objets JUCE compilés \
       -Wl,--gc-sections -o /tmp/alpha-behaviour -ldl
   Le TU définit juce_compilationDate/Time (normalement fournis par
   juce_core_CompilationTime.cpp).
   ============================================================================ */
#include "Engines/ALPHA-Studio/Source/Engine.h"
#include <cstdio>
#include <thread>
#include <chrono>
#include <atomic>

namespace juce { const char* juce_compilationDate = __DATE__; const char* juce_compilationTime = __TIME__; }
using namespace juce;

static int failures = 0;
#define CHECK(cond, label) do { if (! (cond)) { std::printf ("ECHEC [%s] (ligne %d)\n", (label), __LINE__); ++failures; } } while (0)

static int countConn (AudioProcessorGraph& g, AudioProcessorGraph::NodeID a, AudioProcessorGraph::NodeID b)
{
    int n = 0;
    for (const auto& c : g.getConnections())
        if (c.source.nodeID == a && c.destination.nodeID == b) ++n;
    return n;
}
static int countFrom (AudioProcessorGraph& g, AudioProcessorGraph::NodeID a)
{
    int n = 0;
    for (const auto& c : g.getConnections()) if (c.source.nodeID == a) ++n;
    return n;
}
static int countTo (AudioProcessorGraph& g, AudioProcessorGraph::NodeID b)
{
    int n = 0;
    for (const auto& c : g.getConnections()) if (c.destination.nodeID == b) ++n;
    return n;
}
static int idxById (AlphaEngine& e, const String& id)
{
    for (size_t i = 0; i < e.tracks.size(); ++i) if (e.tracks[i]->id == id) return (int) i;
    return -1;
}
static String cmd (AlphaEngine& e, const String& name, const String& json)
{
    const String err = e.command (name, json);
    if (err.isNotEmpty()) std::printf ("  (commande %s refusée : %s)\n", name.toRawUTF8(), err.toRawUTF8());
    return err;
}
static void pump (AlphaEngine& e, int blocks, int size = 512)
{
    AudioBuffer<float> buf (2, size);
    MidiBuffer mb;
    e.transport.refreshAudioTempoMap();
    for (int i = 0; i < blocks; ++i)
    {
        e.transport.updateMusicalPosition (e.transport.pos.load(), e.sr());
        buf.clear();
        e.graph.processBlock (buf, mb);
    }
}
static double windowRms (const File& f, double fromSec, double toSec)
{
    AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) return -1.0;
    const int64 a = (int64) (fromSec * r->sampleRate), b = std::min (r->lengthInSamples, (int64) (toSec * r->sampleRate));
    if (b <= a) return -1.0;
    AudioBuffer<float> buf ((int) r->numChannels, (int) (b - a));
    if (! r->read (&buf, 0, (int) (b - a), a, true, true)) return -1.0;
    double sum = 0.0; int64 cnt = 0;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = 0; i < buf.getNumSamples(); ++i) { const double v = buf.getSample (ch, i); sum += v * v; ++cnt; }
    return cnt > 0 ? std::sqrt (sum / (double) cnt) : -1.0;
}

// ---------------------------------------------------------------------------
// T1/T2/T3 — types réels, voies jamais injectées, routage par ID stable,
//            renommage, décalage d'indices, cycles refusés (§B/§F/§N)
static void testStructure (AlphaEngine& e)
{
    const char* lanes[] = { "folder", "marker", "tempo", "arrange", "ruler", "video", "automation" };
    for (const char* lt : lanes)
        CHECK (cmd (e, "addTrack", String ("{\"name\":\"Voie-") + lt + "\",\"channelType\":\"" + lt + "\"}").isEmpty(), "addTrack voie");
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\",\"channelType\":\"audio\"}").isEmpty(), "addTrack A");
    CHECK (cmd (e, "addTrack", "{\"name\":\"I\",\"channelType\":\"instrument\"}").isEmpty(), "addTrack I");
    CHECK (cmd (e, "addTrack", "{\"name\":\"M\",\"channelType\":\"midi\"}").isEmpty(), "addTrack M");
    CHECK (cmd (e, "addTrack", "{\"name\":\"G\",\"channelType\":\"group\"}").isEmpty(), "addTrack G");
    CHECK (cmd (e, "addTrack", "{\"name\":\"F\",\"channelType\":\"fx\"}").isEmpty(), "addTrack F");
    CHECK ((int) e.tracks.size() == 12, "12 pistes créées");

    // voies d'organisation : mode 4, AUCUNE connexion dans le graphe audio
    for (int i = 0; i < 7; ++i)
    {
        auto* t = e.tracks[(size_t) i].get();
        CHECK (t->source->renderMode.load() == 4, "voie : mode rendu 4 (non audio)");
        CHECK (countFrom (e.graph, t->srcId) == 0, "voie : source non connectée");
        CHECK (countTo (e.graph, t->faderId) == 0 && countFrom (e.graph, t->faderId) == 0, "voie : fader non connecté");
        CHECK (countTo (e.graph, t->tapId) == 0, "voie : tap non connecté");
    }
    // pistes audio réelles : connectées
    for (int i = 7; i < 12; ++i)
        CHECK (countFrom (e.graph, e.tracks[(size_t) i]->srcId) >= 2 || i >= 10, "piste réelle : source câblée");
    CHECK (e.tracks[7]->source->renderMode.load() == 0, "A : mode audio");
    CHECK (e.tracks[8]->source->renderMode.load() == 1, "I : mode instrument");
    CHECK (e.tracks[9]->source->renderMode.load() == 2, "M : mode MIDI");
    CHECK (e.tracks[9]->source->dispatch.load() == &e.midiDispatch, "M : répartiteur MIDI horodaté attaché");
    CHECK (e.tracks[10]->source->renderMode.load() == 3, "G : mode groupe");
    CHECK (countFrom (e.graph, e.tracks[10]->srcId) == 0, "G : source silencieuse non connectée");
    CHECK (countFrom (e.graph, e.tracks[10]->faderId) >= 2, "G : fader vers destination");

    // T2 — routage A → G par ID STABLE
    const String idG = e.tracks[10]->id, idF = e.tracks[11]->id, idA = e.tracks[7]->id;
    CHECK (cmd (e, "setTrackRouting", "{\"index\":7,\"outputTrackId\":\"" + idG + "\"}").isEmpty(), "routage A→G par id");
    CHECK (countConn (e.graph, e.tracks[7]->faderId, e.tracks[10]->tapId) == 2, "A.fader → G.tap câblé (2 canaux)");
    // renommage du groupe : l'identité de routage n'est PAS le nom
    CHECK (cmd (e, "setTrack", "{\"index\":10,\"field\":\"name\",\"value\":\"Groupe Renommé\"}").isEmpty(), "renommage G");
    CHECK (countConn (e.graph, e.tracks[7]->faderId, e.tracks[10]->tapId) == 2, "routage tient après renommage (ID)");
    // suppression d'une voie DEVANT : tous les indices décalent
    CHECK (cmd (e, "removeTrack", "{\"index\":0}").isEmpty(), "suppression voie 0");
    const int nA = idxById (e, idA), nG = idxById (e, idG);
    CHECK (nA == 6 && nG == 9, "indices décalés après suppression");
    CHECK (countConn (e.graph, e.tracks[(size_t) nA]->faderId, e.tracks[(size_t) nG]->tapId) == 2,
           "routage recalculé après décalage d'indices (référence par ID)");

    // T3 — boucle de routage refusée par le moteur (via le modèle)
    CHECK (cmd (e, "setTrackRouting", "{\"index\":" + String (nG) + ",\"outputTrackId\":\"" + idF + "\"}").isEmpty(), "G→F autorisé");
    const String err = e.command ("setTrackRouting", "{\"index\":10,\"outputTrackId\":\"" + idG + "\"}");
    CHECK (err.isNotEmpty(), "F→G (boucle) REFUSÉ avec erreur explicite");
    CHECK (countConn (e.graph, e.tracks[10]->faderId, e.tracks[(size_t) nG]->tapId) == 0, "aucune connexion de boucle");
}

// ---------------------------------------------------------------------------
// T4/T5/T6/T11 — audio mesuré : départs pré/post-fader (§L), aucun abandon
//                de bloc sous contention (§M), répartiteur MIDI (§E),
//                concurrence commandes/pompage (§Q)
static void testAudioRealtime (AlphaEngine& e)
{
    e.graph.prepareToPlay (e.sr(), 512);
    // I (instrument, synthé de repli), G (groupe), F (FX) ; I→G→F→bus
    cmd (e, "addTrack", "{\"name\":\"I\",\"channelType\":\"instrument\"}");
    cmd (e, "addTrack", "{\"name\":\"G\",\"channelType\":\"group\"}");
    cmd (e, "addTrack", "{\"name\":\"F\",\"channelType\":\"fx\"}");
    const String idG = e.tracks[1]->id, idF = e.tracks[2]->id;
    cmd (e, "setTrackRouting", "{\"index\":0,\"outputTrackId\":\"" + idG + "\"}");
    cmd (e, "setTrackRouting", "{\"index\":1,\"outputTrackId\":\"" + idF + "\"}");
    // note longue (100 mesures) : source de signal stable et mesurable
    cmd (e, "setMidiNotes", "{\"trackIndex\":0,\"notes\":[{\"startBars\":1.0,\"lenBars\":100.0,\"pitch\":69,\"velocity\":100,\"on\":true}]}");
    // fader de I à -60 dB (minimum) : le signal post-fader est nul
    cmd (e, "setTrack", "{\"index\":0,\"field\":\"volumeDb\",\"value\":-60.0}");
    // départ PRÉ-fader de I vers F, 0 dB
    CHECK (cmd (e, "addSend", "{\"index\":0,\"targetId\":\"" + idF + "\",\"preFader\":true,\"db\":0.0,\"enabled\":true}").isEmpty(), "départ pré-fader ajouté");

    e.transport.pos.store (0);
    e.transport.playing.store (true);
    pump (e, 60);
    const float preLevel = e.tracks[2]->fader->levelL.load();
    CHECK (preLevel > 0.05f, "§L pré-fader AUDIBLE avec fader à -60 dB (niveau mesuré)");

    // même départ en POST-fader : il suit le fader (silence à -60 dB)
    CHECK (cmd (e, "setSend", "{\"index\":0,\"sendIndex\":0,\"field\":\"preFader\",\"value\":false}").isEmpty(), "départ passé post-fader");
    pump (e, 250);
    const float postLevel = e.tracks[2]->fader->levelL.load();
    CHECK (postLevel < 0.001f, "§L post-fader SUIT le fader (silence mesuré à -60 dB)");

    // T5 — §M : contention de verrou → AUCUN bloc abandonné
    cmd (e, "setTrack", "{\"index\":0,\"field\":\"volumeDb\",\"value\":0.0}");   // signal audible partout
    pump (e, 5);
    std::atomic<int> total { 0 }, silent { 0 };
    std::atomic<bool> hold { true };
    std::thread holder ([&e, &hold] { const SpinLock::ScopedLockType sl (e.tracks[0]->source->lock); while (hold.load()) std::this_thread::sleep_for (std::chrono::milliseconds (5)); });
    {
        AudioBuffer<float> buf (2, 512); MidiBuffer mb;
        const auto t0 = std::chrono::steady_clock::now();
        while (std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now() - t0).count() < 300)
        {
            buf.clear();
            e.graph.processBlock (buf, mb);
            total.fetch_add (1);
            if (buf.getMagnitude (0, 0, 512) == 0.0f && buf.getMagnitude (1, 0, 512) == 0.0f) silent.fetch_add (1);
        }
    }
    hold.store (false);
    holder.join();
    CHECK (total.load() > 50, "§M : blocs pompés pendant contention");
    CHECK (silent.load() == 0, "§M : AUCUN bloc abandonné pendant que le verrou d'édition est tenu");

    // T6 — §E : répartiteur MIDI horodaté réellement pompé par son thread
    e.midiDispatch.push (e.transport.pos.load() + 100000000, 0x90, 60, 100);
    CHECK (e.midiDispatch.pendingCount() >= 1, "§E : événement horodaté en attente (échéance future)");
    e.transport.pos.store (200000000);   // l'échéance est atteinte
    for (int i = 0; i < 200 && e.midiDispatch.pendingCount() > 0; ++i) std::this_thread::sleep_for (std::chrono::milliseconds (5));
    CHECK (e.midiDispatch.pendingCount() == 0, "§E : thread pompe envoie à échéance (FIFO vidée)");
    CHECK (e.midiDispatch.droppedCount() == 0, "§E : aucun événement perdu");
    // piste MIDI réelle : le traitement audio pousse sans bloquer ni perdre
    cmd (e, "addTrack", "{\"name\":\"M\",\"channelType\":\"midi\"}");
    cmd (e, "setMidiNotes", "{\"trackIndex\":3,\"notes\":[{\"startBars\":1.0,\"lenBars\":100.0,\"pitch\":60,\"velocity\":100,\"on\":true}]}");
    e.transport.pos.store (0);
    pump (e, 20);
    for (int i = 0; i < 200 && e.midiDispatch.pendingCount() > 0; ++i) std::this_thread::sleep_for (std::chrono::milliseconds (5));
    CHECK (e.midiDispatch.droppedCount() == 0, "§E : piste MIDI → FIFO sans perte");
    e.transport.playing.store (false);

    // T11 — §Q : concurrence réelle — commandes structurelles pendant pompage
    std::atomic<bool> run { true };
    std::atomic<int> pumped { 0 };
    std::thread pumper ([&e, &run, &pumped]
    {
        AudioBuffer<float> buf (2, 512); MidiBuffer mb;
        while (run.load()) { buf.clear(); e.graph.processBlock (buf, mb); pumped.fetch_add (1); }
    });
    const auto t0 = std::chrono::steady_clock::now();
    int k = 0;
    while (std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now() - t0).count() < 1000)
    {
        cmd (e, "setTrack", String ("{\"index\":0,\"field\":\"volumeDb\",\"value\":") + ((k % 2 == 0) ? "-12.0" : "0.0") + "}");
        cmd (e, "setMidiNotes", String ("{\"trackIndex\":0,\"notes\":[{\"startBars\":1.0,\"lenBars\":100.0,\"pitch\":") + String (60 + (k % 12)) + ",\"velocity\":100,\"on\":true}]}");
        if (k % 3 == 0) cmd (e, "addSend", "{\"index\":0,\"targetId\":\"" + idF + "\",\"preFader\":true,\"db\":-6.0}");
        if (k % 3 == 1) cmd (e, "removeSend", "{\"index\":0,\"sendIndex\":0}");
        ++k;
    }
    run.store (false);
    pumper.join();
    CHECK (pumped.load() > 50, "§Q : pompage continu pendant édition concurrente");
    pump (e, 30);
    CHECK (e.tracks[2]->fader->levelL.load() > 0.0f || e.master->levelL.load() > 0.0f, "§Q : moteur toujours audible après concurrence");
}

// ---------------------------------------------------------------------------
// T7 — §J : enregistrement MULTI-PISTES indépendant (mesuré : octets écrits,
//           fichiers distincts, prises importées dans CHAQUE piste armée)
static void testMultiRecording (AlphaEngine& e)
{
    e.graph.prepareToPlay (e.sr(), 512);
    cmd (e, "addTrack", "{\"name\":\"Rec1\",\"channelType\":\"audio\"}");
    cmd (e, "addTrack", "{\"name\":\"Rec2\",\"channelType\":\"audio\"}");
    cmd (e, "setTrack", "{\"index\":0,\"field\":\"arm\",\"value\":true}");
    cmd (e, "setTrack", "{\"index\":1,\"field\":\"arm\",\"value\":true}");
    cmd (e, "setTrackRouting", "{\"index\":1,\"inputChannel\":2}");
    const String err = e.startRecording();
    CHECK (err.isEmpty(), "§J : startRecording sans erreur");
    CHECK (e.recordingLaneCount() == 2, "§J : DEUX voies d'enregistrement indépendantes armées");
    CHECK (e.recordingLaneFile (0) != e.recordingLaneFile (1), "§J : fichiers distincts par voie");
    CHECK (e.recordingLaneTrackId (0) == e.tracks[0]->id && e.recordingLaneTrackId (1) == e.tracks[1]->id, "§J : voie ↔ piste");
    pump (e, 100);
    CHECK (e.recordingLaneBytes (0) > 0 && e.recordingLaneBytes (1) > 0, "§J : octets réellement écrits sur chaque voie");
    const String stopErr = e.stopRecording();
    CHECK (stopErr.isEmpty(), "§J : stopRecording sans erreur");
    CHECK ((int) e.core.state.tracks[0].clips.size() >= 1, "§J : prise importée dans la piste 1");
    CHECK ((int) e.core.state.tracks[1].clips.size() >= 1, "§J : prise importée dans la piste 2 (indépendante)");
    CHECK (e.recordingLaneCount() == 0, "§J : voies libérées après arrêt");
}

// ---------------------------------------------------------------------------
// T8/T9 — §K : sortie physique indisponible SIGNALÉE (jamais silencieuse) ;
//              §Q : rendu hors ligne réel lu et mesuré échantillon par
//              échantillon (RMS dans la note vs silence après la note)
static void testOutputsAndRender (AlphaEngine& e)
{
    cmd (e, "addTrack", "{\"name\":\"I\",\"channelType\":\"instrument\"}");
    cmd (e, "setMidiNotes", "{\"trackIndex\":0,\"notes\":[{\"startBars\":1.0,\"lenBars\":0.75,\"pitch\":69,\"velocity\":100,\"on\":true}]}");

    // §K — bus vers une paire physique inexistante sur le périphérique actif
    CHECK (cmd (e, "setBusRouting", "{\"index\":0,\"outputDevice\":\"Sorties 3-4\",\"outputChannel\":2}").isEmpty(), "setBusRouting accepté par le modèle");
    CHECK (e.routingIssues.size() > 0, "§K : sortie indisponible SIGNALÉE explicitement (pas de substitution silencieuse)");
    const String js = e.stateJson();
    CHECK (js.contains ("routingIssues") && js.contains ("indisponible"), "§K : problème exposé à l'interface (stateJson)");
    CHECK (countConn (e.graph, e.buses[0]->id, e.masterNodeId()) == 2, "§K : retombée master réelle ET signalée");
    // réparation : retour sortie principale → plus aucun problème
    cmd (e, "setBusRouting", "{\"index\":0,\"outputDevice\":\"Sortie principale\",\"outputChannel\":0}");
    CHECK (e.routingIssues.size() == 0, "§K : journal vidé après réparation");

    // §Q — rendu hors ligne mesuré
    const File f (File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-behaviour-render.wav"));
    e.beginOffline();
    const bool ok = e.renderOffline (f, 44100.0, 16, [] (double) { return true; }, -1);
    e.endOffline();
    CHECK (ok && f.existsAsFile() && f.getSize() > 100000, "§Q : WAV hors ligne réellement écrit");
    const double rmsNote = windowRms (f, 0.2, 1.2);      // la note (mesure 1, 120 bpm = 2 s)
    const double rmsTail = windowRms (f, 1.8, 2.6);      // après la note (+ release 50 ms)
    CHECK (rmsNote > 0.005, "§Q : signal MESURÉ dans la région de la note");
    CHECK (rmsTail >= 0.0 && rmsTail < 0.0005, "§Q : silence MESURÉ après la note");
    f.deleteFile();
}

// ---------------------------------------------------------------------------
// T10 — §I : sommation mono et inversion de polarité MESURÉES échantillon par
//            échantillon sur les processeurs réels
static void testProcessorMaths()
{
    Transport tr;
    tr.playing.store (true); tr.pos.store (0); tr.sampleRate.store (44100.0); tr.bpm.store (120.0);

    // vraie sommation mono : L=+1, R=-1 → 0 (et non |L| ou L seul)
    {
        FaderProcessor fp (&tr, false);
        fp.prepareToPlay (44100.0, 16);
        fp.audible.store (true); fp.gain.store (1.0f); fp.pan.store (0.0f);
        fp.setMono (true);
        AudioBuffer<float> b (2, 16); MidiBuffer mb;
        for (int i = 0; i < 16; ++i) { b.setSample (0, i, 1.0f); b.setSample (1, i, -1.0f); }
        fp.processBlock (b, mb);
        CHECK (b.getMagnitude (0, 0, 16) < 1e-5f && b.getMagnitude (1, 0, 16) < 1e-5f, "§I : mono = vraie sommation (L+R antagonistes → 0)");
    }
    // stéréo conservée hors mono
    {
        FaderProcessor fp (&tr, false);
        fp.prepareToPlay (44100.0, 16);
        fp.audible.store (true); fp.gain.store (1.0f); fp.pan.store (0.0f);
        AudioBuffer<float> b (2, 16); MidiBuffer mb;
        for (int i = 0; i < 16; ++i) { b.setSample (0, i, 1.0f); b.setSample (1, i, -1.0f); }
        fp.processBlock (b, mb);
        // panoramique au centre = puissances égales (0.707/canal), rampe depuis 0 ;
    // la phase relative est conservée : R reste l'opposé de L.
    CHECK (b.getSample (0, 15) > 0.6f && b.getSample (1, 15) < -0.6f
           && b.getSample (0, 15) + b.getSample (1, 15) < 1e-5f, "§I : stéréo intacte sans mono");
    }
    // vraie inversion de polarité : +1 → -1 sur les deux canaux
    {
        TrackSource ts (tr);
        ts.prepareToPlay (44100.0, 16);
        ts.renderMode.store (0);
        ts.invert.store (true);
        Clip c;
        auto data = std::make_shared<AudioBuffer<float>> (2, 16);
        for (int i = 0; i < 16; ++i) { data->setSample (0, i, 1.0f); data->setSample (1, i, 1.0f); }
        c.data = data; c.start = 0; c.offset = 0; c.len = 16;
        { const SpinLock::ScopedLockType sl (ts.lock); ts.clips.push_back (c); }
        ts.publishData();
        AudioBuffer<float> b (2, 16); MidiBuffer mb;
        ts.processBlock (b, mb);
        CHECK (std::abs (b.getSample (0, 8) + 1.0f) < 1e-5f && std::abs (b.getSample (1, 8) + 1.0f) < 1e-5f, "§I : inversion de polarité réelle (+1 → -1)");
        ts.invert.store (false);
        ts.processBlock (b, mb);
        CHECK (std::abs (b.getSample (0, 8) - 1.0f) < 1e-5f, "§I : polarité normale rétablie");
    }
}


static void testTempoTransport()
{
    AlphaEngine e;
    e.core.state.bpm = 120.0;
    e.core.state.fixedTempo = 100.0;
    e.core.state.tempoMode = "track";
    e.core.state.tempoEvents = { { 1.0, 120.0 }, { 5.0, 60.0 }, { 5.5, 90.0 } };
    e.core.state.signatures = { { 1.0, 4, 4 }, { 4.0, 7, 8 } };

    const double trackSeconds = e.core.state.secondsAtBars (5.0);
    CHECK (std::abs ((double) e.projectBarsToSamples (5.0) / e.sr() - trackSeconds) < 1.0 / e.sr(),
           "conversion moteur mesure→échantillons suit la carte tempo");
    CHECK (std::abs (e.projectSamplesToBars (e.projectBarsToSamples (5.0)) - 5.0) < 1e-8,
           "conversion moteur échantillons→mesure inverse la carte tempo");
    CHECK (std::abs ((double) e.projectBarLengthToSamples (4.0, 1.0) / e.sr() - 1.75) < 1.0 / e.sr(),
           "durée d'une mesure 7/8 convertie en échantillons");
    e.transport.pos.store ((int64) std::llround (trackSeconds * e.sr()));
    e.transport.playing.store (true);
    e.tempoTick();
    e.transport.refreshAudioTempoMap();
    e.transport.updateMusicalPosition (e.transport.pos.load(), e.sr());
    CHECK (std::abs (e.transport.bpm.load() - 60.0) < 1e-6, "tempo transport suit l'événement à la barre 5");
    CHECK (e.transport.beatsPerBar.load() == 7, "métrique 7/8 publiée au moteur audio");
    CHECK (std::abs (e.transport.currentBar.load() - 5.0) < 1e-8, "position de mesure publiée pour l'automation temps réel");
    CHECK (std::abs (e.transport.beatSamples.load() - e.sr() * 0.5) < 2.0, "durée de croche correcte à 60 BPM en 7/8");
    CHECK (std::abs ((double) e.transport.barStartSamples.load() / e.sr() - trackSeconds) < 1.0 / e.sr(),
           "début de mesure aligné sur la carte tempo");

    // La position musicale et le tempo changent pendant la lecture sans
    // attendre une nouvelle commande ou un nouvel instantané UI.
    const double midBarSeconds = e.core.state.secondsAtBars (5.25);
    e.transport.pos.store ((int64) std::llround (midBarSeconds * e.sr()));
    e.transport.updateMusicalPosition (e.transport.pos.load(), e.sr());
    CHECK (std::abs (e.transport.currentBar.load() - 5.25) < 1e-5,
           "position fractionnaire exacte au milieu d'une mesure");
    CHECK (std::abs (e.transport.bpm.load() - 60.0) < 1e-6,
           "tempo de la portion courante conservé avant le prochain événement");
    CHECK (std::abs (e.transport.beatSamples.load() - e.sr() * 0.5) < 2.0,
           "durée du temps recalculée depuis le segment courant");
    const int64 tempoBoundary = e.transport.sampleAtBars (5.5);
    CHECK (e.transport.nextTempoBoundaryAfter (e.transport.pos.load()) == tempoBoundary,
           "callback audio découpé exactement à l'événement de tempo");
    CHECK (e.transport.beatKeyAtSample (tempoBoundary - 1, e.sr())
           == e.transport.beatKeyAtSample (tempoBoundary + 1, e.sr()),
           "un changement de tempo au milieu d'un temps ne déclenche pas un faux temps");
    const int64 nextBeat = e.transport.sampleAtBars (5.0 + 4.0 / 7.0);
    CHECK (e.transport.beatKeyAtSample (nextBeat - 1, e.sr())
           != e.transport.beatKeyAtSample (nextBeat, e.sr()),
           "la frontière du temps suivant reste exacte après le changement de tempo");

    const double afterTempoChange = e.core.state.secondsAtBars (5.75);
    e.transport.pos.store ((int64) std::llround (afterTempoChange * e.sr()));
    e.transport.updateMusicalPosition (e.transport.pos.load(), e.sr());
    CHECK (std::abs (e.transport.currentBar.load() - 5.75) < 1e-5,
           "position continue après un changement de tempo en cours de mesure");
    CHECK (std::abs (e.transport.bpm.load() - 90.0) < 1e-6,
           "nouveau tempo appliqué immédiatement pendant la lecture");
    CHECK (std::abs (e.transport.beatSamples.load() - e.sr() / 3.0) < 2.0,
           "durée du temps mise à jour après le changement de tempo");

    // Le mode fixe ignore les événements de tempo, sans perdre les signatures.
    e.core.state.tempoMode = "fixed";
    const double fixedSeconds = e.core.state.secondsAtBarsFixedTempo (5.0, 100.0);
    e.transport.pos.store ((int64) std::llround (fixedSeconds * e.sr()));
    e.tempoTick();
    e.transport.refreshAudioTempoMap();
    e.transport.updateMusicalPosition (e.transport.pos.load(), e.sr());
    CHECK (std::abs (e.transport.bpm.load() - 100.0) < 1e-6, "tempo fixe réellement appliqué");
    CHECK (e.transport.beatsPerBar.load() == 7, "signature conservée en mode fixe");
    CHECK (std::abs ((double) e.transport.barStartSamples.load() / e.sr() - fixedSeconds) < 1.0 / e.sr(),
           "position de mesure correcte en tempo fixe");
}

int main()
{
    MessageManager::getInstance();
    {
        { AlphaEngine e; testStructure (e); }
        { AlphaEngine e; testAudioRealtime (e); }
        { AlphaEngine e; testMultiRecording (e); }
        { AlphaEngine e; testOutputsAndRender (e); }
        testProcessorMaths();
        testTempoTransport();
    }
    MessageManager::deleteInstance();
    if (failures == 0) std::printf ("BEHAVIOUR_OK — tous les tests comportementaux moteur PASS\n");
    else std::printf ("BEHAVIOUR_ECHECS=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
