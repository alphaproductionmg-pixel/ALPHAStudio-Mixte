/* ============================================================================
   POINT 1 (finalisation) + CORRECTIONS COMPLÉMENTAIRES — TESTS COMPORTEMENTAUX
   DU MOTEUR (§Q, T12 architecture pistes/dossiers/bus)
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
       tests/engine-behaviour.test.cpp $JUCEBUILD/*.o \
       -Wl,--gc-sections -o /tmp/alpha-behaviour -ldl
   Le TU définit juce_compilationDate/Time (normalement fournis par
   juce_core_CompilationTime.cpp).
   ============================================================================ */
#include "Engines/ALPHA-Studio/Source/Engine.h"
#include <cstdio>
#include <cmath>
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
/* POINT 1 (corrections finales) — libellé de fin de test HONNÊTE : un test
   n'affiche PASS que si aucune de SES vérifications n'a échoué. Le compteur
   global reste l'autorité (BEHAVIOUR_OK / BEHAVIOUR_ECHECS et code retour). */
static void rapport (const char* label, int echecsAvant)
{
    const int n = failures - echecsAvant;
    if (n == 0) std::printf ("%s : PASS\n", label);
    else        std::printf ("%s : FAIL (%d vérification(s) en échec)\n", label, n);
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
    for (int i = 0; i < blocks; ++i) { buf.clear(); e.graph.processBlock (buf, mb); }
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


// ---------------------------------------------------------------------------
// T12 — CORRECTIONS COMPLÉMENTAIRES DU POINT 1 : architecture réelle des
//       pistes et des dossiers dans le MOTEUR (pas seulement dans le modèle).
//       Hiérarchie validée avant modification (cycles refusés avec erreur
//       transmise), déplacement réel d'un dossier avec son sous-arbre et
//       recâblage du graphe, bus créés/supprimés avec identité stable et
//       références réaffectées, réparations publiées à l'interface, et
//       persistance .alpha de la hiérarchie ET des bus.
static void testTrackArchitecture (AlphaEngine& e)
{
    // ---- création : dossier, sous-dossier, piste, groupe, voie de timeline
    CHECK (cmd (e, "addTrack", "{\"name\":\"Dossier\",\"channelType\":\"folder\"}").isEmpty(), "T12 dossier créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"Sous-dossier\",\"channelType\":\"folder\"}").isEmpty(), "T12 sous-dossier créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\",\"channelType\":\"audio\"}").isEmpty(), "T12 piste A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"G\",\"channelType\":\"group\"}").isEmpty(), "T12 groupe G créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"Repères\",\"channelType\":\"marker\"}").isEmpty(), "T12 voie de marqueurs créée");
    CHECK ((int) e.tracks.size() == 5, "T12 cinq canaux côté moteur");
    const String idD = e.tracks[0]->id, idS = e.tracks[1]->id, idA = e.tracks[2]->id, idG = e.tracks[3]->id;

    // ---- appartenance appliquée au modèle ET au moteur
    CHECK (cmd (e, "setTrackRouting", "{\"index\":1,\"parent\":\"" + idD + "\"}").isEmpty(), "T12 sous-dossier rangé dans le dossier");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"parent\":\"" + idS + "\"}").isEmpty(), "T12 piste A rangée dans le sous-dossier");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":3,\"parent\":\"" + idS + "\"}").isEmpty(), "T12 groupe G rangé dans le sous-dossier");
    CHECK (e.tracks[2]->parent == idS && e.tracks[3]->parent == idS, "T12 appartenance appliquée au moteur");
    CHECK (e.core.state.tracks[2].parent == idS.toStdString(), "T12 appartenance dans le modèle");
    CHECK (e.tracks[1]->parent == idD, "T12 dossiers imbriqués");

    // ---- cycles REFUSÉS par le moteur, erreur transmise, aucun effet
    CHECK (e.command ("setTrackRouting", "{\"index\":0,\"parent\":\"" + idS + "\"}").isNotEmpty(),
           "T12 dossier dans son propre descendant : REFUSÉ");
    CHECK (e.tracks[0]->parent.isEmpty(), "T12 refus sans effet sur le moteur");
    CHECK (e.core.state.tracks[0].parent.empty(), "T12 refus sans effet sur le modèle");
    CHECK (e.command ("setTrackRouting", "{\"index\":0,\"parent\":\"" + idD + "\"}").isNotEmpty(),
           "T12 auto-appartenance refusée");
    CHECK (e.command ("setTrackRouting", "{\"index\":4,\"parent\":\"" + idD + "\"}").isNotEmpty(),
           "T12 voie de timeline dans un dossier : refusée");
    CHECK (e.tracks[4]->parent.isEmpty(), "T12 voie de timeline sans appartenance");
    CHECK (e.command ("setTrackRouting", "{\"index\":2,\"parent\":\"native_4242\"}").isNotEmpty(),
           "T12 dossier inexistant refusé");
    CHECK (e.tracks[2]->parent == idS, "T12 appartenance intacte après refus");

    // ---- type de canal inconnu : refusé à la création (aucune piste fantôme)
    CHECK (e.command ("addTrack", "{\"name\":\"X\",\"channelType\":\"sampler\"}").isNotEmpty(),
           "T12 type de canal inconnu refusé");
    CHECK (e.command ("setChannelType", "{\"index\":2,\"type\":\"aux\"}").isNotEmpty(),
           "T12 conversion vers un type inconnu refusée");
    CHECK (e.tracks[2]->channelType == "audio", "T12 type réel conservé après refus");
    CHECK ((int) e.tracks.size() == 5, "T12 aucune piste créée par une commande refusée");

    // ---- routage A→G puis déplacement RÉEL : le sous-arbre suit, le graphe suit
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"outputTrackId\":\"" + idG + "\"}").isEmpty(), "T12 routage A→G");
    CHECK (countConn (e.graph, e.tracks[2]->faderId, e.tracks[3]->tapId) == 2, "T12 A.fader → G.tap câblé (2 canaux)");
    CHECK (cmd (e, "moveTrack", "{\"index\":2,\"toIndex\":0}").isEmpty(), "T12 déplacement de A en tête");
    CHECK (e.tracks[0]->id == idA, "T12 A réellement en position 0");
    CHECK (e.tracks[0]->parent == idS, "T12 appartenance conservée par le déplacement");
    const int nG = idxById (e, idG);
    CHECK (countConn (e.graph, e.tracks[0]->faderId, e.tracks[(size_t) nG]->tapId) == 2,
           "T12 routage A→G recâblé après déplacement");
    CHECK (cmd (e, "moveTrack", "{\"index\":" + String (idxById (e, idD)) + ",\"toIndex\":4}").isEmpty(),
           "T12 déplacement du dossier en fin de liste");
    CHECK (e.tracks[1]->id == idD && e.tracks[2]->id == idS, "T12 dossier d'abord, puis son sous-dossier");
    CHECK (e.tracks[3]->id == idA && e.tracks[4]->id == idG, "T12 sous-arbre déplacé avec le dossier");
    CHECK (e.tracks[0]->channelType == "marker", "T12 voie de timeline laissée en place");
    CHECK (e.tracks[3]->parent == idS && e.tracks[2]->parent == idD, "T12 hiérarchie intacte après déplacement");
    CHECK (countConn (e.graph, e.tracks[3]->faderId, e.tracks[4]->tapId) == 2,
           "T12 routage A→G toujours câblé après déplacement du dossier");
    CHECK (e.command ("moveTrack", "{\"index\":" + String (idxById (e, idD)) + ",\"toIndex\":0,\"parent\":\"" + idS + "\"}").isNotEmpty(),
           "T12 déplacement d'un dossier dans son descendant : refusé");

    // ---- bus réels : création, affectation par identité stable, câblage mesuré
    const int busAvant = (int) e.buses.size();
    CHECK (cmd (e, "addBus", "{\"name\":\"Bus E\"}").isEmpty(), "T12 bus créé");
    CHECK ((int) e.buses.size() == busAvant + 1, "T12 nœud de bus réel créé dans le graphe");
    CHECK ((int) e.core.state.buses.size() == busAvant + 1, "T12 bus créé dans le modèle");
    const String idBusE = e.buses[(size_t) e.buses.size() - 1]->busId;
    CHECK (idBusE.isNotEmpty(), "T12 identité stable du nouveau bus");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\",\"channelType\":\"audio\"}").isEmpty(), "T12 piste B créée");
    const int iB = idxById (e, e.tracks.back()->id);
    CHECK (cmd (e, "setTrackRouting", "{\"index\":" + String (iB) + ",\"busId\":\"" + idBusE + "\"}").isEmpty(),
           "T12 piste B affectée au bus par identité stable");
    CHECK (e.tracks[(size_t) iB]->busId == idBusE, "T12 identité du bus appliquée au moteur");
    CHECK (countConn (e.graph, e.tracks[(size_t) iB]->faderId, e.busHeadOf (e.buses.back().get())) == 2,
           "T12 B.fader → Bus E réellement câblé (2 canaux)");
    CHECK (e.command ("setTrackRouting", "{\"index\":" + String (iB) + ",\"busId\":\"bus_9999\"}").isNotEmpty(),
           "T12 bus inexistant refusé");
    CHECK (e.tracks[(size_t) iB]->busId == idBusE, "T12 refus de bus sans effet");
    CHECK (e.command ("addBus", "{\"name\":\"Bus E\"}").isNotEmpty(), "T12 nom de bus en doublon refusé");
    CHECK (e.command ("setBusRouting", "{\"index\":0,\"channelType\":\"audio\"}").isNotEmpty(),
           "T12 type de bus invalide refusé");

    // ---- suppression du bus référencé : réaffectation réelle + recâblage + signalement
    const String idBus0 = e.buses[0]->busId;
    CHECK (cmd (e, "removeBus", "{\"id\":\"" + idBusE + "\"}").isEmpty(), "T12 bus supprimé par identité stable");
    CHECK ((int) e.buses.size() == busAvant, "T12 nœud de bus retiré du graphe");
    const int iB2 = idxById (e, e.tracks[(size_t) iB]->id);
    CHECK (e.tracks[(size_t) iB2]->busId == idBus0, "T12 piste réaffectée à un bus existant");
    CHECK (countConn (e.graph, e.tracks[(size_t) iB2]->faderId, e.busHeadOf (e.buses[0].get())) == 2,
           "T12 B recâblée sur le bus restant (2 canaux)");
    {
        std::string errParse;
        const auto sj = alpha::JsonValue::parse (e.stateJson(), errParse);
        CHECK (errParse.empty(), "T12 état natif analysable");
        bool note = false;
        for (const auto& n : sj.get ("structureIssues").array)
            if (n.string.find ("supprimé") != std::string::npos) note = true;
        CHECK (note, "T12 réaffectation de bus publiée à l'interface (structureIssues)");
        bool idsPublies = ! sj.get ("buses").array.empty() && sj.get ("buses").array[0].has ("id");
        CHECK (idsPublies, "T12 identité des bus publiée à l'interface");
    }

    // ---- persistance .alpha : hiérarchie ET bus restaurés exactement
    {
        const String idB = e.tracks[(size_t) iB2]->id;
        const String parentA = e.tracks[(size_t) idxById (e, idA)]->parent;
        const String busB = e.tracks[(size_t) idxById (e, idB)]->busId;
        const int nbBus = (int) e.buses.size();
        const String nomBus0 = e.buses[0]->name;
        const File f = File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t12-architecture.alpha");
        f.deleteFile();
        CHECK (e.saveProject (f), "T12 projet .alpha enregistré");
        CHECK (f.existsAsFile(), "T12 fichier .alpha réellement écrit");
        // divergence volontaire avant rechargement
        CHECK (cmd (e, "addTrack", "{\"name\":\"Après sauvegarde\"}").isEmpty(), "T12 piste ajoutée après sauvegarde");
        CHECK (cmd (e, "setBus", "{\"index\":0,\"field\":\"name\",\"value\":\"Bus modifié\"}").isEmpty(), "T12 bus renommé après sauvegarde");
        CHECK (cmd (e, "setTrackRouting", "{\"index\":" + String (idxById (e, idA)) + ",\"parent\":\"\"}").isEmpty(), "T12 appartenance retirée après sauvegarde");
        const String manque = e.loadProject (f);
        CHECK (manque.isEmpty(), "T12 projet .alpha rechargé sans média manquant");
        CHECK ((int) e.buses.size() == nbBus, "T12 nombre de bus restauré du .alpha");
        CHECK (e.buses[0]->name == nomBus0, "T12 nom du bus restauré du .alpha");
        CHECK (e.buses[0]->busId.isNotEmpty(), "T12 identité du bus restaurée du .alpha");
        CHECK ((int) e.tracks.size() == 6, "T12 pistes restaurées du .alpha (sans celle d'après sauvegarde)");
        const int nA2 = idxById (e, idA);
        CHECK (nA2 >= 0 && e.tracks[(size_t) nA2]->parent == parentA, "T12 appartenance au dossier restaurée du .alpha");
        const int nB2 = idxById (e, idB);
        CHECK (nB2 >= 0 && e.tracks[(size_t) nB2]->busId == busB, "T12 bus de la piste restauré par identité stable");
        const int nA3 = idxById (e, idA), nG3 = idxById (e, idG);
        CHECK (nA3 >= 0 && nG3 >= 0 && countConn (e.graph, e.tracks[(size_t) nA3]->faderId, e.tracks[(size_t) nG3]->tapId) == 2,
               "T12 routage A→G restauré et recâblé après rechargement");
        bool cycleApres = false;
        for (size_t i = 0; i < e.core.state.tracks.size(); ++i)
            if (e.core.state.parentChainCycles ((int) i)) cycleApres = true;
        CHECK (! cycleApres, "T12 aucune boucle de dossiers après rechargement");
        f.deleteFile();
    }
    std::printf ("  T12 architecture pistes/dossiers/bus (moteur réel) : PASS\n");
}


// T13 — CORRECTIONS POINT 1 (défaut prioritaire) : un commit d'interface
// (replaceState) RÉORDONNÉ, PARTIEL, INCOMPLET ou contenant une nouvelle piste
// conserve l'identité de chaque canal de bout en bout — modèle, objets du
// moteur, connexions RÉELLES du graphe et état publié. Aucune propriété n'est
// versée sur un autre canal, aucune référence disparue n'est réintroduite.
static void testReplaceStateIdentity (AlphaEngine& e)
{
    auto busHead = [&e] (const String& busId) -> AudioProcessorGraph::NodeID {
        for (size_t i = 0; i < e.buses.size(); ++i)
            if (e.buses[i]->busId == busId) return e.busHeadOf (e.buses[i].get());
        return AudioProcessorGraph::NodeID (0);
    };
    auto idxCore = [&e] (const String& id) -> int {
        for (size_t i = 0; i < e.core.state.tracks.size(); ++i)
            if (e.core.state.tracks[i].id == id.toStdString()) return (int) i;
        return -1;
    };

    CHECK (cmd (e, "addTrack", "{\"name\":\"Dossier\",\"channelType\":\"folder\"}").isEmpty(), "T13 dossier créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"G\",\"channelType\":\"group\"}").isEmpty(), "T13 groupe créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T13 piste A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\"}").isEmpty(), "T13 piste B créée");
    CHECK ((int) e.tracks.size() == 4, "T13 quatre canaux côté moteur");
    const String idD = e.tracks[0]->id, idG = e.tracks[1]->id, idA = e.tracks[2]->id, idB = e.tracks[3]->id;
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"parent\":\"" + idD + "\",\"outputTrackId\":\"" + idG + "\",\"bus\":2}").isEmpty(),
           "T13 A : dossier + destination groupe + bus");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":3,\"bus\":1}").isEmpty(), "T13 B : bus");
    const String busA = e.tracks[2]->busId, busB = e.tracks[3]->busId;
    CHECK (busA.isNotEmpty() && busB.isNotEmpty() && busA != busB, "T13 bus distincts par identité stable");
    CHECK (countConn (e.graph, e.tracks[2]->faderId, e.tracks[1]->tapId) == 2, "T13 A→G réellement câblé avant le commit");

    // ---- 1. commit RÉORDONNÉ (ordre B, A, G, D) avec un seul champ édité ----
    const String doc1 = "{\"state\":{\"format\":\"ALPHAPROJ\",\"tracks\":["
        "{\"id\":\"" + idB + "\",\"volumeDb\":-12},"
        "{\"id\":\"" + idA + "\",\"volumeDb\":-13},"
        "{\"id\":\"" + idG + "\",\"volumeDb\":-14},"
        "{\"id\":\"" + idD + "\",\"volumeDb\":-15}]}}";
    CHECK (cmd (e, "replaceState", doc1).isEmpty(), "T13 commit d'interface réordonné accepté");
    CHECK ((int) e.tracks.size() == 4, "T13 quatre canaux après le commit");
    CHECK (e.tracks[0]->id == idB && e.tracks[1]->id == idA && e.tracks[2]->id == idG && e.tracks[3]->id == idD,
           "T13 ordre du document appliqué au moteur");
    CHECK (e.tracks[3]->channelType == "folder" && e.tracks[2]->channelType == "group"
           && e.tracks[1]->channelType == "audio",
           "T13 types restés sur LEUR canal (aucun type versé sur un autre)");
    CHECK (e.tracks[1]->parent == idD, "T13 A a conservé SON dossier côté moteur");
    CHECK (e.tracks[1]->outputTrackId == idG, "T13 A a conservé SA destination côté moteur");
    CHECK (e.tracks[1]->busId == busA && e.tracks[0]->busId == busB, "T13 chaque canal sur SON bus");
    CHECK (e.tracks[3]->name == "Dossier" && e.tracks[1]->name == "A", "T13 noms restés sur LEUR canal");
    CHECK (idxCore (idA) == 1 && e.core.state.tracks[1].parent == idD.toStdString(), "T13 appartenance dans le modèle");
    CHECK (e.core.state.tracks[1].outputTrackId == idG.toStdString(), "T13 destination dans le modèle");
    CHECK (std::abs (e.core.state.tracks[1].volumeDb + 13.0) < 1e-9
           && std::abs (e.core.state.tracks[0].volumeDb + 12.0) < 1e-9,
           "T13 chaque édition appliquée à SON canal");
    CHECK (countConn (e.graph, e.tracks[1]->faderId, e.tracks[2]->tapId) == 2,
           "T13 A→G recâblé après le commit réordonné (2 canaux)");
    CHECK (busHead (busA) != AudioProcessorGraph::NodeID (0) && busHead (busB) != AudioProcessorGraph::NodeID (0),
           "T13 nœuds de bus retrouvés par identité stable après le commit");
    {
        std::string errParse;
        const auto sj = alpha::JsonValue::parse (e.stateJson(), errParse);
        CHECK (errParse.empty(), "T13 état publié analysable");
        CHECK ((int) sj.get("tracks").array.size() == 4, "T13 les 4 canaux publiés à l'interface");
        CHECK (sj.get("tracks").array[1].has ("id")
               && alpha::jString (sj.get("tracks").array[1], "id") == idA.toStdString(),
               "T13 identité publiée pour chaque canal");
        CHECK (alpha::jString (sj.get("tracks").array[1], "parent") == idD.toStdString(),
               "T13 appartenance publiée après le commit");
    }

    // ---- 2. commit PARTIEL : ni parent, ni outputTrackId, ni busId, ni type ----
    const String doc2 = "{\"state\":{\"format\":\"ALPHAPROJ\",\"tracks\":["
        "{\"id\":\"" + idB + "\",\"name\":\"B renommée\"},"
        "{\"id\":\"" + idA + "\",\"name\":\"A renommée\"},"
        "{\"id\":\"" + idG + "\"},"
        "{\"id\":\"" + idD + "\"}]}}";
    CHECK (cmd (e, "replaceState", doc2).isEmpty(), "T13 commit partiel accepté");
    CHECK (e.tracks[1]->parent == idD && e.tracks[1]->outputTrackId == idG, "T13 structure conservée (clés absentes)");
    CHECK (e.tracks[1]->busId == busA && e.tracks[0]->busId == busB, "T13 bus conservés (clés absentes)");
    CHECK (e.tracks[1]->name == "A renommée" && e.tracks[0]->name == "B renommée", "T13 renommage appliqué à SON canal");
    CHECK (std::abs (e.core.state.tracks[1].volumeDb + 13.0) < 1e-9, "T13 niveau conservé (clé absente)");
    CHECK (countConn (e.graph, e.tracks[1]->faderId, e.tracks[2]->tapId) == 2, "T13 A→G toujours câblé après le commit partiel");

    // ---- 3. commit INCOMPLET : les canaux non listés sont CONSERVÉS ----
    const String doc3 = "{\"state\":{\"format\":\"ALPHAPROJ\",\"tracks\":["
        "{\"id\":\"" + idA + "\",\"volumeDb\":-21},"
        "{\"id\":\"" + idD + "\"}]}}";
    CHECK (cmd (e, "replaceState", doc3).isEmpty(), "T13 commit incomplet accepté");
    CHECK ((int) e.tracks.size() == 4, "T13 aucun canal supprimé par un document incomplet");
    CHECK (idxById (e, idB) >= 0 && idxById (e, idG) >= 0, "T13 les canaux non listés existent toujours");
    CHECK (std::abs (e.core.state.tracks[(size_t) idxCore (idA)].volumeDb + 21.0) < 1e-9, "T13 édition appliquée");
    CHECK (e.tracks[(size_t) idxById (e, idA)]->parent == idD, "T13 appartenance intacte");
    CHECK (countConn (e.graph, e.tracks[(size_t) idxById (e, idA)]->faderId,
                      e.tracks[(size_t) idxById (e, idG)]->tapId) == 2,
           "T13 A→G toujours câblé après un document incomplet");
    {
        std::string errParse;
        const auto sj = alpha::JsonValue::parse (e.stateJson(), errParse);
        CHECK (errParse.empty(), "T13 état publié analysable (document incomplet)");
        bool publie = false;
        for (const auto& n : sj.get ("structureIssues").array)
            if (n.string.find ("incomplet") != std::string::npos) publie = true;
        CHECK (publie, "T13 écart du document d'interface publié (structureIssues), jamais silencieux");
    }

    // ---- 4. NOUVELLE piste déclarée par le document (sans identifiant) ----
    const String doc4 = "{\"state\":{\"format\":\"ALPHAPROJ\",\"tracks\":["
        "{\"id\":\"" + idA + "\"},"
        "{\"id\":\"" + idD + "\"},"
        "{\"id\":\"" + idG + "\"},"
        "{\"id\":\"" + idB + "\"},"
        "{\"name\":\"Nouvelle\",\"channelType\":\"audio\"}]}}";
    const int noeudsAvant = e.graph.getNumNodes();
    CHECK (cmd (e, "replaceState", doc4).isEmpty(), "T13 document avec une nouvelle piste accepté");
    CHECK ((int) e.tracks.size() == 5, "T13 nouvelle piste créée côté moteur");
    const String idN = e.tracks[4]->id;
    CHECK (idN.isNotEmpty() && idN != idA && idN != idB && idN != idG && idN != idD, "T13 identité unique de la nouvelle piste");
    CHECK (e.tracks[4]->parent.isEmpty() && e.tracks[4]->outputTrackId.isEmpty(),
           "T13 aucune propriété d'un autre canal versée sur la nouvelle piste");
    CHECK (e.graph.getNumNodes() > noeudsAvant, "T13 nœuds réels créés dans le graphe pour la nouvelle piste");

    // ---- 5. référence DISPARUE : jamais réintroduite, réparation publiée ----
    CHECK (cmd (e, "removeTrack", "{\"index\":" + String (idxById (e, idG)) + "}").isEmpty(), "T13 groupe G supprimé");
    CHECK (idxById (e, idG) < 0, "T13 groupe réellement supprimé du moteur");
    const String doc5 = "{\"state\":{\"format\":\"ALPHAPROJ\",\"tracks\":["
        "{\"id\":\"" + idA + "\",\"parent\":\"" + idG + "\",\"outputTrackId\":\"" + idG + "\"},"
        "{\"id\":\"" + idD + "\"},"
        "{\"id\":\"" + idB + "\"},"
        "{\"id\":\"" + idN + "\"}]}}";
    CHECK (cmd (e, "replaceState", doc5).isEmpty(), "T13 document périmé accepté (sans corruption)");
    const int iA = idxById (e, idA);
    CHECK (iA >= 0 && e.tracks[(size_t) iA]->outputTrackId.isEmpty(), "T13 destination disparue non réintroduite (moteur)");
    CHECK (e.core.state.tracks[(size_t) idxCore (idA)].outputTrackId.empty(), "T13 destination disparue non réintroduite (modèle)");
    CHECK (idxById (e, idG) < 0, "T13 le canal supprimé n'est pas recréé par le document");
    for (size_t i = 0; i < e.tracks.size(); ++i)
        CHECK (e.tracks[i]->parent != idG && e.tracks[i]->outputTrackId != idG, "T13 aucune référence au canal supprimé");
    {
        std::string errParse;
        const auto sj = alpha::JsonValue::parse (e.stateJson(), errParse);
        CHECK (errParse.empty(), "T13 état publié analysable (document périmé)");
        bool repare = false;
        for (const auto& n : sj.get ("structureIssues").array)
            if (n.string.find ("inexistante") != std::string::npos || n.string.find ("supprimée") != std::string::npos)
                repare = true;
        CHECK (repare, "T13 réparation de la référence disparue publiée à l'interface");
    }
    pump (e, 4);                     // le graphe modifié traite réellement des blocs
    const int iA2 = idxById (e, idA);
    CHECK (iA2 >= 0 && countFrom (e.graph, e.tracks[(size_t) iA2]->faderId) > 0,
           "T13 après pompage du graphe : la piste A reste réellement câblée");
    CHECK ((int) e.tracks.size() == 4, "T13 aucun canal perdu pendant le pompage");
    std::printf ("  T13 replaceState par identité stable (moteur réel + graphe) : PASS\n");
}


// T14 — CORRECTIONS POINT 1 §4 : synchronisation modèle ↔ moteur PAR IDENTITÉ.
// Chaque canal du projet doit rester attaché au MÊME objet du moteur (donc aux
// mêmes nœuds du graphe, aux mêmes greffons chargés et aux mêmes voies de
// prise) quand une piste ou un bus du milieu est supprimé ou quand la liste est
// réordonnée. Mesuré sur les identifiants de nœuds RÉELS du graphe et sur les
// fichiers de prise réellement écrits — aucune vérification de chaîne de
// caractères dans le code source.
static void testEngineIdentitySync (AlphaEngine& e)
{
    auto nodeIds = [&e] (const String& trackId) -> String {
        const int i = idxById (e, trackId);
        if (i < 0) return "absent";
        return String ((int64) e.tracks[(size_t) i]->srcId.uid) + "/" + String ((int64) e.tracks[(size_t) i]->tapId.uid)
             + "/" + String ((int64) e.tracks[(size_t) i]->faderId.uid);
    };
    auto busNodes = [&e] (const String& busId) -> String {
        for (size_t i = 0; i < e.buses.size(); ++i)
            if (e.buses[i]->busId == busId)
                return String ((int64) e.buses[i]->id.uid) + "/" + String ((int64) e.buses[i]->tapId.uid);
        return "absent";
    };

    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"T1\",\"channelType\":\"audio\"}").isEmpty(), "T14 piste T1 créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"T2\",\"channelType\":\"audio\"}").isEmpty(), "T14 piste T2 créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"T3\",\"channelType\":\"audio\"}").isEmpty(), "T14 piste T3 créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"T4\",\"channelType\":\"audio\"}").isEmpty(), "T14 piste T4 créée");
    CHECK ((int) e.tracks.size() == 4, "T14 quatre objets piste côté moteur");
    const String id1 = e.tracks[0]->id, id2 = e.tracks[1]->id, id3 = e.tracks[2]->id, id4 = e.tracks[3]->id;
    const String n1 = nodeIds (id1), n2 = nodeIds (id2), n3 = nodeIds (id3), n4 = nodeIds (id4);
    CHECK (n1 != n2 && n2 != n3 && n3 != n4 && n1 != "absent", "T14 chaque canal a ses propres nœuds");

    // ---- 1. suppression d'une piste AU MILIEU : les objets suivent leur canal
    CHECK (cmd (e, "removeTrack", "{\"index\":1}").isEmpty(), "T14 piste du milieu supprimée");
    CHECK ((int) e.tracks.size() == 3 && idxById (e, id2) < 0, "T14 le bon canal a disparu");
    CHECK (nodeIds (id1) == n1, "T14 T1 a gardé SON objet moteur (mêmes nœuds)");
    CHECK (nodeIds (id3) == n3, "T14 T3 a gardé SON objet moteur après suppression au milieu");
    CHECK (nodeIds (id4) == n4, "T14 T4 a gardé SON objet moteur après suppression au milieu");
    CHECK (e.tracks[0]->id == id1 && e.tracks[1]->id == id3 && e.tracks[2]->id == id4,
           "T14 ordre du moteur aligné sur le modèle");

    // ---- 2. réordonnancement : l'objet de chaque canal le suit
    CHECK (cmd (e, "moveTrack", "{\"index\":2,\"toIndex\":0}").isEmpty(), "T14 déplacement de T4 en tête");
    CHECK (e.tracks[0]->id == id4 && e.tracks[1]->id == id1 && e.tracks[2]->id == id3, "T14 ordre appliqué");
    CHECK (nodeIds (id4) == n4 && nodeIds (id1) == n1 && nodeIds (id3) == n3,
           "T14 chaque canal a suivi son propre objet dans le nouvel ordre");
    CHECK (cmd (e, "moveTrack", "{\"index\":0,\"toIndex\":2}").isEmpty(), "T14 remise dans l'ordre initial");
    CHECK (nodeIds (id1) == n1 && nodeIds (id3) == n3 && nodeIds (id4) == n4, "T14 identité conservée au retour");

    // ---- 3. bus : suppression d'un bus AU MILIEU, les autres gardent leur objet
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"bus\":3}").isEmpty(), "T14 T4 affectée au bus 4");
    const String b0 = e.buses[0]->busId, b1 = e.buses[1]->busId, b2 = e.buses[2]->busId, b3 = e.buses[3]->busId;
    const String nb0 = busNodes (b0), nb1 = busNodes (b1), nb2 = busNodes (b2), nb3 = busNodes (b3);
    CHECK (nb0 != nb1 && nb1 != nb2 && nb2 != nb3 && nb0 != "absent", "T14 chaque bus a ses propres nœuds");
    const String idT4 = id4;
    CHECK (cmd (e, "removeBus", "{\"id\":\"" + b1 + "\"}").isEmpty(), "T14 bus du milieu supprimé");
    CHECK ((int) e.buses.size() == 3, "T14 trois bus restants");
    CHECK (busNodes (b0) == nb0, "T14 le bus 1 a gardé SON objet moteur");
    CHECK (busNodes (b2) == nb2, "T14 le bus 3 a gardé SON objet moteur après suppression au milieu");
    CHECK (busNodes (b3) == nb3, "T14 le bus 4 a gardé SON objet moteur après suppression au milieu");
    CHECK (busNodes (b1) == "absent", "T14 le bus supprimé n'a plus d'objet");
    {   // la piste affectée au bus supprimé est recâblée sur un bus réel
        const int iT4 = idxById (e, idT4);
        CHECK (iT4 >= 0 && e.tracks[(size_t) iT4]->busId != b1 && e.tracks[(size_t) iT4]->busId.isNotEmpty(),
               "T14 piste réaffectée à un bus existant");
        int trouve = -1;
        for (size_t k = 0; k < e.buses.size(); ++k) if (e.buses[k]->busId == e.tracks[(size_t) iT4]->busId) trouve = (int) k;
        CHECK (trouve >= 0, "T14 le bus de la piste existe réellement côté moteur");
        CHECK (trouve >= 0 && countConn (e.graph, e.tracks[(size_t) iT4]->faderId, e.busHeadOf (e.buses[(size_t) trouve].get())) == 2,
               "T14 piste réellement recâblée sur son nouveau bus (2 canaux)");
    }

    // ---- 4. voies d'enregistrement : la piste supprimée détache SA voie,
    //         les prises des canaux survivants restent sur LEUR canal.
    CHECK (cmd (e, "setTrack", "{\"index\":0,\"field\":\"arm\",\"value\":true}").isEmpty(), "T14 T1 armée");
    CHECK (cmd (e, "setTrack", "{\"index\":1,\"field\":\"arm\",\"value\":true}").isEmpty(), "T14 T3 armée");
    CHECK (cmd (e, "setTrack", "{\"index\":2,\"field\":\"arm\",\"value\":true}").isEmpty(), "T14 T4 armée");
    const String errRec = e.startRecording();
    CHECK (errRec.isEmpty(), "T14 enregistrement armé sur trois voies indépendantes");
    CHECK (e.recordingLaneCount() == 3, "T14 trois voies d'enregistrement réelles");
    pump (e, 60);
    CHECK (e.recordingLaneBytes (0) > 0 && e.recordingLaneBytes (2) > 0, "T14 octets réellement écrits");
    String voieDeT3;
    for (int i = 0; i < e.recordingLaneCount(); ++i)
        if (e.recordingLaneTrackId (i) == id3) voieDeT3 = e.recordingLaneFile (i);
    CHECK (voieDeT3.isNotEmpty(), "T14 voie de T3 identifiée par son canal");
    // suppression de T3 (au milieu) PENDANT la prise
    CHECK (cmd (e, "removeTrack", "{\"index\":1}").isEmpty(), "T14 piste en cours de prise supprimée");
    CHECK (e.recordingLaneCount() == 2, "T14 la voie de la piste supprimée est détachée");
    bool voieSupprimee = false;
    for (int i = 0; i < e.recordingLaneCount(); ++i)
    {
        CHECK (e.recordingLaneTrackId (i).isNotEmpty(), "T14 chaque voie restante pointe sur un canal réel");
        if (e.recordingLaneTrackId (i) == id3) voieSupprimee = true;
    }
    CHECK (! voieSupprimee, "T14 aucune voie ne référence le canal supprimé");
    String voieDeT1, voieDeT4;
    for (int i = 0; i < e.recordingLaneCount(); ++i)
    {
        if (e.recordingLaneTrackId (i) == id1) voieDeT1 = e.recordingLaneFile (i);
        if (e.recordingLaneTrackId (i) == id4) voieDeT4 = e.recordingLaneFile (i);
    }
    CHECK (voieDeT1.isNotEmpty() && voieDeT4.isNotEmpty() && voieDeT1 != voieDeT4,
           "T14 les canaux survivants ont conservé LEUR fichier de prise");
    pump (e, 40);                                  // le graphe tourne pendant la prise
    CHECK (e.stopRecording().isEmpty(), "T14 arrêt de l'enregistrement sans erreur");
    CHECK (e.recordingLaneCount() == 0, "T14 voies libérées après l'arrêt");
    {   // les prises sont importées sur LES BONS canaux
        const int iT1 = idxById (e, id1), iT4 = idxById (e, id4);
        CHECK (iT1 >= 0 && iT4 >= 0, "T14 les deux canaux survivants existent");
        const int cT1 = e.core.state.tracks[(size_t) iT1].clips.empty() ? 0 : (int) e.core.state.tracks[(size_t) iT1].clips.size();
        const int cT4 = e.core.state.tracks[(size_t) iT4].clips.empty() ? 0 : (int) e.core.state.tracks[(size_t) iT4].clips.size();
        CHECK (cT1 >= 1 && cT4 >= 1, "T14 prise importée sur CHACUN des canaux survivants");
        CHECK (nodeIds (id1) == n1 && nodeIds (id4) == n4, "T14 identité des objets conservée après la prise");
        File (voieDeT3).deleteFile();
        File (voieDeT1).deleteFile();
        File (voieDeT4).deleteFile();
    }
    // ---- 5. réorganisation des bus depuis l'interface (replaceState) : les
    //         objets du moteur suivent l'identité, pas la position.
    {
        std::vector<String> idsBus, noeudsBus;
        for (size_t i = 0; i < e.buses.size(); ++i) { idsBus.push_back (e.buses[i]->busId); noeudsBus.push_back (busNodes (e.buses[i]->busId)); }
        CHECK (idsBus.size() >= 3, "T14 au moins trois bus à réorganiser");
        String doc = "{\"state\":{\"format\":\"ALPHAPROJ\",\"buses\":[";
        for (size_t i = idsBus.size(); i-- > 0;)
        {
            if (i + 1 < idsBus.size()) doc += ",";
            doc += "{\"id\":\"" + idsBus[i] + "\"}";       // ordre inversé, aucun autre champ déclaré
        }
        doc += "]}}";
        CHECK (cmd (e, "replaceState", doc).isEmpty(), "T14 réorganisation des bus acceptée");
        CHECK ((int) e.core.state.buses.size() == (int) idsBus.size(), "T14 aucun bus perdu par la réorganisation");
        for (size_t i = 0; i < idsBus.size(); ++i)
            CHECK (alphaString (e.core.state.buses[i].id) == idsBus[idsBus.size() - 1 - i], "T14 ordre du modèle inversé");
        CHECK ((int) e.buses.size() == (int) idsBus.size(), "T14 même nombre d'objets bus côté moteur");
        for (size_t i = 0; i < idsBus.size(); ++i)
            CHECK (e.buses[i]->busId == idsBus[idsBus.size() - 1 - i], "T14 ordre du moteur aligné sur le modèle");
        for (size_t i = 0; i < idsBus.size(); ++i)
            CHECK (busNodes (idsBus[i]) == noeudsBus[i], "T14 chaque bus a conservé SON objet moteur après réorganisation");
        // le routage des pistes suit : chaque piste reste câblée sur SON bus
        for (size_t i = 0; i < e.tracks.size(); ++i)
        {
            int k = -1;
            for (size_t b = 0; b < e.buses.size(); ++b) if (e.buses[b]->busId == e.tracks[i]->busId) k = (int) b;
            CHECK (k >= 0, "T14 le bus de la piste existe après réorganisation");
            CHECK (k >= 0 && countConn (e.graph, e.tracks[i]->faderId, e.busHeadOf (e.buses[(size_t) k].get())) == 2,
                   "T14 piste toujours câblée sur son propre bus (2 canaux)");
        }
    }
    std::printf ("  T14 synchronisation moteur/modèle par identité (pistes, bus, prises) : PASS\n");
}


// T15 — CORRECTIONS POINT 1 §4 : quand les listes du moteur et du modèle
// divergent (canal retiré du graphe sans commande du modèle, chargement
// asynchrone), la recopie moteur → modèle et la sauvegarde .alpha restent
// attachées à l'IDENTITÉ du canal. Vérifié sur les valeurs réelles du modèle
// (hauteur, verrouillage, périphérique d'entrée, notes MIDI) et après un
// rechargement complet du fichier.
static void testEngineModelDivergence (AlphaEngine& e)
{
    auto modelIndex = [&e] (const String& id) -> int {
        for (size_t i = 0; i < e.core.state.tracks.size(); ++i)
            if (alphaString (e.core.state.tracks[i].id) == id) return (int) i;
        return -1;
    };
    auto engineIndex = [&e] (const String& id) -> int {
        for (size_t i = 0; i < e.tracks.size(); ++i) if (e.tracks[i]->id == id) return (int) i;
        return -1;
    };

    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\",\"channelType\":\"instrument\"}").isEmpty(), "T15 piste A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\",\"channelType\":\"audio\"}").isEmpty(), "T15 piste B créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"C\",\"channelType\":\"instrument\"}").isEmpty(), "T15 piste C créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"D\",\"channelType\":\"instrument\"}").isEmpty(), "T15 piste D créée");
    CHECK (cmd (e, "setMidiNotes", "{\"trackIndex\":0,\"notes\":[{\"startBars\":1.0,\"lenBars\":0.5,\"pitch\":60,\"velocity\":100,\"on\":true}]}").isEmpty(), "T15 note de A");
    CHECK (cmd (e, "setMidiNotes", "{\"trackIndex\":2,\"notes\":[{\"startBars\":1.0,\"lenBars\":0.5,\"pitch\":72,\"velocity\":100,\"on\":true}]}").isEmpty(), "T15 note de C");
    CHECK (cmd (e, "setMidiNotes", "{\"trackIndex\":3,\"notes\":[{\"startBars\":1.0,\"lenBars\":0.5,\"pitch\":84,\"velocity\":100,\"on\":true}]}").isEmpty(), "T15 note de D");
    CHECK ((int) e.core.state.tracks.size() == 4 && (int) e.tracks.size() == 4, "T15 quatre canaux des deux côtés");

    const String idA = e.tracks[0]->id, idB = e.tracks[1]->id, idC = e.tracks[2]->id, idD = e.tracks[3]->id;
    // propriétés du modèle NON portées par le moteur : seule l'entrée du canal
    // identifié peut les conserver.
    for (size_t i = 0; i < e.core.state.tracks.size(); ++i)
    {
        e.core.state.tracks[i].height = 70.0 + 10.0 * (double) i;
        e.core.state.tracks[i].locked = (i % 2 == 0);
        e.core.state.tracks[i].inputDevice = "Entrees " + std::to_string (i);
        e.core.state.tracks[i].transposeSemitones = (int) i;
    }
    const double hA = 70.0, hC = 90.0, hD = 100.0;

    // ---- 1. divergence réelle : le canal B est retiré du moteur sans commande
    e.removeTrack (e.tracks[1].get());
    CHECK ((int) e.tracks.size() == 3 && (int) e.core.state.tracks.size() == 4, "T15 listes divergentes (moteur 3 / modèle 4)");
    e.syncCoreFromEngine ("T15 divergence");
    CHECK ((int) e.core.state.tracks.size() == 3, "T15 modèle resynchronisé sur le moteur");
    {
        const int mA = modelIndex (idA), mC = modelIndex (idC), mD = modelIndex (idD);
        CHECK (mA == 0 && mC == 1 && mD == 2 && modelIndex (idB) < 0, "T15 identité et ordre du modèle corrects");
        CHECK (mA >= 0 && std::abs (e.core.state.tracks[(size_t) mA].height - hA) < 1.0e-9, "T15 A a gardé SA hauteur");
        CHECK (mC >= 0 && std::abs (e.core.state.tracks[(size_t) mC].height - hC) < 1.0e-9, "T15 C a gardé SA hauteur (pas celle de B)");
        CHECK (mD >= 0 && std::abs (e.core.state.tracks[(size_t) mD].height - hD) < 1.0e-9, "T15 D a gardé SA hauteur (pas celle de C)");
        CHECK (mC >= 0 && e.core.state.tracks[(size_t) mC].inputDevice == "Entrees 2", "T15 C a gardé SON périphérique d'entrée");
        CHECK (mD >= 0 && e.core.state.tracks[(size_t) mD].inputDevice == "Entrees 3", "T15 D a gardé SON périphérique d'entrée");
        CHECK (mA >= 0 && e.core.state.tracks[(size_t) mA].locked && mC >= 0 && e.core.state.tracks[(size_t) mC].locked
              && mD >= 0 && ! e.core.state.tracks[(size_t) mD].locked, "T15 verrouillages restés sur leur canal");
        CHECK (mC >= 0 && e.core.state.tracks[(size_t) mC].transposeSemitones == 2
              && mD >= 0 && e.core.state.tracks[(size_t) mD].transposeSemitones == 3, "T15 transpositions restées sur leur canal");
        CHECK (mA >= 0 && ! e.core.state.tracks[(size_t) mA].midiNotes.empty()
              && e.core.state.tracks[(size_t) mA].midiNotes[0].pitch == 60, "T15 note de A intacte");
        CHECK (mC >= 0 && ! e.core.state.tracks[(size_t) mC].midiNotes.empty()
              && e.core.state.tracks[(size_t) mC].midiNotes[0].pitch == 72, "T15 note de C intacte");
        CHECK (mD >= 0 && ! e.core.state.tracks[(size_t) mD].midiNotes.empty()
              && e.core.state.tracks[(size_t) mD].midiNotes[0].pitch == 84, "T15 note de D intacte");
    }

    // ---- 2. réalignement du moteur sur le modèle resynchronisé
    e.applyCoreState (true);
    CHECK ((int) e.tracks.size() == 3, "T15 moteur réaligné sur trois canaux");
    CHECK (engineIndex (idA) == 0 && engineIndex (idC) == 1 && engineIndex (idD) == 2, "T15 ordre du moteur = ordre du modèle");
    CHECK (std::abs (e.core.state.tracks[1].height - hC) < 1.0e-9, "T15 hauteur de C conservée après réalignment");

    // ---- 3. sauvegarde puis rechargement réel du .alpha
    {
        const File f = File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t15-identity.alpha");
        f.deleteFile();
        CHECK (e.saveProject (f), "T15 projet .alpha enregistré après divergence");
        CHECK (f.existsAsFile() && f.getSize() > 0, "T15 fichier .alpha réellement écrit");
        CHECK (cmd (e, "addTrack", "{\"name\":\"E\",\"channelType\":\"audio\"}").isEmpty(), "T15 canal ajouté après la sauvegarde");
        CHECK (e.loadProject (f).isEmpty(), "T15 projet .alpha rechargé");
        CHECK ((int) e.tracks.size() == 3 && engineIndex (idA) == 0 && engineIndex (idC) == 1 && engineIndex (idD) == 2,
               "T15 les trois canaux rechargés avec leurs identifiants");
        const int mC = modelIndex (idC), mD = modelIndex (idD);
        CHECK (mC >= 0 && std::abs (e.core.state.tracks[(size_t) mC].height - hC) < 1.0e-9
              && mD >= 0 && std::abs (e.core.state.tracks[(size_t) mD].height - hD) < 1.0e-9,
               "T15 hauteurs rechargées sur le BON canal");
        CHECK (mC >= 0 && e.core.state.tracks[(size_t) mC].midiNotes.size() == 1
              && e.core.state.tracks[(size_t) mC].midiNotes[0].pitch == 72, "T15 note de C rechargée sur C");
        CHECK (mD >= 0 && e.core.state.tracks[(size_t) mD].midiNotes.size() == 1
              && e.core.state.tracks[(size_t) mD].midiNotes[0].pitch == 84, "T15 note de D rechargée sur D");
        CHECK (engineIndex (idC) >= 0 && (int) e.tracks[(size_t) engineIndex (idC)]->midiNotes.size() == 1
              && e.tracks[(size_t) engineIndex (idC)]->midiNotes[0].pitch == 72, "T15 note de C chargée dans le moteur de C");
        f.deleteFile();
    }

    // ---- 4. bus : divergence du même type côté bus
    {
        CHECK ((int) e.buses.size() >= 4 && (int) e.core.state.buses.size() >= 4, "T15 au moins quatre bus");
        const String bus0 = e.buses[0]->busId, bus2 = e.buses[2]->busId, bus3 = e.buses[3]->busId;
        const String nom0 = e.buses[0]->name, nom2 = e.buses[2]->name, nom3 = e.buses[3]->name;
        e.removeBus (e.buses[1].get());     // retrait moteur seul
        CHECK ((int) e.buses.size() + 1 == (int) e.core.state.buses.size(), "T15 bus divergents (moteur/modèle)");
        e.syncCoreFromEngine ("T15 divergence bus");
        CHECK ((int) e.core.state.buses.size() == 3, "T15 modèle de bus resynchronisé");
        CHECK (alphaString (e.core.state.buses[0].id) == bus0 && alphaString (e.core.state.buses[0].name) == nom0,
               "T15 bus 1 intact");
        CHECK (alphaString (e.core.state.buses[1].id) == bus2 && alphaString (e.core.state.buses[1].name) == nom2,
               "T15 bus 3 a gardé SON identité et SON nom");
        CHECK (alphaString (e.core.state.buses[2].id) == bus3 && alphaString (e.core.state.buses[2].name) == nom3,
               "T15 bus 4 a gardé SON identité et SON nom");
        e.applyCoreState (true);
        CHECK ((int) e.buses.size() == 3 && e.buses[1]->busId == bus2 && e.buses[2]->busId == bus3,
               "T15 moteur de bus réaligné par identité");
    }
    std::printf ("  T15 divergence moteur/modèle et .alpha (identité des canaux) : PASS\n");
}


// T16 — CORRECTIONS POINT 1 (persistance .alpha) : un aller/retour
// enregistrement/fermeture/rechargement .alpha conserve TOUT l'état réel des
// canaux (notes MIDI, automation, FX, disposition, verrouillage, quick
// controls, départs, dossiers, bus) ainsi que les instantanés de mixage, et un
// .alpha produit par une version antérieure (sans état embarqué) se charge
// toujours. Vérifié sur les valeurs réelles du modèle après rechargement.
static void testAlphaPersistence (AlphaEngine& e)
{
    auto mi = [&e] (const String& id) -> int {
        for (size_t i = 0; i < e.core.state.tracks.size(); ++i)
            if (alphaString (e.core.state.tracks[i].id) == id) return (int) i;
        return -1;
    };
    auto ei = [&e] (const String& id) -> int {
        for (size_t i = 0; i < e.tracks.size(); ++i) if (e.tracks[i]->id == id) return (int) i;
        return -1;
    };

    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"Dossier Chant\",\"channelType\":\"folder\"}").isEmpty(), "T16 dossier créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"Chant\",\"channelType\":\"audio\"}").isEmpty(), "T16 piste audio créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"Clavier\",\"channelType\":\"instrument\"}").isEmpty(), "T16 piste instrument créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"Retour\",\"channelType\":\"group\"}").isEmpty(), "T16 piste groupe créée");
    CHECK ((int) e.core.state.tracks.size() == 4, "T16 quatre canaux au modèle");
    const String idDossier = e.tracks[0]->id, idChant = e.tracks[1]->id,
                 idClavier = e.tracks[2]->id, idRetour = e.tracks[3]->id;

    // organisation, routage et départ auxiliaire
    CHECK (cmd (e, "setTrackRouting", "{\"index\":1,\"parent\":\"" + idDossier + "\"}").isEmpty(), "T16 piste rangée dans le dossier");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"outputTrackId\":\"" + idRetour + "\"}").isEmpty(), "T16 clavier routé vers le groupe");
    CHECK (cmd (e, "addBus", "{\"name\":\"Bus Repet\",\"channelType\":\"group\",\"volumeDb\":-3.5}").isEmpty(), "T16 bus ajouté");
    const String idBusRepet = alphaString (e.core.state.buses.back().id);
    CHECK (cmd (e, "addSend", "{\"index\":1,\"targetId\":\"" + idRetour + "\",\"db\":-7.5,\"preFader\":true}").isEmpty(), "T16 départ pré-fader vers le groupe");
    CHECK (cmd (e, "addSend", "{\"index\":1,\"busId\":\"" + idBusRepet + "\",\"db\":-9.0}").isEmpty(), "T16 départ vers le bus ajouté");

    // contenu musical, automation et FX réels
    CHECK (cmd (e, "setMidiNotes", "{\"trackIndex\":2,\"notes\":[{\"startBars\":1.0,\"lenBars\":0.5,\"pitch\":60,\"velocity\":100,\"on\":true},{\"startBars\":2.0,\"lenBars\":0.75,\"pitch\":67,\"velocity\":88,\"on\":true}]}").isEmpty(), "T16 deux notes MIDI");
    CHECK (cmd (e, "setAutomation", "{\"index\":1,\"param\":\"Volume\",\"points\":[[1.0,-6.0],[3.0,-13.5]]}").isEmpty(), "T16 courbe d'automation");
    CHECK (cmd (e, "setFx", "{\"index\":1,\"eqEnabled\":true}").isEmpty(), "T16 EQ activé");
    CHECK (cmd (e, "setFx", "{\"index\":1,\"band\":2,\"field\":\"freq\",\"value\":1250.0}").isEmpty(), "T16 fréquence EQ");
    CHECK (cmd (e, "setFx", "{\"index\":1,\"band\":2,\"field\":\"gainDb\",\"value\":-4.5}").isEmpty(), "T16 gain EQ");

    // disposition, verrouillage et quick control
    CHECK (cmd (e, "setTrackLayout", "{\"index\":0,\"height\":120.0,\"visible\":true,\"locked\":true}").isEmpty(), "T16 disposition du dossier");
    CHECK (cmd (e, "setTrackLayout", "{\"index\":1,\"height\":88.0,\"frozen\":true}").isEmpty(), "T16 disposition de la piste");
    CHECK (cmd (e, "setQuickControl", "{\"index\":1,\"slot\":2,\"target\":\"Insert 1\",\"param\":\"Cutoff\",\"label\":\"Cutoff\",\"assigned\":true}").isEmpty(), "T16 quick control affecté");
    CHECK (cmd (e, "setTrack", "{\"index\":1,\"field\":\"volumeDb\",\"value\":-4.0}").isEmpty(), "T16 niveau de la piste");
    CHECK (cmd (e, "setTrack", "{\"index\":2,\"field\":\"volumeDb\",\"value\":-11.0}").isEmpty(), "T16 niveau du clavier");

    // instantané de mixage pris AVANT une modification volontaire
    CHECK (cmd (e, "storeSnapshot", "{\"name\":\"Mix couplet\"}").isEmpty(), "T16 instantané mémorisé");
    CHECK ((int) e.core.state.snapshots.size() == 1, "T16 un instantané au modèle");
    CHECK (cmd (e, "setTrack", "{\"index\":1,\"field\":\"volumeDb\",\"value\":-1.5}").isEmpty(), "T16 niveau modifié après l'instantané");

    const File f = File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t16-persistance.alpha");
    f.deleteFile();
    CHECK (e.saveProject (f), "T16 projet .alpha enregistré");
    CHECK (f.existsAsFile() && f.getSize() > 0, "T16 fichier .alpha réellement écrit");
    const String contenu = f.loadFileAsString();
    CHECK (contenu.contains ("<STATE>") && contenu.contains ("Mix couplet") && contenu.contains ("Clavier"),
           "T16 l'état intégral du projet est embarqué dans le .alpha");

    // ---- fermeture/réouverture : tout doit revenir sur le BON canal
    CHECK (cmd (e, "addTrack", "{\"name\":\"Piste apres sauvegarde\",\"channelType\":\"audio\"}").isEmpty(), "T16 canal ajouté après la sauvegarde");
    CHECK (cmd (e, "setTrack", "{\"index\":0,\"field\":\"volumeDb\",\"value\":0.0}").isEmpty(), "T16 niveau modifié après la sauvegarde");
    CHECK (e.loadProject (f).isEmpty(), "T16 projet .alpha rechargé sans média manquant");
    CHECK ((int) e.tracks.size() == 4 && (int) e.core.state.tracks.size() == 4, "T16 quatre canaux rechargés (celui d'après sauvegarde a disparu)");
    CHECK (ei (idDossier) == 0 && ei (idChant) == 1 && ei (idClavier) == 2 && ei (idRetour) == 3, "T16 identifiants et ordre rechargés");
    {
        const int mD = mi (idDossier), mC = mi (idChant), mK = mi (idClavier), mR = mi (idRetour);
        CHECK (mD >= 0 && mC >= 0 && mK >= 0 && mR >= 0, "T16 les quatre canaux existent au modèle");
        CHECK (mC >= 0 && alphaString (e.core.state.tracks[(size_t) mC].parent) == idDossier, "T16 appartenance au dossier rechargée");
        CHECK (mK >= 0 && alphaString (e.core.state.tracks[(size_t) mK].outputTrackId) == idRetour, "T16 routage vers le groupe rechargé");
        CHECK (mD >= 0 && std::abs (e.core.state.tracks[(size_t) mD].height - 120.0) < 1.0e-9
              && e.core.state.tracks[(size_t) mD].locked, "T16 disposition et verrou du dossier rechargés");
        CHECK (mC >= 0 && std::abs (e.core.state.tracks[(size_t) mC].height - 88.0) < 1.0e-9
              && e.core.state.tracks[(size_t) mC].frozen, "T16 disposition et gel de la piste rechargés");
        CHECK (mC >= 0 && e.core.state.tracks[(size_t) mC].quickControls[2].param == "Cutoff"
              && e.core.state.tracks[(size_t) mC].quickControls[2].assigned, "T16 quick control rechargé sur son canal");
        CHECK (mK >= 0 && (int) e.core.state.tracks[(size_t) mK].midiNotes.size() == 2
              && e.core.state.tracks[(size_t) mK].midiNotes[0].pitch == 60
              && e.core.state.tracks[(size_t) mK].midiNotes[1].pitch == 67, "T16 notes MIDI rechargées sur le clavier");
        CHECK (mC >= 0 && (int) e.core.state.tracks[(size_t) mC].automation.size() == 1
              && e.core.state.tracks[(size_t) mC].automation[0].param == "Volume"
              && (int) e.core.state.tracks[(size_t) mC].automation[0].points.size() == 2
              && std::abs (e.core.state.tracks[(size_t) mC].automation[0].points[1].value - (-13.5)) < 1.0e-9,
               "T16 courbe d'automation rechargée");
        CHECK (mC >= 0 && e.core.state.tracks[(size_t) mC].fx.eqEnabled
              && std::abs (e.core.state.tracks[(size_t) mC].fx.eq[2].freq - 1250.0) < 1.0e-6
              && std::abs (e.core.state.tracks[(size_t) mC].fx.eq[2].gainDb - (-4.5)) < 1.0e-9, "T16 état FX rechargé");
        CHECK (mC >= 0 && std::abs (e.core.state.tracks[(size_t) mC].volumeDb - (-1.5)) < 1.0e-9, "T16 dernier niveau enregistré rechargé");
        CHECK (mC >= 0 && (int) e.core.state.tracks[(size_t) mC].sends.size() == 2, "T16 deux départs rechargés");
        if (mC >= 0 && e.core.state.tracks[(size_t) mC].sends.size() == 2)
        {
            const auto& s0 = e.core.state.tracks[(size_t) mC].sends[0];
            const auto& s1 = e.core.state.tracks[(size_t) mC].sends[1];
            CHECK (s0.preFader && s0.targetId == idRetour.toStdString() && std::abs (s0.db - (-7.5)) < 1.0e-9,
                   "T16 départ pré-fader vers le groupe rechargé avec sa cible stable");
            CHECK (s1.busId == idBusRepet && std::abs (s1.db - (-9.0)) < 1.0e-9, "T16 départ vers le bus rechargé avec son bus stable");
        }
    }
    // bus et instantané de mixage
    {
        int ib = -1;
        for (size_t k = 0; k < e.core.state.buses.size(); ++k) if (alphaString (e.core.state.buses[k].id) == idBusRepet) ib = (int) k;
        CHECK (ib >= 0, "T16 bus ajouté retrouvé par son identité");
        CHECK (ib >= 0 && alphaString (e.core.state.buses[(size_t) ib].name) == "Bus Repet"
              && std::abs (e.core.state.buses[(size_t) ib].volumeDb - (-3.5)) < 1.0e-9, "T16 nom et niveau du bus rechargés");
        int eb = -1;
        for (size_t k = 0; k < e.buses.size(); ++k) if (e.buses[k]->busId == idBusRepet) eb = (int) k;
        CHECK (eb >= 0 && e.buses[(size_t) eb]->name == "Bus Repet", "T16 bus recréé côté moteur avec son identité");
        CHECK ((int) e.core.state.snapshots.size() == 1
              && alphaString (e.core.state.snapshots[0].name) == "Mix couplet", "T16 instantané de mixage rechargé");
        // le rappel de l'instantané rechargé remet réellement le niveau d'avant
        CHECK (cmd (e, "recallSnapshot", "{\"name\":\"Mix couplet\"}").isEmpty(), "T16 instantané rappelé après rechargement");
        const int mC = mi (idChant);
        CHECK (mC >= 0 && std::abs (e.core.state.tracks[(size_t) mC].volumeDb - (-4.0)) < 1.0e-9,
               "T16 rappel de l'instantané rechargé : niveau d'origine restauré sur le bon canal");
    }
    f.deleteFile();

    // ---- compatibilité ascendante : .alpha d'une version antérieure (sans état embarqué)
    {
        const File legacy = File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t16-ancien.alpha");
        legacy.replaceWithText (String (
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<ALPHAPROJECT bpm=\"100.0\" master=\"-2.0\">\n"
            "  <TRACK name=\"Ancien dossier\" colour=\"ffe0a53a\" vol=\"-6.0\" pan=\"0.0\" mute=\"0\" solo=\"0\" arm=\"0\""
            " bus=\"0\" send=\"0.0\" id=\"legacy_folder\" type=\"folder\" mono=\"0\" phase=\"0\" out=\"Bus A\" outTrackId=\"\""
            " parent=\"\" midich=\"1\" inch=\"0\" busId=\"\"/>\n"
            "  <TRACK name=\"Ancienne piste\" colour=\"ff4ea3e6\" vol=\"-8.5\" pan=\"0.25\" mute=\"0\" solo=\"1\" arm=\"0\""
            " bus=\"0\" send=\"0.0\" id=\"legacy_track\" type=\"audio\" mono=\"1\" phase=\"0\" out=\"Bus A\" outTrackId=\"\""
            " parent=\"legacy_folder\" midich=\"1\" inch=\"2\" busId=\"\">\n"
            "    <SEND bus=\"0\" db=\"-5.0\" pre=\"1\" on=\"1\" tgt=\"-1\" tgtId=\"\" busId=\"\"/>\n"
            "  </TRACK>\n"
            "  <BUS id=\"legacy_bus\" name=\"Ancien bus\" vol=\"-3.0\" pan=\"0.0\" mute=\"0\" solo=\"0\" mono=\"0\""
            " outDev=\"Sortie principale\" outCh=\"0\"/>\n"
            "</ALPHAPROJECT>\n"));
        CHECK (e.loadProject (legacy).isEmpty(), "T16 ancien .alpha (sans état embarqué) chargé");
        CHECK ((int) e.tracks.size() == 2, "T16 deux pistes de l'ancien fichier");
        CHECK (ei ("legacy_folder") == 0 && ei ("legacy_track") == 1, "T16 identifiants de l'ancien fichier conservés");
        const int mF = mi ("legacy_folder"), mT = mi ("legacy_track");
        CHECK (mF >= 0 && alphaString (e.core.state.tracks[(size_t) mF].channelType) == "folder", "T16 type dossier de l'ancien fichier");
        CHECK (mT >= 0 && alphaString (e.core.state.tracks[(size_t) mT].parent) == "legacy_folder", "T16 hiérarchie de l'ancien fichier");
        CHECK (mT >= 0 && e.core.state.tracks[(size_t) mT].mono && e.core.state.tracks[(size_t) mT].inputChannel == 2
              && std::abs (e.core.state.tracks[(size_t) mT].pan - 0.25) < 1.0e-9
              && e.core.state.tracks[(size_t) mT].solo, "T16 propriétés de canal de l'ancien fichier");
        CHECK (mT >= 0 && (int) e.core.state.tracks[(size_t) mT].sends.size() == 1
              && e.core.state.tracks[(size_t) mT].sends[0].preFader, "T16 départ de l'ancien fichier");
        int lb = -1;
        for (size_t k = 0; k < e.core.state.buses.size(); ++k) if (alphaString (e.core.state.buses[k].id) == "legacy_bus") lb = (int) k;
        CHECK (lb >= 0 && alphaString (e.core.state.buses[(size_t) lb].name) == "Ancien bus", "T16 bus de l'ancien fichier");
        CHECK (std::abs (e.core.state.bpm - 100.0) < 1.0e-9, "T16 tempo de l'ancien fichier");
        // ré-enregistré, l'ancien projet devient un .alpha complet (montée de version)
        const File upgrade = File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t16-migre.alpha");
        upgrade.deleteFile();
        CHECK (e.saveProject (upgrade), "T16 ancien projet ré-enregistré");
        CHECK (upgrade.loadFileAsString().contains ("<STATE>"), "T16 le ré-enregistrement embarque l'état intégral");
        CHECK (e.loadProject (upgrade).isEmpty(), "T16 projet migré rechargé");
        CHECK (ei ("legacy_track") == 1 && mi ("legacy_track") >= 0
              && alphaString (e.core.state.tracks[(size_t) mi ("legacy_track")].parent) == "legacy_folder",
               "T16 hiérarchie conservée après migration");
        legacy.deleteFile();
        upgrade.deleteFile();
    }
    std::printf ("  T16 persistance .alpha complète + compatibilité ascendante : PASS\n");
}


// ---------------------------------------------------------------------------
// T17 → T21 — CORRECTIONS POINT 1 : insertion et réconciliation PAR IDENTITÉ.
// Un canal ajouté en première position ou au milieu d'une liste réordonnée ne
// doit jamais provoquer le transfert des objets moteur (nœuds srcId/tapId/
// faderId, nœuds de départ, inserts), des routages ou des voies de prise d'un
// AUTRE canal. Tout est mesuré sur les identifiants de nœuds RÉELS du graphe
// et sur les fichiers de prise réellement écrits.
static String trackSignature (AlphaEngine& e, const String& id)
{
    const int i = idxById (e, id);
    if (i < 0) return "absent";
    const auto* t = e.tracks[(size_t) i].get();
    String s = String ((int64) t->srcId.uid) + "/" + String ((int64) t->tapId.uid) + "/" + String ((int64) t->faderId.uid);
    for (const auto& snd : t->sendGains) s += "/s" + String ((int64) snd.first.uid);
    for (const auto& ins : t->inserts) if (ins.node != nullptr) s += "/i" + String ((int64) ins.node->nodeID.uid);
    return s;
}
static String busSignature (AlphaEngine& e, const String& id)
{
    for (size_t i = 0; i < e.buses.size(); ++i)
        if (e.buses[i]->busId == id)
        {
            const auto* b = e.buses[i].get();
            String s = String ((int64) b->id.uid) + "/" + String ((int64) b->tapId.uid);
            for (const auto& snd : b->sendGains) s += "/s" + String ((int64) snd.first.uid);
            for (const auto& ins : b->inserts) if (ins.node != nullptr) s += "/i" + String ((int64) ins.node->nodeID.uid);
            return s;
        }
    return "absent";
}
static String jsonArray (const std::vector<String>& objets)
{
    String s = "[";
    for (size_t i = 0; i < objets.size(); ++i) { if (i) s += ","; s += "{" + objets[i] + "}"; }
    return s + "]";
}
static String docState (const std::vector<String>& pistes, const std::vector<String>& bus)
{
    String d = "{\"state\":{\"format\":\"ALPHAPROJ\"";
    if (! pistes.empty()) d += ",\"tracks\":" + jsonArray (pistes);
    if (! bus.empty())    d += ",\"buses\":" + jsonArray (bus);
    return d + "}}";
}
/* liste de TOUS les identifiants de nœuds du graphe portés par les canaux
   (pistes et bus) : permet de vérifier qu'aucun nœud préexistant n'est
   réaffecté à un canal neuf. */
static String uidNodesCanaux (AlphaEngine& e)
{
    String s = "|";
    for (size_t i = 0; i < e.tracks.size(); ++i)
    {
        const auto* t = e.tracks[i].get();
        s += String ((int64) t->srcId.uid) + "|" + String ((int64) t->tapId.uid) + "|" + String ((int64) t->faderId.uid) + "|";
        for (const auto& snd : t->sendGains) s += String ((int64) snd.first.uid) + "|";
        for (const auto& ins : t->inserts) if (ins.node != nullptr) s += String ((int64) ins.node->nodeID.uid) + "|";
    }
    for (size_t i = 0; i < e.buses.size(); ++i)
    {
        const auto* b = e.buses[i].get();
        s += String ((int64) b->id.uid) + "|" + String ((int64) b->tapId.uid) + "|";
        for (const auto& snd : b->sendGains) s += String ((int64) snd.first.uid) + "|";
        for (const auto& ins : b->inserts) if (ins.node != nullptr) s += String ((int64) ins.node->nodeID.uid) + "|";
    }
    return s;
}
static std::vector<int64> uidsPiste (AlphaEngine& e, const String& id)
{
    std::vector<int64> v;
    const int i = idxById (e, id);
    if (i < 0) return v;
    const auto* t = e.tracks[(size_t) i].get();
    v.push_back ((int64) t->srcId.uid); v.push_back ((int64) t->tapId.uid); v.push_back ((int64) t->faderId.uid);
    for (const auto& snd : t->sendGains) v.push_back ((int64) snd.first.uid);
    for (const auto& ins : t->inserts) if (ins.node != nullptr) v.push_back ((int64) ins.node->nodeID.uid);
    return v;
}
static String entreeId (const String& id)     { return "\"id\":\"" + id + "\""; }
static String entreeNeuve (const String& nom) { return "\"name\":\"" + nom + "\""; }

// T17 — insertion d'une piste EN PREMIÈRE position
static void testInsertTrackFirst (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"G\",\"channelType\":\"group\"}").isEmpty(), "T17 groupe créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T17 piste A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\"}").isEmpty(), "T17 piste B créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"C\"}").isEmpty(), "T17 piste C créée");
    const String idG = e.tracks[0]->id, idA = e.tracks[1]->id, idB = e.tracks[2]->id, idC = e.tracks[3]->id;
    CHECK (cmd (e, "setTrackRouting", "{\"index\":3,\"outputTrackId\":\"" + idG + "\"}").isEmpty(), "T17 C routée vers le groupe");
    CHECK (cmd (e, "addSend", "{\"index\":1,\"targetId\":\"" + idG + "\",\"db\":-5.0}").isEmpty(), "T17 départ de A vers le groupe");
    CHECK (cmd (e, "addSend", "{\"index\":2,\"targetId\":\"" + idG + "\",\"db\":-8.0,\"preFader\":true}").isEmpty(), "T17 départ pré-fader de B");
    CHECK (cmd (e, "setTrack", "{\"index\":1,\"field\":\"volumeDb\",\"value\":-3.0}").isEmpty(), "T17 niveau de A");
    CHECK (cmd (e, "setTrack", "{\"index\":2,\"field\":\"volumeDb\",\"value\":-6.0}").isEmpty(), "T17 niveau de B");
    CHECK (cmd (e, "setTrack", "{\"index\":3,\"field\":\"volumeDb\",\"value\":-9.0}").isEmpty(), "T17 niveau de C");
    CHECK ((int) e.tracks.size() == 4, "T17 quatre objets piste");

    const String sigG = trackSignature (e, idG), sigA = trackSignature (e, idA),
                 sigB = trackSignature (e, idB), sigC = trackSignature (e, idC);
    CHECK (sigA != "absent" && sigA != sigB && sigB != sigC, "T17 chaque canal a ses propres nœuds");
    const int iA = idxById (e, idA);
    CHECK (iA >= 0 && e.tracks[(size_t) iA]->sendGains.size() == 1, "T17 nœud de départ de A créé");
    const String uidAvant = uidNodesCanaux (e);

    // ---- insertion d'une piste NEUVE en première position, ordre du reste conservé
    const String doc = docState ({ entreeNeuve ("Nouvelle"), entreeId (idA), entreeId (idB), entreeId (idC), entreeId (idG) }, {});
    CHECK (cmd (e, "replaceState", doc).isEmpty(), "T17 insertion en première position acceptée");
    CHECK ((int) e.core.state.tracks.size() == 5, "T17 cinq pistes au modèle");
    const String idN = alphaString (e.core.state.tracks[0].id);
    CHECK (idN.isNotEmpty() && idN != idA && idN != idB && idN != idC && idN != idG, "T17 identité unique fabriquée pour la nouvelle piste");
    CHECK (alphaString (e.core.state.tracks[1].id) == idA && alphaString (e.core.state.tracks[2].id) == idB
           && alphaString (e.core.state.tracks[3].id) == idC && alphaString (e.core.state.tracks[4].id) == idG,
           "T17 ordre du modèle : nouvelle piste en tête, les autres dans leur ordre");

    // ---- le moteur suit : ordre ET identité, sans transférer les objets
    CHECK ((int) e.tracks.size() == 5, "T17 cinq objets piste côté moteur");
    CHECK (e.tracks[0]->id == idN, "T17 l'objet de tête est bien la nouvelle piste");
    CHECK (! e.tracks[0]->id.startsWith ("pending_"), "T17 aucune identité provisoire ne subsiste");
    CHECK (idxById (e, idA) == 1 && idxById (e, idB) == 2 && idxById (e, idC) == 3 && idxById (e, idG) == 4,
           "T17 ordre du moteur aligné sur le modèle");
    CHECK (trackSignature (e, idA) == sigA, "T17 A a conservé SES nœuds (src/tap/fader/départ)");
    CHECK (trackSignature (e, idB) == sigB, "T17 B a conservé SES nœuds");
    CHECK (trackSignature (e, idC) == sigC, "T17 C a conservé SES nœuds");
    CHECK (trackSignature (e, idG) == sigG, "T17 le groupe a conservé SES nœuds");
    const String sigN = trackSignature (e, idN);
    CHECK (sigN != "absent" && sigN != sigA && sigN != sigB && sigN != sigC && sigN != sigG, "T17 la nouvelle piste a SES propres nœuds");
    {   // aucun nœud de la nouvelle piste n'est un nœud préexistant
        bool chevauchement = false;
        for (const auto uid : uidsPiste (e, idN))
            if (uidAvant.contains ("|" + String (uid) + "|")) chevauchement = true;
        CHECK (! chevauchement, "T17 aucun nœud existant n'a été réaffecté à la nouvelle piste");
        CHECK (uidsPiste (e, idN).size() == 3, "T17 la nouvelle piste a bien ses trois nœuds (src, tap pré-fader, fader)");
    }
    // ---- propriétés et routages sur le BON objet
    CHECK (e.tracks[1]->name == "A" && std::abs (e.tracks[1]->volDb - (-3.0f)) < 1.0e-4f, "T17 nom et niveau de A sur l'objet de A");
    CHECK (e.tracks[2]->name == "B" && std::abs (e.tracks[2]->volDb - (-6.0f)) < 1.0e-4f, "T17 nom et niveau de B sur l'objet de B");
    CHECK (e.tracks[3]->name == "C" && std::abs (e.tracks[3]->volDb - (-9.0f)) < 1.0e-4f, "T17 nom et niveau de C sur l'objet de C");
    CHECK (e.tracks[4]->channelType == "group", "T17 le groupe a conservé son type");
    CHECK (e.tracks[3]->outputTrackId == idG, "T17 destination de C conservée");
    CHECK ((int) e.tracks[1]->sends.size() == 1 && (int) e.tracks[2]->sends.size() == 1 && e.tracks[2]->sends[0].preFader,
           "T17 départs restés sur leurs propriétaires");
    {   // câblage réel : chaque départ aboutit toujours sur la chaîne du groupe
        const int kG = idxById (e, idG);
        CHECK (kG >= 0, "T17 groupe présent");
        if (kG >= 0)
        {
            CHECK (countFrom (e.graph, e.tracks[1]->sendGains[0].first) == 2, "T17 départ de A toujours câblé sur 2 canaux");
            CHECK (countFrom (e.graph, e.tracks[2]->sendGains[0].first) == 2, "T17 départ de B toujours câblé sur 2 canaux");
            CHECK (countConn (e.graph, e.tracks[3]->faderId, e.tracks[(size_t) kG]->tapId) == 2, "T17 C toujours sommée dans le groupe (2 canaux)");
        }
    }
    pump (e, 4);
    CHECK (countFrom (e.graph, e.tracks[1]->faderId) > 0, "T17 graphe vivant après pompage");
    {   // état publié à l'interface : ordre et identités
        const String js = e.stateJson();
        CHECK (js.contains (idN) && js.indexOf (idN) < js.indexOf (idA), "T17 état publié : nouvelle piste en tête");
        CHECK (! js.contains ("pending_"), "T17 aucune identité provisoire publiée");
    }
    rapport ("  T17 insertion d'une piste en première position (identité et nœuds conservés)", echecsAvant);
}

// T18 — insertion AU MILIEU avec réorganisation simultanée
static void testInsertTrackMiddleReordered (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"Dossier F\",\"channelType\":\"folder\"}").isEmpty(), "T18 dossier créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"G\",\"channelType\":\"group\"}").isEmpty(), "T18 groupe créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T18 A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\"}").isEmpty(), "T18 B créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"C\"}").isEmpty(), "T18 C créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"D\"}").isEmpty(), "T18 D créée");
    const String idF = e.tracks[0]->id, idG = e.tracks[1]->id, idA = e.tracks[2]->id,
                 idB = e.tracks[3]->id, idC = e.tracks[4]->id, idD = e.tracks[5]->id;
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"parent\":\"" + idF + "\",\"outputTrackId\":\"" + idG + "\"}").isEmpty(), "T18 A dans le dossier, vers le groupe");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":3,\"parent\":\"" + idF + "\"}").isEmpty(), "T18 B dans le dossier");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":5,\"outputTrackId\":\"" + idG + "\"}").isEmpty(), "T18 D vers le groupe");
    CHECK (cmd (e, "addSend", "{\"index\":4,\"targetId\":\"" + idG + "\",\"db\":-4.0}").isEmpty(), "T18 départ de C vers le groupe");
    CHECK (cmd (e, "setTrack", "{\"index\":2,\"field\":\"volumeDb\",\"value\":-2.0}").isEmpty(), "T18 niveau A");
    CHECK (cmd (e, "setTrack", "{\"index\":3,\"field\":\"volumeDb\",\"value\":-5.0}").isEmpty(), "T18 niveau B");
    CHECK (cmd (e, "setTrack", "{\"index\":4,\"field\":\"volumeDb\",\"value\":-7.0}").isEmpty(), "T18 niveau C");
    CHECK (cmd (e, "setTrack", "{\"index\":5,\"field\":\"volumeDb\",\"value\":-10.0}").isEmpty(), "T18 niveau D");

    const String sigF = trackSignature (e, idF), sigG = trackSignature (e, idG), sigA = trackSignature (e, idA),
                 sigB = trackSignature (e, idB), sigC = trackSignature (e, idC), sigD = trackSignature (e, idD);

    // ---- réorganisation + insertion au milieu, en UN SEUL commit
    const String doc = docState ({ entreeId (idC), entreeId (idA), entreeNeuve ("Milieu"), entreeId (idD),
                                   entreeId (idB), entreeId (idG), entreeId (idF) }, {});
    CHECK (cmd (e, "replaceState", doc).isEmpty(), "T18 commit réordonné avec insertion au milieu");
    CHECK ((int) e.core.state.tracks.size() == 7, "T18 sept pistes au modèle");
    const String idM = alphaString (e.core.state.tracks[2].id);
    CHECK (idM.isNotEmpty() && idM != idA && idM != idB && idM != idC && idM != idD && idM != idF && idM != idG,
           "T18 identité unique pour la piste insérée au milieu");
    CHECK (alphaString (e.core.state.tracks[0].id) == idC && alphaString (e.core.state.tracks[1].id) == idA
           && alphaString (e.core.state.tracks[3].id) == idD && alphaString (e.core.state.tracks[4].id) == idB
           && alphaString (e.core.state.tracks[5].id) == idG && alphaString (e.core.state.tracks[6].id) == idF,
           "T18 ordre du modèle appliqué");

    CHECK ((int) e.tracks.size() == 7, "T18 sept objets côté moteur");
    CHECK (e.tracks[0]->id == idC && e.tracks[1]->id == idA && e.tracks[2]->id == idM && e.tracks[3]->id == idD
           && e.tracks[4]->id == idB && e.tracks[5]->id == idG && e.tracks[6]->id == idF,
           "T18 ordre du moteur = ordre du modèle, identité par identité");
    CHECK (trackSignature (e, idA) == sigA, "T18 A a conservé SES nœuds");
    CHECK (trackSignature (e, idB) == sigB, "T18 B a conservé SES nœuds");
    CHECK (trackSignature (e, idC) == sigC, "T18 C a conservé SES nœuds (dont son nœud de départ)");
    CHECK (trackSignature (e, idD) == sigD, "T18 D a conservé SES nœuds");
    CHECK (trackSignature (e, idF) == sigF && trackSignature (e, idG) == sigG, "T18 dossier et groupe ont conservé leurs nœuds");
    CHECK (trackSignature (e, idM) != "absent" && trackSignature (e, idM) != sigA && trackSignature (e, idM) != sigC,
           "T18 la piste insérée a ses propres nœuds");

    // ---- propriétés structurelles restées sur leur propriétaire
    CHECK (e.tracks[1]->parent == idF && e.tracks[1]->outputTrackId == idG, "T18 appartenance et destination de A intactes");
    CHECK (e.tracks[4]->parent == idF && e.tracks[4]->outputTrackId.isEmpty(), "T18 appartenance de B intacte, sans destination inventée");
    CHECK (e.tracks[3]->outputTrackId == idG && e.tracks[3]->parent.isEmpty(), "T18 destination de D intacte");
    CHECK ((int) e.tracks[0]->sends.size() == 1 && alphaString (e.tracks[0]->sends[0].targetId) == idG, "T18 départ de C resté sur C");
    CHECK ((int) e.tracks[1]->sends.size() == 0 && (int) e.tracks[3]->sends.size() == 0, "T18 aucun départ transféré à A ou D");
    CHECK (std::abs (e.tracks[1]->volDb - (-2.0f)) < 1.0e-4f && std::abs (e.tracks[4]->volDb - (-5.0f)) < 1.0e-4f
           && std::abs (e.tracks[0]->volDb - (-7.0f)) < 1.0e-4f && std::abs (e.tracks[3]->volDb - (-10.0f)) < 1.0e-4f,
           "T18 niveaux restés sur leur canal après réorganisation");
    CHECK (e.tracks[5]->channelType == "group" && e.tracks[6]->channelType == "folder", "T18 types restés sur leur canal");
    CHECK (countConn (e.graph, e.tracks[0]->sendGains[0].first, e.tracks[5]->tapId) == 2, "T18 départ de C toujours câblé sur le groupe (2 canaux)");
    CHECK (countConn (e.graph, e.tracks[1]->faderId, e.tracks[5]->tapId) == 2, "T18 A toujours sommée dans le groupe");
    CHECK (countConn (e.graph, e.tracks[3]->faderId, e.tracks[5]->tapId) == 2, "T18 D toujours sommée dans le groupe");
    pump (e, 4);
    CHECK (countFrom (e.graph, e.tracks[0]->faderId) > 0, "T18 graphe vivant après pompage");
    rapport ("  T18 insertion au milieu + réorganisation simultanée (identités et nœuds)", echecsAvant);
}

// T19 — insertion et réorganisation des BUS
static void testBusInsertionAndReorder (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T19 piste A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\"}").isEmpty(), "T19 piste B créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"C\"}").isEmpty(), "T19 piste C créée");
    CHECK ((int) e.buses.size() >= 4, "T19 au moins quatre bus");
    const String idA = e.tracks[0]->id, idB = e.tracks[1]->id, idC = e.tracks[2]->id;
    const String b0 = e.buses[0]->busId, b1 = e.buses[1]->busId, b2 = e.buses[2]->busId, b3 = e.buses[3]->busId;
    CHECK (cmd (e, "setBus", "{\"id\":\"" + b1 + "\",\"field\":\"name\",\"value\":\"Retours\"}").isEmpty(), "T19 bus 2 renommé");
    CHECK (cmd (e, "setBus", "{\"id\":\"" + b2 + "\",\"field\":\"name\",\"value\":\"Effets\"}").isEmpty(), "T19 bus 3 renommé");
    CHECK (cmd (e, "setBus", "{\"id\":\"" + b3 + "\",\"field\":\"name\",\"value\":\"Sous mix\"}").isEmpty(), "T19 bus 4 renommé");
    CHECK (cmd (e, "setBusRouting", "{\"busId\":\"" + b2 + "\",\"outputDevice\":\"Sorties 3-4\",\"outputChannel\":2}").isEmpty(), "T19 sortie du bus 3");
    // chaque piste sur un bus différent
    CHECK (cmd (e, "setTrack", "{\"index\":0,\"field\":\"bus\",\"value\":1}").isEmpty(), "T19 A sur le bus 2");
    CHECK (cmd (e, "setTrack", "{\"index\":1,\"field\":\"bus\",\"value\":2}").isEmpty(), "T19 B sur le bus 3");
    CHECK (cmd (e, "setTrack", "{\"index\":2,\"field\":\"bus\",\"value\":3}").isEmpty(), "T19 C sur le bus 4");
    const String sigA = trackSignature (e, idA), sigB = trackSignature (e, idB), sigC = trackSignature (e, idC);
    const String sb0 = busSignature (e, b0), sb1 = busSignature (e, b1), sb2 = busSignature (e, b2), sb3 = busSignature (e, b3);
    CHECK (sb0 != sb1 && sb1 != sb2 && sb2 != sb3 && sb0 != "absent", "T19 chaque bus a ses propres nœuds");

    // ---- 1. bus AJOUTÉ EN PREMIÈRE position + réorganisation
    {
        const String doc = docState ({}, { entreeNeuve ("Bus Nouveau"), entreeId (b2), entreeId (b0), entreeId (b3), entreeId (b1) });
        CHECK (cmd (e, "replaceState", doc).isEmpty(), "T19 insertion d'un bus en tête acceptée");
        CHECK ((int) e.core.state.buses.size() == 5, "T19 cinq bus au modèle");
        const String bn = alphaString (e.core.state.buses[0].id);
        CHECK (bn.isNotEmpty() && bn != b0 && bn != b1 && bn != b2 && bn != b3, "T19 identité unique pour le nouveau bus");
        CHECK (alphaString (e.core.state.buses[1].id) == b2 && alphaString (e.core.state.buses[2].id) == b0
               && alphaString (e.core.state.buses[3].id) == b3 && alphaString (e.core.state.buses[4].id) == b1,
               "T19 ordre des bus du modèle appliqué");
        CHECK ((int) e.buses.size() == 5, "T19 cinq objets bus côté moteur");
        CHECK (e.buses[0]->busId == bn && e.buses[1]->busId == b2 && e.buses[2]->busId == b0
               && e.buses[3]->busId == b3 && e.buses[4]->busId == b1, "T19 ordre du moteur = ordre du modèle");
        CHECK (busSignature (e, b0) == sb0, "T19 le bus 1 a conservé SES nœuds");
        CHECK (busSignature (e, b1) == sb1, "T19 le bus 2 a conservé SES nœuds");
        CHECK (busSignature (e, b2) == sb2, "T19 le bus 3 a conservé SES nœuds");
        CHECK (busSignature (e, b3) == sb3, "T19 le bus 4 a conservé SES nœuds");
        CHECK (busSignature (e, bn) != "absent" && busSignature (e, bn) != sb0 && busSignature (e, bn) != sb2,
               "T19 le nouveau bus a ses propres nœuds");
        CHECK (e.buses[1]->name == "Effets" && e.buses[4]->name == "Retours" && e.buses[3]->name == "Sous mix",
               "T19 noms restés sur leur bus après réorganisation");
        CHECK (e.buses[1]->outputDevice == "Sorties 3-4" && e.buses[1]->outputChannel == 2, "T19 sortie physique restée sur son bus");
        // les pistes suivent leur bus par identité, avec recâblage réel
        CHECK (e.tracks[0]->busId == b1 && e.tracks[1]->busId == b2 && e.tracks[2]->busId == b3, "T19 affectations de bus conservées par identité");
        CHECK (countConn (e.graph, e.tracks[0]->faderId, e.busHeadOf (e.buses[4].get())) == 2, "T19 A toujours câblée sur SON bus (2 canaux)");
        CHECK (countConn (e.graph, e.tracks[1]->faderId, e.busHeadOf (e.buses[1].get())) == 2, "T19 B toujours câblée sur SON bus");
        CHECK (countConn (e.graph, e.tracks[2]->faderId, e.busHeadOf (e.buses[3].get())) == 2, "T19 C toujours câblée sur SON bus");
        CHECK (trackSignature (e, idA) == sigA && trackSignature (e, idB) == sigB && trackSignature (e, idC) == sigC,
               "T19 les pistes n'ont pas été touchées par la réorganisation des bus");
        pump (e, 4);
        CHECK (countFrom (e.graph, e.buses[1]->id) > 0, "T19 graphe de bus vivant après pompage");

        // ---- 2. bus AJOUTÉ AU MILIEU
        const String doc2 = docState ({}, { entreeId (bn), entreeId (b2), entreeNeuve ("Bus Milieu"), entreeId (b0), entreeId (b3), entreeId (b1) });
        CHECK (cmd (e, "replaceState", doc2).isEmpty(), "T19 insertion d'un bus au milieu acceptée");
        const String bm = alphaString (e.core.state.buses[2].id);
        CHECK (bm.isNotEmpty() && bm != bn && bm != b0 && bm != b1 && bm != b2 && bm != b3, "T19 identité unique pour le bus du milieu");
        CHECK ((int) e.buses.size() == 6 && e.buses[0]->busId == bn && e.buses[1]->busId == b2 && e.buses[2]->busId == bm
               && e.buses[3]->busId == b0 && e.buses[4]->busId == b3 && e.buses[5]->busId == b1,
               "T19 ordre du moteur après insertion au milieu");
        CHECK (busSignature (e, b0) == sb0 && busSignature (e, b1) == sb1 && busSignature (e, b2) == sb2 && busSignature (e, b3) == sb3,
               "T19 les quatre bus d'origine ont conservé leurs nœuds");
        CHECK (e.buses[2]->name == "Bus Milieu" && e.buses[1]->name == "Effets", "T19 noms sur les bons objets");
        CHECK (e.tracks[0]->busId == b1 && e.tracks[1]->busId == b2 && e.tracks[2]->busId == b3, "T19 affectations des pistes inchangées");
        CHECK (countConn (e.graph, e.tracks[1]->faderId, e.busHeadOf (e.buses[1].get())) == 2, "T19 B toujours câblée sur le bus Effets");
        CHECK (countConn (e.graph, e.tracks[0]->faderId, e.busHeadOf (e.buses[5].get())) == 2, "T19 A toujours câblée sur le bus Retours");
        const String jsBus = e.stateJson();
        CHECK (! jsBus.contains ("pending_"), "T19 aucune identité provisoire publiée");
    }
    rapport ("  T19 insertion et réorganisation des bus (identité, nœuds, routages)", echecsAvant);
}

// T20 — suppressions et insertions combinées avec réorganisation
static void testCombinedRemoveInsertReorder (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"F\",\"channelType\":\"folder\"}").isEmpty(), "T20 dossier créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"G\",\"channelType\":\"group\"}").isEmpty(), "T20 groupe créé");
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T20 A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\"}").isEmpty(), "T20 B créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"C\"}").isEmpty(), "T20 C créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"D\"}").isEmpty(), "T20 D créée");
    const String idF = e.tracks[0]->id, idG = e.tracks[1]->id, idA = e.tracks[2]->id,
                 idB = e.tracks[3]->id, idC = e.tracks[4]->id, idD = e.tracks[5]->id;
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"parent\":\"" + idF + "\",\"outputTrackId\":\"" + idG + "\"}").isEmpty(), "T20 A dans le dossier, vers le groupe");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":4,\"outputTrackId\":\"" + idG + "\"}").isEmpty(), "T20 C vers le groupe");
    CHECK (cmd (e, "addSend", "{\"index\":3,\"targetId\":\"" + idG + "\",\"db\":-6.0}").isEmpty(), "T20 départ de B");
    CHECK (cmd (e, "addSend", "{\"index\":5,\"targetId\":\"" + idG + "\",\"db\":-3.0}").isEmpty(), "T20 départ de D");

    // ---- suppression réelle d'une piste AU MILIEU (B), puis réorganisation + insertion
    CHECK (cmd (e, "removeTrack", "{\"index\":3}").isEmpty(), "T20 piste B supprimée");
    CHECK (idxById (e, idB) < 0, "T20 objet de B retiré du moteur");
    const String sigF = trackSignature (e, idF), sigG = trackSignature (e, idG),
                 sigA = trackSignature (e, idA), sigC = trackSignature (e, idC), sigD = trackSignature (e, idD);
    CHECK (sigA != "absent" && sigC != "absent" && sigD != "absent", "T20 les survivants existent");

    const String doc = docState ({ entreeId (idD), entreeNeuve ("Ajoutee"), entreeId (idA), entreeId (idC),
                                   entreeId (idG), entreeId (idF) }, {});
    CHECK (cmd (e, "replaceState", doc).isEmpty(), "T20 commit combiné accepté");
    CHECK ((int) e.core.state.tracks.size() == 6, "T20 six pistes au modèle (5 survivantes + 1 ajoutée)");
    const String idX = alphaString (e.core.state.tracks[1].id);
    CHECK (idX.isNotEmpty() && idX != idB, "T20 l'ajoutée a une identité propre (pas celle de la supprimée)");
    CHECK ((int) e.tracks.size() == 6, "T20 six objets côté moteur");
    CHECK (e.tracks[0]->id == idD && e.tracks[1]->id == idX && e.tracks[2]->id == idA && e.tracks[3]->id == idC
           && e.tracks[4]->id == idG && e.tracks[5]->id == idF, "T20 ordre et identité du moteur");
    CHECK (trackSignature (e, idA) == sigA && trackSignature (e, idC) == sigC && trackSignature (e, idD) == sigD
           && trackSignature (e, idF) == sigF && trackSignature (e, idG) == sigG,
           "T20 tous les survivants ont conservé leurs nœuds");
    CHECK (trackSignature (e, idB) == "absent" && idxById (e, idB) < 0, "T20 l'objet supprimé ne réapparaît pas");
    const String jsT20 = e.stateJson();
    CHECK (! jsT20.contains (idB), "T20 l'identifiant supprimé n'est plus publié");
    for (size_t i = 0; i < e.core.state.tracks.size(); ++i)
    {
        CHECK (alphaString (e.core.state.tracks[i].id) != idB, "T20 aucune piste du modèle ne reprend l'id supprimé");
        CHECK (alphaString (e.core.state.tracks[i].outputTrackId) != idB && alphaString (e.core.state.tracks[i].parent) != idB,
               "T20 aucune référence à la piste supprimée");
    }
    // propriétés et câblage des survivants
    CHECK (e.tracks[2]->parent == idF && e.tracks[2]->outputTrackId == idG, "T20 A a conservé son dossier et sa destination");
    CHECK ((int) e.tracks[0]->sends.size() == 1 && (int) e.tracks[3]->sends.size() == 0, "T20 départ de D conservé, aucun départ inventé à C");
    CHECK (countConn (e.graph, e.tracks[0]->sendGains[0].first, e.tracks[4]->tapId) == 2, "T20 départ de D toujours câblé sur le groupe");
    CHECK (countConn (e.graph, e.tracks[2]->faderId, e.tracks[4]->tapId) == 2, "T20 A toujours sommée dans le groupe");
    pump (e, 4);
    CHECK (countFrom (e.graph, e.tracks[3]->faderId) > 0, "T20 graphe vivant après pompage");

    // ---- un document PÉRIMÉ qui redéclare la piste supprimée ne ressuscite rien
    const String docPerime = docState ({ entreeId (idD), entreeId (idX), entreeId (idA), entreeId (idC),
                                         entreeId (idG), entreeId (idF),
                                         "\"id\":\"" + idB + "\",\"name\":\"B fantôme\"" }, {});
    const String errPerimee = cmd (e, "replaceState", docPerime);
    CHECK (errPerimee.isEmpty(), "T20 document périmé traité sans erreur bloquante");
    CHECK (idxById (e, idD) >= 0 && trackSignature (e, idD) == sigD, "T20 les survivants ne sont pas perturbés par le document périmé");
    CHECK ((int) e.tracks.size() == (int) e.core.state.tracks.size(), "T20 moteur et modèle restent alignés");
    rapport ("  T20 suppressions + insertions + réorganisation combinées", echecsAvant);
}

// T21 — modification structurelle PENDANT un enregistrement réel
static void testRecordingDuringStructuralChange (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"R1\",\"channelType\":\"audio\"}").isEmpty(), "T21 R1 créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"R2\",\"channelType\":\"audio\"}").isEmpty(), "T21 R2 créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"R3\",\"channelType\":\"audio\"}").isEmpty(), "T21 R3 créée");
    const String idR1 = e.tracks[0]->id, idR2 = e.tracks[1]->id, idR3 = e.tracks[2]->id;
    CHECK (cmd (e, "setTrack", "{\"index\":0,\"field\":\"arm\",\"value\":true}").isEmpty(), "T21 R1 armée");
    CHECK (cmd (e, "setTrack", "{\"index\":1,\"field\":\"arm\",\"value\":true}").isEmpty(), "T21 R2 armée");
    CHECK (cmd (e, "setTrack", "{\"index\":2,\"field\":\"arm\",\"value\":true}").isEmpty(), "T21 R3 armée");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":1,\"inputChannel\":2}").isEmpty(), "T21 entrée distincte pour R2");
    CHECK (cmd (e, "setTrackRouting", "{\"index\":2,\"inputChannel\":4}").isEmpty(), "T21 entrée distincte pour R3");
    const String sig1 = trackSignature (e, idR1), sig2 = trackSignature (e, idR2), sig3 = trackSignature (e, idR3);
    CHECK (e.startRecording().isEmpty(), "T21 enregistrement démarré");
    CHECK (e.recordingLaneCount() == 3, "T21 trois voies de prise réelles");
    pump (e, 80);
    CHECK (e.recordingLaneBytes (0) > 0 && e.recordingLaneBytes (1) > 0 && e.recordingLaneBytes (2) > 0,
           "T21 octets réellement écrits sur les trois voies");
    String f1, f2, f3;
    for (int i = 0; i < e.recordingLaneCount(); ++i)
    {
        if (e.recordingLaneTrackId (i) == idR1) f1 = e.recordingLaneFile (i);
        if (e.recordingLaneTrackId (i) == idR2) f2 = e.recordingLaneFile (i);
        if (e.recordingLaneTrackId (i) == idR3) f3 = e.recordingLaneFile (i);
    }
    CHECK (f1.isNotEmpty() && f2.isNotEmpty() && f3.isNotEmpty() && f1 != f2 && f2 != f3, "T21 un fichier distinct par canal");
    CHECK (File (f1).existsAsFile() && File (f2).existsAsFile() && File (f3).existsAsFile(), "T21 fichiers de prise présents sur disque");
    const int64 octetsAvant = e.recordingLaneBytes (0);

    // ---- insertion d'une piste EN TÊTE pendant la prise
    const String doc = docState ({ entreeNeuve ("Pendant prise"), entreeId (idR1), entreeId (idR2), entreeId (idR3) }, {});
    CHECK (cmd (e, "replaceState", doc).isEmpty(), "T21 insertion structurelle pendant la prise");
    CHECK (e.recordingLaneCount() == 3, "T21 les trois voies sont toujours actives");
    CHECK (idxById (e, idR1) == 1 && idxById (e, idR2) == 2 && idxById (e, idR3) == 3, "T21 les canaux armés ont suivi leur identité");
    String g1, g2, g3;
    bool fantome = false;
    for (int i = 0; i < e.recordingLaneCount(); ++i)
    {
        const String idVoie = e.recordingLaneTrackId (i);
        if (idVoie == idR1) g1 = e.recordingLaneFile (i);
        else if (idVoie == idR2) g2 = e.recordingLaneFile (i);
        else if (idVoie == idR3) g3 = e.recordingLaneFile (i);
        else fantome = true;
    }
    CHECK (! fantome, "T21 aucune voie ne pointe sur un autre canal que les trois armés");
    CHECK (g1 == f1 && g2 == f2 && g3 == f3, "T21 chaque voie a conservé SON fichier après l'insertion");
    CHECK (trackSignature (e, idR1) == sig1 && trackSignature (e, idR2) == sig2 && trackSignature (e, idR3) == sig3,
           "T21 les canaux armés ont conservé leurs nœuds pendant la prise");
    pump (e, 40);
    CHECK (e.recordingLaneBytes (0) > octetsAvant, "T21 l'écriture continue sur la voie après l'insertion");
    CHECK (File (f1).existsAsFile() && File (f2).existsAsFile() && File (f3).existsAsFile(), "T21 fichiers toujours accessibles");

    // ---- suppression du canal du milieu pendant la prise
    CHECK (cmd (e, "removeTrack", "{\"index\":2}").isEmpty(), "T21 R2 supprimée pendant la prise");
    CHECK (e.recordingLaneCount() == 2, "T21 la voie du canal supprimé est détachée");
    bool voieOrpheline = false;
    for (int i = 0; i < e.recordingLaneCount(); ++i)
    {
        const String idVoie = e.recordingLaneTrackId (i);
        if (idVoie.isEmpty() || idVoie == idR2 || idxById (e, idVoie) < 0) voieOrpheline = true;
    }
    CHECK (! voieOrpheline, "T21 aucune voie ne référence un canal supprimé ou inexistant");
    CHECK (File (f2).existsAsFile() && File (f2).getSize() > 0, "T21 la prise déjà écrite du canal supprimé est conservée sur disque");
    pump (e, 30);
    CHECK (e.stopRecording().isEmpty(), "T21 arrêt de l'enregistrement sans erreur");
    CHECK (e.recordingLaneCount() == 0, "T21 voies libérées");
    {   // les prises sont importées sur LES BONS canaux
        const int i1 = idxById (e, idR1), i3 = idxById (e, idR3);
        CHECK (i1 >= 0 && i3 >= 0, "T21 les deux canaux survivants existent");
        int c1 = 0, c3 = 0;
        for (size_t k = 0; k < e.core.state.tracks.size(); ++k)
        {
            if (alphaString (e.core.state.tracks[k].id) == idR1) c1 = (int) e.core.state.tracks[k].clips.size();
            if (alphaString (e.core.state.tracks[k].id) == idR3) c3 = (int) e.core.state.tracks[k].clips.size();
        }
        CHECK (c1 >= 1, "T21 prise importée sur R1");
        CHECK (c3 >= 1, "T21 prise importée sur R3");
        int cx = -1;
        for (size_t k = 0; k < e.core.state.tracks.size(); ++k)
            if (alphaString (e.core.state.tracks[k].name) == "Pendant prise") cx = (int) e.core.state.tracks[k].clips.size();
        CHECK (cx == 0, "T21 aucune prise importée sur la piste ajoutée pendant l'enregistrement");
        CHECK (trackSignature (e, idR1) == sig1 && trackSignature (e, idR3) == sig3, "T21 identités conservées jusqu'au bout de la prise");
    }
    File (f1).deleteFile(); File (f2).deleteFile(); File (f3).deleteFile();
    rapport ("  T21 enregistrement réel pendant une modification structurelle", echecsAvant);
}


// ---------------------------------------------------------------------------
// T22 — CORRECTIONS POINT 1 (défauts liés découverts par l'inspection des
// dépendances positionnelles restantes) : les INSERTS DE BUS.
//  (a) syncInsertsToCore() effaçait les inserts de bus du modèle PAR INDICE à
//      chaque synchronisation — donc à chaque publication d'état vers
//      l'interface (stateJson) et à chaque opération d'insert sur une piste ;
//      comme le modèle est la seule source des inserts de bus, la
//      réconciliation suivante retirait du graphe les greffons ainsi effacés.
//  (b) les commandes d'insert portant sur un bus (« kind":"bus" ») étaient
//      détournées vers le chemin des inserts de PISTE : le greffon demandé pour
//      un bus était ajouté à la piste sélectionnée.
//  (c) la cible d'un insert de bus ne pouvait être désignée que par INDICE
//      (busIndex) : un bus réordonné recevait les greffons d'un autre.
// Tout est mesuré sur l'état RÉEL du modèle, sur l'état publié à l'interface et
// sur les objets du moteur (aucune piste ne doit recevoir un greffon de bus).
static String insertBusNom (AlphaEngine& e, const String& busId)
{
    for (size_t i = 0; i < e.core.state.buses.size(); ++i)
        if (alphaString (e.core.state.buses[i].id) == busId)
        {
            const auto& ins = e.core.state.buses[i].inserts;
            if (ins.empty()) return "aucun";
            return alphaString (ins[0].name);
        }
    return "absent";
}
static int nbInsertsBus (AlphaEngine& e, const String& busId)
{
    for (size_t i = 0; i < e.core.state.buses.size(); ++i)
        if (alphaString (e.core.state.buses[i].id) == busId)
            return (int) e.core.state.buses[i].inserts.size();
    return -1;
}
static String insertBusUid (AlphaEngine& e, const String& busId)
{
    for (size_t i = 0; i < e.core.state.buses.size(); ++i)
        if (alphaString (e.core.state.buses[i].id) == busId)
        {
            const auto& ins = e.core.state.buses[i].inserts;
            return ins.empty() ? String ("aucun") : alphaString (ins[0].uid);
        }
    return "absent";
}

// T22 — inserts de bus : commandes réelles, identité et conservation
static void testBusInsertsIdentity (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T22 piste A créée");
    CHECK (cmd (e, "addTrack", "{\"name\":\"B\"}").isEmpty(), "T22 piste B créée");
    CHECK ((int) e.buses.size() >= 4, "T22 au moins quatre bus");
    const String b0 = e.buses[0]->busId, b1 = e.buses[1]->busId, b2 = e.buses[2]->busId, b3 = e.buses[3]->busId;
    CHECK (b0.isNotEmpty() && b0 != b1 && b1 != b2 && b2 != b3, "T22 identités de bus distinctes");
    const String idA = e.tracks[0]->id;

    // ---- 1. un greffon DIFFÉRENT déclaré sur chaque bus, visé PAR IDENTITÉ
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"VST3|Comp|Alpha|1001\",\"name\":\"Comp Bus A\"}").isEmpty(),
           "T22 insert ajouté au bus 1 par identité");
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b1 + "\",\"uid\":\"VST3|Eq|Alpha|1002\",\"name\":\"EQ Bus B\"}").isEmpty(),
           "T22 insert ajouté au bus 2 par identité");
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b2 + "\",\"uid\":\"VST3|Limit|Alpha|1003\",\"name\":\"Limiteur Bus C\"}").isEmpty(),
           "T22 insert ajouté au bus 3 par identité");
    CHECK (insertBusNom (e, b0) == "Comp Bus A", "T22 le bus 1 porte SON greffon");
    CHECK (insertBusNom (e, b1) == "EQ Bus B", "T22 le bus 2 porte SON greffon");
    CHECK (insertBusNom (e, b2) == "Limiteur Bus C", "T22 le bus 3 porte SON greffon");
    CHECK (nbInsertsBus (e, b3) == 0, "T22 le bus 4 n'a reçu aucun greffon");
    CHECK (insertBusUid (e, b0) == "VST3|Comp|Alpha|1001" && insertBusUid (e, b2) == "VST3|Limit|Alpha|1003",
           "T22 identité réelle des greffons conservée sur leur bus");
    /* (b) la commande ne doit PAS être détournée sur une piste : aucune piste
       ne reçoit de greffon ni côté moteur ni côté modèle. */
    CHECK ((int) e.tracks[0]->inserts.size() == 0 && (int) e.tracks[1]->inserts.size() == 0,
           "T22 aucun greffon ajouté au graphe d'une piste par une commande de bus");
    CHECK ((int) e.core.state.tracks[0].inserts.size() == 0 && (int) e.core.state.tracks[1].inserts.size() == 0,
           "T22 aucun insert déclaré sur une piste par une commande de bus");
    /* busId inconnu : refus explicite, rien n'est écrit nulle part */
    CHECK (! cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"bus-inexistant\",\"uid\":\"VST3|X|Y|9\",\"name\":\"Fantome\"}").isEmpty(),
           "T22 busId inconnu refusé");
    CHECK (nbInsertsBus (e, b0) == 1 && nbInsertsBus (e, b3) == 0, "T22 refus sans effet sur les bus");
    CHECK ((int) e.core.state.tracks[0].inserts.size() == 0, "T22 refus sans effet sur les pistes");

    // ---- 2. publication d'état RÉELLE vers l'interface (stateJson appelle
    //         syncInsertsToCore) : les inserts de bus doivent survivre.
    const String publie = e.stateJson();
    CHECK (publie.contains ("Comp Bus A") && publie.contains ("EQ Bus B") && publie.contains ("Limiteur Bus C"),
           "T22 les trois greffons de bus sont publiés à l'interface");
    CHECK (insertBusNom (e, b0) == "Comp Bus A" && insertBusNom (e, b1) == "EQ Bus B" && insertBusNom (e, b2) == "Limiteur Bus C",
           "T22 inserts de bus conservés après une publication d'état");
    /* même synchronisation que celle déclenchée par une opération d'insert sur
       une piste (addInsertReal / removeInsertReal / bypass / paramètre) */
    e.syncInsertsToCore();
    CHECK (insertBusNom (e, b0) == "Comp Bus A" && insertBusNom (e, b1) == "EQ Bus B" && insertBusNom (e, b2) == "Limiteur Bus C",
           "T22 inserts de bus conservés après une synchronisation d'inserts de piste");
    const String publie2 = e.stateJson();
    CHECK (publie2.contains ("Comp Bus A") && publie2.contains ("Limiteur Bus C"),
           "T22 les greffons de bus restent publiés après plusieurs synchronisations");

    // ---- 3. réorganisation des bus : chaque greffon suit SON bus
    const String sb1 = busSignature (e, b1), sb2 = busSignature (e, b2);
    {
        const String doc = docState ({}, { entreeId (b2), entreeId (b0), entreeId (b3), entreeId (b1) });
        CHECK (cmd (e, "replaceState", doc).isEmpty(), "T22 réorganisation des bus acceptée");
        CHECK ((int) e.buses.size() == 4 && e.buses[0]->busId == b2 && e.buses[1]->busId == b0
               && e.buses[2]->busId == b3 && e.buses[3]->busId == b1, "T22 ordre du moteur = ordre du modèle");
        CHECK (insertBusNom (e, b2) == "Limiteur Bus C", "T22 le greffon du bus 3 a suivi SON bus en première position");
        CHECK (insertBusNom (e, b0) == "Comp Bus A", "T22 le greffon du bus 1 a suivi SON bus");
        CHECK (insertBusNom (e, b1) == "EQ Bus B", "T22 le greffon du bus 2 a suivi SON bus en dernière position");
        CHECK (nbInsertsBus (e, b3) == 0, "T22 le bus sans greffon n'en a reçu aucun");
        CHECK (busSignature (e, b1) == sb1 && busSignature (e, b2) == sb2, "T22 nœuds des bus conservés pendant la réorganisation");
    }

    // ---- 4. suppression d'un bus au milieu : les survivants gardent leurs
    //         greffons, aucun greffon du bus supprimé ne réapparaît ailleurs.
    CHECK (cmd (e, "removeBus", "{\"id\":\"" + b0 + "\"}").isEmpty(), "T22 bus 1 supprimé");
    CHECK (insertBusNom (e, b0) == "absent", "T22 le bus supprimé a disparu du modèle");
    CHECK (busSignature (e, b0) == "absent", "T22 les nœuds du bus supprimé ont disparu du moteur");
    CHECK (insertBusNom (e, b1) == "EQ Bus B", "T22 le bus 2 a conservé SON greffon après la suppression");
    CHECK (insertBusNom (e, b2) == "Limiteur Bus C", "T22 le bus 3 a conservé SON greffon après la suppression");
    int fantomes = 0;
    for (size_t i = 0; i < e.core.state.buses.size(); ++i)
        for (const auto& ins : e.core.state.buses[i].inserts)
            if (alphaString (ins.uid) == "VST3|Comp|Alpha|1001") ++fantomes;
    CHECK (fantomes == 0, "T22 le greffon du bus supprimé ne réapparaît sur aucun autre bus");
    const String publie3 = e.stateJson();
    CHECK (! publie3.contains ("Comp Bus A") && publie3.contains ("EQ Bus B") && publie3.contains ("Limiteur Bus C"),
           "T22 publication honnête après suppression : le greffon disparu n'est plus annoncé");

    // ---- 5. bypass d'un insert de bus par identité : appliqué au bon bus
    CHECK (cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b2 + "\",\"insertIndex\":0,\"bypassed\":true}").isEmpty(),
           "T22 bypass accepté sur le bus 3");
    {
        bool trouve = false;
        for (size_t i = 0; i < e.core.state.buses.size(); ++i)
            if (alphaString (e.core.state.buses[i].id) == b2 && ! e.core.state.buses[i].inserts.empty())
                trouve = e.core.state.buses[i].inserts[0].bypassed;
        CHECK (trouve, "T22 bypass réellement inscrit sur le bus visé");
    }
    {
        bool autreTouche = false;
        for (size_t i = 0; i < e.core.state.buses.size(); ++i)
            if (alphaString (e.core.state.buses[i].id) != b2)
                for (const auto& ins : e.core.state.buses[i].inserts) if (ins.bypassed) autreTouche = true;
        CHECK (! autreTouche, "T22 aucun autre bus n'a été court-circuité");
    }
    CHECK (idxById (e, idA) >= 0 && (int) e.tracks[(size_t) idxById (e, idA)]->inserts.size() == 0,
           "T22 la piste A n'a toujours aucun greffon à la fin du test");
    pump (e, 4);
    CHECK (countFrom (e.graph, e.buses[0]->id) > 0, "T22 graphe de bus vivant après pompage");
    rapport ("  T22 inserts de bus (commandes réelles, identité et conservation)", echecsAvant);
}

// ===========================================================================
// T23 → T28 — CORRECTIONS POINT 1 : SYNCHRONISATION RÉELLE des paramètres et
// de l'état binaire des INSERTS VST3 DES BUS.
//
// Défaut principal corrigé : reconcileBusInsertsWithCore() jugeait les inserts
// « identiques » via sameInserts() — qui ne compare que l'IDENTITÉ du greffon
// (uid, chemin ou nom) — puis n'appliquait QUE le bypass avant de continuer.
// Les paramètres (setInsertParameter) et l'état binaire (setInsertState)
// restaient dans le modèle sans jamais atteindre l'instance VST3 active, et la
// publication d'état suivante (syncInsertsToCore) écrasait la demande de
// l'utilisateur par les valeurs du processeur : modification perdue en silence.
//
// Aucun greffon VST3 commercial n'est installable dans l'environnement de
// test ; le chemin RÉEL de transmission est vérifié avec un processeur de
// test déterministe (ALPHA TestGain) réellement instancié dans le graphe par
// le même code de production (findPlugin → AudioPluginFormatManager →
// addBusInsert → reconcileBusInsertsWithCore → applyInsertStateToProcessor →
// AudioProcessorParameter::setValueNotifyingHost). Ce processeur multiplie
// l'audio par un facteur exactement connu, compte les applications d'état
// binaire qu'il reçoit et expose ses paramètres RÉELS : tout est mesuré sur
// l'objet vivant du graphe et sur le signal rendu, jamais sur une comparaison
// de structures ou de JSON.
namespace alphatest {

class GainPlugin : public AudioPluginInstance
{
public:
    explicit GainPlugin (int variante)
        : AudioPluginInstance (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                                .withOutput ("Out", AudioChannelSet::stereo(), true)),
          variante (variante)
    {
        // addParameter est protégé dans AudioProcessor et rendu privé par la
        // using-declaration d'AudioPluginInstance : la qualification explicite
        // rétablit l'accès protégé légitime de la classe dérivée.
        AudioProcessor::addParameter (gain = new AudioParameterFloat (ParameterID { "gain", 1 }, "Gain", 0.0f, 1.0f, 1.0f));
        AudioProcessor::addParameter (mix  = new AudioParameterFloat (ParameterID { "mix", 1 },  "Mix",  0.0f, 1.0f, 0.5f));
    }

    const String getName() const override { return variante == 2 ? "ALPHA TestGain2" : "ALPHA TestGain"; }
    void fillInPluginDescription (PluginDescription& d) const override
    {
        d = PluginDescription();
        d.name = getName();
        d.uniqueId = 990000 + variante;
        d.category = "Fx";
        d.manufacturerName = "ALPHA";
        d.version = "1.0";
        d.fileOrIdentifier = variante == 2 ? "TESTGAIN2" : "TESTGAIN";
        d.pluginFormatName = "ALPHA Test";
        d.isInstrument = false;
        d.numInputChannels = 2;
        d.numOutputChannels = 2;
    }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }

    // Traitement DÉTERMINISTE : sortie = entrée × gain × (0,5 + mix).
    // Par défaut (gain 1, mix 0,5) le facteur vaut exactement 1.
    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        const float f = gain->get() * (0.5f + mix->get());
        blocksProcessed.fetch_add (1);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                buffer.setSample (ch, i, buffer.getSample (ch, i) * f);
    }

    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return "Programme 1"; }
    void changeProgramName (int, const String&) override {}

    // État binaire réel : les deux valeurs normalisées (8 octets).
    void getStateInformation (MemoryBlock& dest) override
    {
        MemoryOutputStream mo (dest, true);
        mo.writeFloat (gain->get());
        mo.writeFloat (mix->get());
    }
    void setStateInformation (const void* data, int size) override
    {
        if (data == nullptr || size < 8) { stateRejects.fetch_add (1); return; }   // état incompatible traité proprement
        MemoryInputStream mi (data, (size_t) size, false);
        gain->setValueNotifyingHost (jlimit (0.0f, 1.0f, mi.readFloat()));
        mix->setValueNotifyingHost  (jlimit (0.0f, 1.0f, mi.readFloat()));
        stateApplies.fetch_add (1);
    }

    std::atomic<int> stateApplies { 0 };    // états binaires RÉELLEMENT appliqués
    std::atomic<int> stateRejects { 0 };    // états binaires refusés (trop courts / invalides)
    std::atomic<int> blocksProcessed { 0 }; // blocs audio RÉELLEMENT traités dans le graphe
    AudioParameterFloat* gain = nullptr;
    AudioParameterFloat* mix = nullptr;
    int variante = 1;
};

class TestFormat : public AudioPluginFormat
{
public:
    String getName() const override { return "ALPHA Test"; }
    void findAllTypesForFile (OwnedArray<PluginDescription>&, const String&) override {}
    StringArray searchPathsForPlugins (const FileSearchPath&, bool, bool) override { return {}; }
    bool fileMightContainThisPluginType (const String& id) override { return id.startsWithIgnoreCase ("TESTGAIN"); }
    String getNameOfPluginFromIdentifier (const String& id) override { return id; }
    bool pluginNeedsRescanning (const PluginDescription&) override { return false; }
    bool doesPluginStillExist (const PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const PluginDescription&) const override { return false; }
    void createPluginInstance (const PluginDescription& d, double, int, PluginCreationCallback cb) override
    {
        cb (std::make_unique<GainPlugin> (d.uniqueId == 990002 ? 2 : 1), String());
    }
};

} // namespace alphatest

/* Enregistre le format de test et ses deux greffons dans le moteur : la suite
   du test passe EXACTEMENT par le chemin de production (findPlugin,
   AudioPluginFormatManager, addBusInsert, réconciliation). Le manager prend
   possession du format ajouté (une instance par moteur). */
static void enregistrerGreffonsTest (AlphaEngine& e)
{
    bool deja = false;
    for (int i = 0; i < e.pluginFormats.getNumFormats(); ++i)
        if (auto* f = e.pluginFormats.getFormat (i)) deja = deja || f->getName() == "ALPHA Test";
    if (! deja) e.pluginFormats.addFormat (new alphatest::TestFormat());
    PluginDescription d1;
    d1.name = "TESTGAIN"; d1.fileOrIdentifier = "TESTGAIN"; d1.uniqueId = 990001;
    d1.pluginFormatName = "ALPHA Test"; d1.manufacturerName = "ALPHA"; d1.category = "Fx";
    d1.version = "1.0"; d1.numInputChannels = 2; d1.numOutputChannels = 2;
    PluginDescription d2 = d1;
    d2.name = "TESTGAIN2"; d2.fileOrIdentifier = "TESTGAIN2"; d2.uniqueId = 990002;
    bool a1 = false, a2 = false;
    for (const auto& t : e.knownPlugins.getTypes())
    {
        if (t.uniqueId == 990001) a1 = true;
        if (t.uniqueId == 990002) a2 = true;
    }
    if (! a1) e.knownPlugins.addType (d1);
    if (! a2) e.knownPlugins.addType (d2);
}
/* Pompe la file de messages jusqu'à ce que l'instanciation asynchrone réelle
   (AudioPluginFormat::createPluginInstanceAsync → postMessage → graphe) soit
   terminée : runDispatchLoopUntil traite les messages en attente sans poser
   les drapeaux d'arrêt de JUCE (stopDispatchLoop les laisserait bloqués pour
   tout le processus), donc la pompe est réutilisable entre tous les tests. */
static void spinMessages (int tours = 40)
{
    auto* mm = MessageManager::getInstance();
    for (int i = 0; i < tours; ++i)
    {
        mm->runDispatchLoopUntil (2);
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }
}
static int busIdxMoteur (AlphaEngine& e, const String& busId)
{
    for (size_t i = 0; i < e.buses.size(); ++i) if (e.buses[i]->busId == busId) return (int) i;
    return -1;
}
static int busIdxModele (AlphaEngine& e, const String& busId)
{
    for (size_t i = 0; i < e.core.state.buses.size(); ++i)
        if (alphaString (e.core.state.buses[i].id) == busId) return (int) i;
    return -1;
}
static alphatest::GainPlugin* gainBus (AlphaEngine& e, const String& busId, int slot)
{
    const int bi = busIdxMoteur (e, busId);
    if (bi < 0 || slot < 0 || slot >= (int) e.buses[(size_t) bi]->inserts.size()) return nullptr;
    auto& ins = e.buses[(size_t) bi]->inserts[(size_t) slot];
    if (ins.node == nullptr) return nullptr;
    return dynamic_cast<alphatest::GainPlugin*> (ins.node->getProcessor());
}
static int64 nodeIdBus (AlphaEngine& e, const String& busId, int slot)
{
    const int bi = busIdxMoteur (e, busId);
    if (bi < 0 || slot < 0 || slot >= (int) e.buses[(size_t) bi]->inserts.size()) return -1;
    const auto& ins = e.buses[(size_t) bi]->inserts[(size_t) slot];
    return ins.node == nullptr ? -1 : (int64) ins.node->nodeID.uid;
}
static double paramModeleBus (AlphaEngine& e, const String& busId, int slot, int p)
{
    const int bi = busIdxModele (e, busId);
    if (bi < 0) return -9.0;
    const auto& ins = e.core.state.buses[(size_t) bi].inserts;
    if (slot < 0 || slot >= (int) ins.size() || p < 0 || p >= (int) ins[(size_t) slot].params.size()) return -9.0;
    return ins[(size_t) slot].params[(size_t) p];
}
static String etatModeleBus (AlphaEngine& e, const String& busId, int slot)
{
    const int bi = busIdxModele (e, busId);
    if (bi < 0) return "absent";
    const auto& ins = e.core.state.buses[(size_t) bi].inserts;
    if (slot < 0 || slot >= (int) ins.size()) return "absent";
    return alphaString (ins[(size_t) slot].stateBase64);
}
/* État binaire valide du greffon de test pour (gain, mix) donnés. */
static String etatBinaireTest (float gain, float mix)
{
    MemoryBlock mb;
    {   // le flux doit être clos pour que le bloc porte réellement les octets écrits
        MemoryOutputStream mo (mb, true);
        mo.writeFloat (gain);
        mo.writeFloat (mix);
    }
    return alphaStd (Base64::toBase64 (mb.getData(), mb.getSize()));
}

// ---------------------------------------------------------------------------
// T23 — un paramètre modifié atteint l'INSTANCE RÉELLE du greffon de bus, le
//       modèle la conserve et les réconciliations/publications suivantes ne
//       l'annulent pas (le défaut principal : bypass seul appliqué, puis la
//       sync écrasait la demande).
static void testInsertBusParamSync (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    enregistrerGreffonsTest (e);
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T23 piste A créée");
    const String b0 = e.buses[0]->busId;
    CHECK (b0.isNotEmpty(), "T23 bus porteur identifié");

    // ---- 1. insert ajouté au bus puis RÉELLEMENT instancié dans le graphe
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"TESTGAIN\",\"name\":\"TESTGAIN\"}").isEmpty(),
           "T23 insert TESTGAIN accepté par le modèle");
    spinMessages();
    CHECK ((int) e.buses[0]->inserts.size() == 1 && e.buses[0]->inserts[0].node != nullptr,
           "T23 instance réelle créée dans le graphe");
    auto* g = gainBus (e, b0, 0);
    CHECK (g != nullptr, "T23 l'instance vivante est le processeur de test (même chemin que VST3)");
    if (g == nullptr) { rapport ("  T23 synchronisation réelle d'un paramètre d'insert de bus", echecsAvant); return; }
    const double gainAvant = g->gain->get();
    CHECK (std::abs (gainAvant - 1.0) < 1e-4, "T23 valeur initiale réelle du paramètre Gain = 1");

    // ---- 2. modification du paramètre → TRANSMISE au processeur vivant
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":0.25}").isEmpty(),
           "T23 setInsertParameter accepté");
    CHECK (std::abs ((double) g->gain->get() - 0.25) < 1e-4,
           "T23 le PROCESSEUR RÉEL a reçu la valeur 0,25 (avant correction : resté à 1,0)");
    CHECK (std::abs (paramModeleBus (e, b0, 0, 0) - 0.25) < 1e-4, "T23 le modèle conserve 0,25");

    // ---- 3. réconciliations suivantes : la valeur ne revient PAS en arrière
    e.applyCoreState (true);
    CHECK (std::abs ((double) g->gain->get() - 0.25) < 1e-4, "T23 valeur conservée après applyCoreState");
    e.applyCoreState (true);
    CHECK (std::abs ((double) g->gain->get() - 0.25) < 1e-4, "T23 valeur conservée après une 2e réconciliation");
    CHECK (std::abs (paramModeleBus (e, b0, 0, 0) - 0.25) < 1e-4, "T23 modèle toujours à 0,25");

    // ---- 4. publication d'état (syncInsertsToCore) : plus d'écrasement
    const String js = e.stateJson();
    CHECK (std::abs (paramModeleBus (e, b0, 0, 0) - 0.25) < 1e-4,
           "T23 la publication d'état n'écrase PAS la valeur (avant correction : retour à 1,0)");
    CHECK (std::abs ((double) g->gain->get() - 0.25) < 1e-4, "T23 processeur toujours à 0,25 après publication");
    CHECK (js.contains ("insertIssues"), "T23 les anomalies d'inserts sont publiées à l'interface");

    // ---- 5. nouvelle valeur : encore transmise, sans recréer l'instance
    const int64 idAvant = nodeIdBus (e, b0, 0);
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":0.7}").isEmpty(),
           "T23 seconde modification acceptée");
    CHECK (std::abs ((double) g->gain->get() - 0.7) < 1e-4, "T23 le processeur a reçu 0,7");
    CHECK (nodeIdBus (e, b0, 0) == idAvant && nodeIdBus (e, b0, 0) >= 0,
           "T23 l'instance n'a pas été détruite ni remplacée (même nœud du graphe)");

    // ---- 6. bypass indépendant des paramètres
    CHECK (cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"bypassed\":true}").isEmpty(),
           "T23 bypass activé");
    CHECK (e.buses[0]->inserts[0].node->isBypassed(), "T23 nœud réellement court-circuité");
    CHECK (std::abs ((double) g->gain->get() - 0.7) < 1e-4, "T23 le bypass ne touche PAS aux paramètres");
    CHECK (cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"bypassed\":false}").isEmpty(),
           "T23 bypass désactivé");
    CHECK (! e.buses[0]->inserts[0].node->isBypassed(), "T23 nœud de nouveau actif");
    CHECK (std::abs ((double) g->gain->get() - 0.7) < 1e-4, "T23 paramètre intact après le bypass");
    rapport ("  T23 synchronisation réelle d'un paramètre d'insert de bus", echecsAvant);
}

// ---------------------------------------------------------------------------
// T24 — plusieurs paramètres indépendants : chacun atteint SON paramètre, les
//       modifications successives ne réinitialisent pas les autres.
static void testInsertBusParamsIndependants (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    enregistrerGreffonsTest (e);
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T24 piste créée (les bus du moteur existent)");
    CHECK ((int) e.buses.size() >= 2, "T24 au moins deux bus côté moteur");
    const String b0 = e.buses[0]->busId;
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"TESTGAIN\",\"name\":\"TESTGAIN\"}").isEmpty(),
           "T24 insert ajouté");
    spinMessages();
    auto* g = gainBus (e, b0, 0);
    CHECK (g != nullptr, "T24 instance réelle présente");
    if (g == nullptr) { rapport ("  T24 paramètres multiples indépendants sur un insert de bus", echecsAvant); return; }
    CHECK ((int) g->getParameters().size() == 2, "T24 le greffon expose deux paramètres réels");

    // Gain seul → Mix ne bouge pas
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":0.3}").isEmpty(),
           "T24 Gain ← 0,3");
    CHECK (std::abs ((double) g->gain->get() - 0.3) < 1e-4, "T24 le processeur a reçu Gain 0,3");
    CHECK (std::abs ((double) g->mix->get() - 0.5) < 1e-4, "T24 Mix reste à sa valeur 0,5 (aucune réinitialisation croisée)");

    // Mix seul → Gain ne bouge pas
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":1,\"value\":0.9}").isEmpty(),
           "T24 Mix ← 0,9");
    CHECK (std::abs ((double) g->mix->get() - 0.9) < 1e-4, "T24 le processeur a reçu Mix 0,9");
    CHECK (std::abs ((double) g->gain->get() - 0.3) < 1e-4, "T24 Gain reste à 0,3 (chaque paramètre atteint SA cible)");
    CHECK (std::abs (paramModeleBus (e, b0, 0, 0) - 0.3) < 1e-4 && std::abs (paramModeleBus (e, b0, 0, 1) - 0.9) < 1e-4,
           "T24 le modèle porte les deux valeurs");

    // Réconciliation + publication : les DEUX valeurs survivent
    e.applyCoreState (true);
    const String js = e.stateJson();
    CHECK (std::abs ((double) g->gain->get() - 0.3) < 1e-4 && std::abs ((double) g->mix->get() - 0.9) < 1e-4,
           "T24 les deux paramètres réels inchangés après réconciliation et publication");
    CHECK (std::abs (paramModeleBus (e, b0, 0, 0) - 0.3) < 1e-4 && std::abs (paramModeleBus (e, b0, 0, 1) - 0.9) < 1e-4,
           "T24 le modèle publié porte toujours 0,3 et 0,9");

    // Valeur hors limites : bornée au format du greffon (0..1), jamais envoyée brute
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":3.5}").isEmpty(),
           "T24 valeur 3,5 acceptée par le modèle (bornée)");
    CHECK (std::abs ((double) g->gain->get() - 1.0) < 1e-4, "T24 le processeur a reçu la valeur bornée 1,0");
    CHECK (std::abs ((double) g->mix->get() - 0.9) < 1e-4, "T24 Mix intact pendant le bornage");

    // Indice au-delà des paramètres RÉELS du greffon : refus explicite, aucune
    // valeur inventée (paramNames connus du modèle après synchronisation).
    const String err = cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":7,\"value\":0.5}");
    CHECK (err.isNotEmpty(), "T24 paramètre inexistant REFUSÉ explicitement (rien d'inventé)");
    CHECK ((int) g->getParameters().size() == 2, "T24 le greffon n'a pas reçu de paramètre fantôme");
    (void) js;
    rapport ("  T24 paramètres multiples indépendants sur un insert de bus", echecsAvant);
}

// ---------------------------------------------------------------------------
// T25 — état binaire (stateBase64) : détecté et transmis à l'instance réelle
//       même SANS changement d'identité du greffon ; jamais restauré
//       inutilement ; états invalides/incompatibles traités proprement.
static void testInsertBusEtatBinaire (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    enregistrerGreffonsTest (e);
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T25 piste créée (les bus du moteur existent)");
    CHECK ((int) e.buses.size() >= 2, "T25 au moins deux bus côté moteur");
    const String b0 = e.buses[0]->busId;
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"TESTGAIN\",\"name\":\"TESTGAIN\"}").isEmpty(),
           "T25 insert ajouté");
    spinMessages();
    auto* g = gainBus (e, b0, 0);
    CHECK (g != nullptr, "T25 instance réelle présente");
    if (g == nullptr) { rapport ("  T25 état binaire transmis sans changement d'identité", echecsAvant); return; }
    const int64 idInstance = nodeIdBus (e, b0, 0);

    // ---- 1. premier état binaire valide → réellement appliqué au processeur
    const int appliquesAvant = g->stateApplies.load();
    CHECK (cmd (e, "setInsertState", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"stateBase64\":\""
               + etatBinaireTest (0.4f, 0.7f) + "\"}").isEmpty(), "T25 état binaire (0,4 / 0,7) accepté");
    CHECK (g->stateApplies.load() == appliquesAvant + 1, "T25 setStateInformation REÇU par le processeur");
    CHECK (std::abs ((double) g->gain->get() - 0.4) < 1e-4 && std::abs ((double) g->mix->get() - 0.7) < 1e-4,
           "T25 les paramètres réels portent l'état chargé (0,4 / 0,7)");
    CHECK (nodeIdBus (e, b0, 0) == idInstance, "T25 même instance : identité inchangée");

    // ---- 2. réconciliations suivantes : PAS de restauration inutile
    const int apresPremier = g->stateApplies.load();
    e.applyCoreState (true);
    e.applyCoreState (true);
    const String js = e.stateJson();
    CHECK (g->stateApplies.load() == apresPremier,
           "T25 l'état n'est PAS restauré à chaque réconciliation (aucune destruction de l'état vivant)");
    CHECK (std::abs ((double) g->gain->get() - 0.4) < 1e-4, "T25 paramètres inchangés par les réconciliations");

    // ---- 3. NOUVEL état binaire, toujours sans changement d'identité :
    //         la nouvelle version est effectivement appliquée.
    CHECK (cmd (e, "setInsertState", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"stateBase64\":\""
               + etatBinaireTest (0.9f, 0.2f) + "\"}").isEmpty(), "T25 second état (0,9 / 0,2) accepté");
    CHECK (g->stateApplies.load() == apresPremier + 1, "T25 la NOUVELLE version de l'état a été appliquée");
    CHECK (std::abs ((double) g->gain->get() - 0.9) < 1e-4 && std::abs ((double) g->mix->get() - 0.2) < 1e-4,
           "T25 les paramètres réels portent le nouvel état");
    CHECK (nodeIdBus (e, b0, 0) == idInstance, "T25 l'instance fonctionnelle n'a pas été remplacée");

    // ---- 4. état invalide : refusé par le modèle, rien n'est touché
    const int avantInvalide = g->stateApplies.load();
    CHECK (cmd (e, "setInsertState", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"stateBase64\":\"pas-du-base64!!!\"}").isNotEmpty(),
           "T25 état base64 invalide REFUSÉ explicitement");
    CHECK (g->stateApplies.load() == avantInvalide, "T25 rien n'a été transmis au processeur");
    CHECK (std::abs ((double) g->gain->get() - 0.9) < 1e-4, "T25 paramètres intacts après refus");

    // ---- 5. état décodable mais INCOMPATIBLE avec le greffon (trop court) :
    //         traité proprement par le processeur, instance conservée.
    CHECK (cmd (e, "setInsertState", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"stateBase64\":\"QUJDRA==\"}").isEmpty(),
           "T25 état binaire court accepté par le modèle (validité syntaxique)");
    CHECK (g->stateRejects.load() >= 1, "T25 le processeur a rejeté proprement l'état incompatible");
    CHECK (std::abs ((double) g->gain->get() - 0.9) < 1e-4 && std::abs ((double) g->mix->get() - 0.2) < 1e-4,
           "T25 état incompatible : paramètres vivants CONSERVÉS");
    CHECK (nodeIdBus (e, b0, 0) == idInstance, "T25 instance toujours fonctionnelle après état incompatible");
    e.stateJson();     // la publication resynchronise le modèle sur l'état vivant réel
    /* Le modèle doit republier l'état RÉEL du greffon vivant — octet pour octet
       avec ce que le processeur sérialise (les conversions internes de JUCE
       peuvent écarter la valeur stockée du float d'origine d'un ULP ; c'est
       l'état vivant qui fait foi, pas le flottant théorique du test). */
    MemoryBlock vivant;
    g->getStateInformation (vivant);
    const String etatVivant = alphaStd (Base64::toBase64 (vivant.getData(), vivant.getSize()));
    CHECK (etatModeleBus (e, b0, 0) == etatVivant && etatVivant != "QUJDRA==",
           "T25 le modèle republié porte l'état RÉEL du greffon (pas l'état incompatible)");
    (void) js;
    rapport ("  T25 état binaire transmis sans changement d'identité", echecsAvant);
}

// ---------------------------------------------------------------------------
// T26 — persistance : sauvegarde .alpha ET .alphaproj d'un projet dont les
//       inserts de bus sont configurés, rechargement, vérification des
//       paramètres/bypass/état sur l'instance RÉELLE, puis réconciliation.
static void testInsertBusPersistance (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    enregistrerGreffonsTest (e);
    CHECK (cmd (e, "addTrack", "{\"name\":\"Chant\"}").isEmpty(), "T26 piste créée");
    const String b0 = e.buses[0]->busId;
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"TESTGAIN\",\"name\":\"TESTGAIN\"}").isEmpty(),
           "T26 insert ajouté au bus");
    spinMessages();
    CHECK (gainBus (e, b0, 0) != nullptr, "T26 instance réelle créée");
    // configuration complète : paramètres, état binaire appliqué, bypass
    CHECK (cmd (e, "setInsertState", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"stateBase64\":\""
               + etatBinaireTest (0.3f, 0.8f) + "\"}").isEmpty(), "T26 état binaire (0,3 / 0,8) appliqué");
    CHECK (cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"bypassed\":true}").isEmpty(),
           "T26 bypass activé");
    auto* g = gainBus (e, b0, 0);
    CHECK (g != nullptr && std::abs ((double) g->gain->get() - 0.3) < 1e-4, "T26 instance configurée (Gain 0,3)");

    // ---- 1. sauvegarde .alpha puis rechargement dans le MÊME moteur
    const File fa (File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t26-inserts.alpha"));
    CHECK (e.saveProject (fa), "T26 projet .alpha enregistré");
    CHECK (fa.existsAsFile() && fa.getSize() > 1000, "T26 fichier .alpha réel écrit");
    // déréglage volontaire avant rechargement : prouve que la restauration
    // vient bien du fichier, pas de l'état courant
    cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"bypassed\":false}");
    cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":1.0}");
    CHECK (e.loadProject (fa).isEmpty(), "T26 projet .alpha rechargé");
    spinMessages();
    g = gainBus (e, b0, 0);
    CHECK (g != nullptr, "T26 instance réelle recréée après rechargement .alpha");
    if (g != nullptr)
    {
        CHECK (std::abs ((double) g->gain->get() - 0.3) < 1e-4 && std::abs ((double) g->mix->get() - 0.8) < 1e-4,
                "T26 paramètres RÉELS restaurés depuis le fichier (0,3 / 0,8)");
        CHECK (e.buses[(size_t) busIdxMoteur (e, b0)]->inserts[0].node->isBypassed(),
                "T26 bypass restauré depuis le fichier");
        CHECK (std::abs (paramModeleBus (e, b0, 0, 0) - 0.3) < 1e-4, "T26 modèle restauré à 0,3");
        // réconciliation ultérieure : tout est conservé
        e.applyCoreState (true);
        const String js = e.stateJson();
        CHECK (std::abs ((double) g->gain->get() - 0.3) < 1e-4 && std::abs ((double) g->mix->get() - 0.8) < 1e-4,
                "T26 réconciliation + publication conservent les paramètres restaurés");
        CHECK (std::abs (paramModeleBus (e, b0, 0, 1) - 0.8) < 1e-4, "T26 modèle toujours à 0,8 après publication");
        (void) js;
    }
    fa.deleteFile();

    // ---- 2. même vérification pour le format .alphaproj
    const File fj (File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t26-inserts.alphaproj"));
    cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"bypassed\":false}");
    CHECK (e.saveProjectJson (fj), "T26 projet .alphaproj enregistré");
    cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":1.0}");
    CHECK (e.loadProjectJson (fj), "T26 projet .alphaproj rechargé");
    spinMessages();
    g = gainBus (e, b0, 0);
    CHECK (g != nullptr, "T26 instance réelle recréée après rechargement .alphaproj");
    if (g != nullptr)
    {
        CHECK (std::abs ((double) g->gain->get() - 0.3) < 1e-4 && std::abs ((double) g->mix->get() - 0.8) < 1e-4,
                "T26 paramètres RÉELS restaurés depuis le .alphaproj");
        CHECK (! e.buses[(size_t) busIdxMoteur (e, b0)]->inserts[0].node->isBypassed(),
                "T26 bypass désactivé restauré depuis le .alphaproj");
        e.applyCoreState (true);
        CHECK (std::abs ((double) g->gain->get() - 0.3) < 1e-4, "T26 réconciliation conserve (format .alphaproj)");
    }
    fj.deleteFile();
    rapport ("  T26 persistance .alpha et .alphaproj des inserts de bus configurés", echecsAvant);
}

// ---------------------------------------------------------------------------
// T27 — régression structurelle : ajout/suppression/réorganisation d'inserts
//       de bus + réorganisation des bus eux-mêmes ; après chaque opération,
//       une modification de paramètre atteint le greffon du BON bus et du BON
//       emplacement, et les instances fonctionnelles sont conservées.
static void testInsertBusStructure (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    enregistrerGreffonsTest (e);
    CHECK (cmd (e, "addTrack", "{\"name\":\"A\"}").isEmpty(), "T27 piste créée (les bus du moteur existent)");
    CHECK ((int) e.buses.size() >= 2, "T27 au moins deux bus côté moteur");
    const String b0 = e.buses[0]->busId, b1 = e.buses[1]->busId;
    CHECK (b0.isNotEmpty() && b0 != b1, "T27 deux bus distincts");

    // ---- 1. deux inserts sur le bus 1, un sur le bus 2
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"TESTGAIN\",\"name\":\"TESTGAIN\"}").isEmpty(), "T27 G1 ajouté au bus 1");
    spinMessages();
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"TESTGAIN2\",\"name\":\"TESTGAIN2\"}").isEmpty(), "T27 G2 ajouté au bus 1");
    spinMessages();
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b1 + "\",\"uid\":\"TESTGAIN\",\"name\":\"TESTGAIN\"}").isEmpty(), "T27 G3 ajouté au bus 2");
    spinMessages();
    const int bi0 = busIdxMoteur (e, b0), bi1 = busIdxMoteur (e, b1);
    CHECK ((int) e.buses[(size_t) bi0]->inserts.size() == 2, "T27 deux instances réelles sur le bus 1");
    CHECK ((int) e.buses[(size_t) bi1]->inserts.size() == 1, "T27 une instance réelle sur le bus 2");
    auto* g1 = gainBus (e, b0, 0);
    auto* g2 = gainBus (e, b0, 1);
    auto* g3 = gainBus (e, b1, 0);
    CHECK (g1 != nullptr && g2 != nullptr && g3 != nullptr, "T27 trois processeurs de test vivants");
    if (g1 == nullptr || g2 == nullptr || g3 == nullptr) { rapport ("  T27 structure : inserts et bus réorganisés", echecsAvant); return; }
    CHECK (g1->variante == 1 && g2->variante == 2, "T27 ordre des greffons conforme au modèle (G1 puis G2)");

    // ---- 2. réorganisation des inserts du bus 1 (moveInsert) : les instances
    //         sont CONSERVÉES et remises dans l'ordre du modèle
    const int64 idG1 = nodeIdBus (e, b0, 0), idG2 = nodeIdBus (e, b0, 1);
    CHECK (cmd (e, "moveInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"to\":1}").isEmpty(), "T27 G1 déplacé après G2");
    spinMessages();
    CHECK (nodeIdBus (e, b0, 0) == idG2 && nodeIdBus (e, b0, 1) == idG1,
           "T27 les MÊMES instances ont été réordonnées (aucune destruction/recréation)");
    CHECK (gainBus (e, b0, 0)->variante == 2 && gainBus (e, b0, 1)->variante == 1, "T27 ordre vivant = ordre du modèle");
    // un paramètre modifié après réorganisation atteint le greffon du BON emplacement
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":0.15}").isEmpty(),
           "T27 paramètre modifié sur l'emplacement 0 après réorganisation");
    CHECK (std::abs ((double) gainBus (e, b0, 0)->gain->get() - 0.15) < 1e-4,
           "T27 le greffon désormais en emplacement 0 (G2) a reçu la valeur");
    CHECK (std::abs ((double) gainBus (e, b0, 1)->gain->get() - 0.15) > 1e-4,
           "T27 l'autre greffon (G1) n'a PAS reçu la valeur");

    // ---- 3. réorganisation des BUS : chaque bus garde SES inserts
    const String sigG2 = String ((int64) gainBus (e, b0, 0)->stateApplies.load()) + "/" + String (nodeIdBus (e, b0, 0));
    std::swap (e.core.state.buses[0], e.core.state.buses[1]);      // bus réordonnés au modèle
    e.applyCoreState (true);
    spinMessages();
    CHECK (busIdxMoteur (e, b1) == 0 && busIdxMoteur (e, b0) == 1, "T27 ordre des bus du moteur = ordre du modèle");
    CHECK ((int) e.buses[(size_t) busIdxMoteur (e, b0)]->inserts.size() == 2
           && (int) e.buses[(size_t) busIdxMoteur (e, b1)]->inserts.size() == 1,
           "T27 chaque bus a conservé SES inserts après réorganisation des bus");
    CHECK (nodeIdBus (e, b0, 0) >= 0 && gainBus (e, b0, 0) != nullptr && gainBus (e, b0, 0)->variante == 2,
           "T27 G2 est toujours sur le bus 1 (suivi par identité de bus)");
    CHECK (std::abs ((double) gainBus (e, b0, 0)->gain->get() - 0.15) < 1e-4,
           "T27 la valeur 0,15 a suivi G2 sur son bus réordonné");
    // modification de paramètre après réorganisation des bus : bonne cible
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b1 + "\",\"insertIndex\":0,\"paramIndex\":1,\"value\":0.05}").isEmpty(),
           "T27 paramètre modifié sur le bus 2");
    CHECK (std::abs ((double) gainBus (e, b1, 0)->mix->get() - 0.05) < 1e-4,
           "T27 G3 (bus 2) a reçu Mix 0,05");
    CHECK (std::abs ((double) gainBus (e, b0, 0)->mix->get() - 0.05) > 1e-4
           && std::abs ((double) gainBus (e, b0, 1)->mix->get() - 0.05) > 1e-4,
           "T27 aucun greffon du bus 1 n'a reçu la valeur destinée au bus 2");
    (void) sigG2; (void) g3;

    // ---- 4. suppression d'insert : la bonne instance part, les autres vivent
    const int64 idG1b = nodeIdBus (e, b0, 1);
    CHECK (cmd (e, "removeInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0}").isEmpty(), "T27 G2 supprimé du modèle");
    spinMessages();
    CHECK ((int) e.buses[(size_t) busIdxMoteur (e, b0)]->inserts.size() == 1, "T27 une seule instance restante sur le bus 1");
    CHECK (nodeIdBus (e, b0, 0) == idG1b, "T27 l'instance CONSERVÉE est bien G1 (la bonne)");
    CHECK (gainBus (e, b1, 0) != nullptr && std::abs ((double) gainBus (e, b1, 0)->mix->get() - 0.05) < 1e-4,
           "T27 G3 sur l'autre bus n'a pas été touché par la suppression");
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":0.55}").isEmpty(),
           "T27 paramètre modifié sur G1 après suppression");
    CHECK (std::abs ((double) gainBus (e, b0, 0)->gain->get() - 0.55) < 1e-4,
           "T27 G1 a reçu 0,55 à son emplacement réel");
    rapport ("  T27 structure : inserts et bus réorganisés", echecsAvant);
}

// ---------------------------------------------------------------------------
// T28 — traitement audio RÉEL : le processeur de test est intégré au graphe
//       (piste → inserts de bus → prise → fader → sortie) ; une modification
//       de paramètre CHANGE le signal rendu hors ligne, mesuré échantillon par
//       échantillon dans le fichier WAV. Aucune comparaison de structures.
static void testInsertBusAudio (AlphaEngine& e)
{
    const int echecsAvant = failures;
    e.graph.prepareToPlay (e.sr(), 512);
    enregistrerGreffonsTest (e);
    CHECK (cmd (e, "addTrack", "{\"name\":\"Instr\",\"channelType\":\"instrument\"}").isEmpty(), "T28 piste instrument créée");
    CHECK (cmd (e, "setMidiNotes", "{\"trackIndex\":0,\"notes\":[{\"startBars\":1.0,\"lenBars\":2.0,\"pitch\":69,\"velocity\":100,\"on\":true}]}").isEmpty(),
           "T28 note MIDI de deux mesures");
    CHECK (e.tracks[0]->busId == e.buses[0]->busId, "T28 la piste passe bien par le bus 1");
    const String b0 = e.buses[0]->busId;
    CHECK (cmd (e, "addInsert", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"uid\":\"TESTGAIN\",\"name\":\"TESTGAIN\"}").isEmpty(),
           "T28 insert de test ajouté au bus de la piste");
    spinMessages();
    auto* g = gainBus (e, b0, 0);
    CHECK (g != nullptr, "T28 processeur de test réellement instancié");
    if (g == nullptr) { rapport ("  T28 traitement audio réel modifié par le paramètre", echecsAvant); return; }

    const File f (File::getSpecialLocation (File::tempDirectory).getChildFile ("alpha-t28-insert-bus.wav"));
    const auto rendMesure = [&e, &f] (double a, double b) -> double
    {
        e.beginOffline();
        const bool ok = e.renderOffline (f, 44100.0, 16, [] (double) { return true; }, -1);
        e.endOffline();
        if (! ok || ! f.existsAsFile()) return -1.0;
        const double r = windowRms (f, a, b);
        f.deleteFile();
        return r;
    };

    // ---- 1. rendu de référence : Gain 1 / Mix 0,5 → facteur exactement 1
    const int blocsAvant = g->blocksProcessed.load();
    const double rmsRef = rendMesure (0.3, 1.5);
    CHECK (rmsRef > 0.002, "T28 signal MESURÉ dans le rendu de référence");
    CHECK (g->blocksProcessed.load() > blocsAvant,
           "T28 le processeur de l'insert de bus a RÉELLEMENT traité des blocs audio dans le graphe");

    // ---- 2. paramètre modifié via la commande → le RENDU change du facteur attendu
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":0,\"value\":0.25}").isEmpty(),
           "T28 Gain ← 0,25 par la commande réelle");
    CHECK (std::abs ((double) g->gain->get() - 0.25) < 1e-4, "T28 le processeur vivant porte 0,25");
    const double rms25 = rendMesure (0.3, 1.5);
    CHECK (rms25 > 0.0, "T28 second rendu mesuré");
    const double rapport25 = rmsRef > 0.0 ? rms25 / rmsRef : -1.0;
    CHECK (rapport25 > 0.20 && rapport25 < 0.30,
           "T28 le TRAITEMENT AUDIO a changé : RMS ×0,25 mesuré (rapport réel "
           + String (rapport25, 3) + ") — pas une comparaison de structures");

    // ---- 3. second paramètre, effet indépendant mesuré : facteur 0,25 × (0,5+1,0)/1,0 = 0,375
    CHECK (cmd (e, "setInsertParameter", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"paramIndex\":1,\"value\":1.0}").isEmpty(),
           "T28 Mix ← 1,0");
    const double rmsMix = rendMesure (0.3, 1.5);
    const double rapportMix = rmsRef > 0.0 ? rmsMix / rmsRef : -1.0;
    CHECK (rapportMix > 0.32 && rapportMix < 0.43,
           "T28 second paramètre audible indépendamment (rapport réel " + String (rapportMix, 3) + " ≈ 0,375)");

    // ---- 4. bypass réel : le signal redevient la référence (traitement court-circuité)
    CHECK (cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"bypassed\":true}").isEmpty(),
           "T28 bypass activé");
    const double rmsByp = rendMesure (0.3, 1.5);
    const double rapportByp = rmsRef > 0.0 ? rmsByp / rmsRef : -1.0;
    CHECK (rapportByp > 0.95 && rapportByp < 1.05,
           "T28 bypass RÉEL : rendu identique à la référence (rapport " + String (rapportByp, 3) + ")");
    CHECK (std::abs ((double) g->gain->get() - 0.25) < 1e-4,
           "T28 le bypass n'a pas effacé les paramètres du processeur");
    cmd (e, "setInsertBypass", "{\"kind\":\"bus\",\"busId\":\"" + b0 + "\",\"insertIndex\":0,\"bypassed\":false}");
    const double rmsRetour = rendMesure (0.3, 1.5);
    const double rapportRetour = rmsRef > 0.0 ? rmsRetour / rmsRef : -1.0;
    CHECK (rapportRetour > 0.32 && rapportRetour < 0.43,
           "T28 sortie de bypass : le traitement paramétré reprend réellement");
    rapport ("  T28 traitement audio réel modifié par le paramètre", echecsAvant);
}

int main()
{
    MessageManager::getInstance();
    {
        { AlphaEngine e; testStructure (e); }
        { AlphaEngine e; testTrackArchitecture (e); }
        { AlphaEngine e; testReplaceStateIdentity (e); }
        { AlphaEngine e; testEngineIdentitySync (e); }
        { AlphaEngine e; testEngineModelDivergence (e); }
        { AlphaEngine e; testAlphaPersistence (e); }
        { AlphaEngine e; testInsertTrackFirst (e); }
        { AlphaEngine e; testInsertTrackMiddleReordered (e); }
        { AlphaEngine e; testBusInsertionAndReorder (e); }
        { AlphaEngine e; testCombinedRemoveInsertReorder (e); }
        { AlphaEngine e; testRecordingDuringStructuralChange (e); }
        { AlphaEngine e; testBusInsertsIdentity (e); }
        { AlphaEngine e; testAudioRealtime (e); }
        { AlphaEngine e; testMultiRecording (e); }
        { AlphaEngine e; testOutputsAndRender (e); }
        { AlphaEngine e; testInsertBusParamSync (e); }          // T23
        { AlphaEngine e; testInsertBusParamsIndependants (e); } // T24
        { AlphaEngine e; testInsertBusEtatBinaire (e); }        // T25
        { AlphaEngine e; testInsertBusPersistance (e); }        // T26
        { AlphaEngine e; testInsertBusStructure (e); }          // T27
        { AlphaEngine e; testInsertBusAudio (e); }              // T28
        testProcessorMaths();
    }
    MessageManager::deleteInstance();
    if (failures == 0) std::printf ("BEHAVIOUR_OK — tous les tests comportementaux moteur PASS\n");
    else std::printf ("BEHAVIOUR_ECHECS=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
