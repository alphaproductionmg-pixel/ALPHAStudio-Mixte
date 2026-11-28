// Tests C++17 du noyau de projet J2→J6, sans JUCE et sans dépendance.
#include "../Engines/ALPHA-Studio/Source/AlphaProjectCore.h"

#include <algorithm>
#include <cassert>
#include <vector>
#include <cmath>
#include <iostream>
#include <string>

using namespace alpha;

static JsonValue commandPayload (std::initializer_list<std::pair<const char*, JsonValue>> values)
{
    JsonValue p (JsonValue::Type::Object);
    for (const auto& kv : values) p[kv.first] = kv.second;
    return p;
}

static void testJ2JsonAndProject()
{
    std::string err;
    JsonValue j = JsonValue::parse ("{\"format\":\"ALPHAPROJ\",\"texte\":\"é\\u00e9\",\"points\":[[1,0.5],[9,1]],\"ok\":true,\"n\":-2.25}", err);
    assert (err.empty());
    assert (j.isObject());
    assert (jString (j, "texte") == "éé");
    assert (std::abs (jNumber (j, "n") + 2.25) < 1e-12);
    assert (jBool (j, "ok"));
    assert (j.get ("points").array.size() == 2);
    assert (j.dump().find ("ALPHAPROJ") != std::string::npos);
    JsonValue bad = JsonValue::parse ("{\"x\":", err);
    (void) bad;
    assert (! err.empty());

    ProjectCore core;
    auto doc = core.serialize();
    assert (doc.find ("\"format\":\"ALPHAPROJ\"") != std::string::npos);
    assert (doc.find ("\"schema\":3") != std::string::npos);
    assert (doc.find ("\"videoEnabled\":false") != std::string::npos);
    assert (core.state.buses.size() == 4);
    assert (core.state.templates.size() == 4);
    assert (core.state.projectLengthBars() >= 84.0);

    ProjectCore loaded;
    assert (loaded.load (doc));
    assert (loaded.state.buses.size() == core.state.buses.size());
    assert (loaded.state.markers.size() == core.state.markers.size());
    assert (! loaded.load ("{\"format\":\"AUTRE\"}"));
    assert (! loaded.lastError.empty());
    std::cout << "j2a JSON/.alphaproj : PASS\n";
}

static void testJ2UnlimitedHistoryReal()
{
    ProjectCore core;
    const double initial = core.state.masterDb;
    for (int i = 0; i < 60; ++i)
        assert (core.command ("setMaster", commandPayload ({ { "volumeDb", JsonValue ((i + 1) / 10.0) } })));
    assert (core.history.size() == 61); // état initial + 60 mutations, sans limite à 40.
    assert (core.history.canUndo());
    for (int i = 0; i < 60; ++i) assert (core.undo());
    assert (std::abs (core.state.masterDb - initial) < 1e-12);
    assert (! core.history.canUndo());
    for (int i = 0; i < 60; ++i) assert (core.redo());
    assert (std::abs (core.state.masterDb - 6.0) < 1e-12);
    assert (core.jumpHistory (30));
    assert (core.history.index() == 30);
    assert (core.apiState().get ("history").array.size() == 61);
    std::cout << "j2b historique illimité, undo/redo/jump : PASS\n";
}

static void testJ2EditingAndPersistence()
{
    ProjectCore core;
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Voix") } })));
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Guitare") } })));
    assert (core.command ("addClip", commandPayload ({ { "trackIndex", JsonValue (0) }, { "name", JsonValue ("Prise.wav") }, { "media", JsonValue ("Media/Prise.wav") }, { "startBars", JsonValue (3.0) }, { "lenBars", JsonValue (4.0) } })));
    JsonValue paste (JsonValue::Type::Object);
    JsonValue pasteClips (JsonValue::Type::Array);
    JsonValue c0 (JsonValue::Type::Object);
    c0["trackIndex"] = JsonValue (1); c0["name"] = JsonValue ("Copie 1");
    c0["media"] = JsonValue ("Media/Prise.wav"); c0["startBars"] = JsonValue (5.0); c0["lenBars"] = JsonValue (4.0);
    JsonValue c1 (JsonValue::Type::Object);
    c1["trackIndex"] = JsonValue (0); c1["name"] = JsonValue ("Copie 2");
    c1["media"] = JsonValue ("Media/Prise.wav"); c1["startBars"] = JsonValue (9.0); c1["lenBars"] = JsonValue (4.0);
    pasteClips.array.push_back (c0); pasteClips.array.push_back (c1); paste["clips"] = pasteClips;
    assert (core.command ("pasteClips", paste));
    assert (core.state.tracks[0].clips.size() == 2);
    assert (core.state.tracks[1].clips.size() == 1);
    assert (core.state.media.size() == 1);
    assert (core.command ("splitClip", commandPayload ({ { "trackIndex", JsonValue (0) }, { "clipIndex", JsonValue (0) }, { "atBars", JsonValue (5.0) } })));
    assert (core.state.tracks[0].clips.size() == 3);
    assert (core.command ("duplicateTrack", commandPayload ({ { "index", JsonValue (0) } })));
    assert (core.state.tracks.size() == 3);
    JsonValue replacement (JsonValue::Type::Object);
    replacement["state"] = stateToJson (core.state);
    assert (core.command ("replaceState", replacement));
    assert (core.state.tracks[1].name == "Voix copie");
    const auto historyBeforeNoOp = core.history.size();
    JsonValue noOp (JsonValue::Type::Object);
    noOp["state"] = stateToJson (core.state);
    assert (core.command ("replaceState", noOp));
    assert (core.history.size() == historyBeforeNoOp); // l'horodatage seul ne crée pas de niveau.
    core.markSaved();
    assert (! core.dirty);
    assert (core.command ("setTempo", commandPayload ({ { "bpm", JsonValue (140.0) } })));
    assert (core.dirty);
    assert (core.revert());
    assert (std::abs (core.state.bpm - 120.0) < 1e-12);
    std::cout << "j2c édition multi-pistes, médias, revert : PASS\n";
}

static void testJ3J4AutomationAndDsp()
{
    ProjectCore core;
    assert (core.command ("setRecordingOptions", commandPayload ({ { "punchEnabled", JsonValue (true) }, { "punchInBars", JsonValue (9.0) }, { "punchOutBars", JsonValue (17.0) }, { "precountBars", JsonValue (1.0) }, { "latencyMs", JsonValue (3.5) } })));
    assert (std::abs (core.state.latencyMs - 3.5) < 1e-12);
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Synth") } })));
    JsonValue pts (JsonValue::Type::Array);
    JsonValue a (JsonValue::Type::Array); a.array.push_back (JsonValue (1.0)); a.array.push_back (JsonValue (0.25)); pts.array.push_back (a);
    JsonValue b (JsonValue::Type::Array); b.array.push_back (JsonValue (9.0)); b.array.push_back (JsonValue (0.85)); pts.array.push_back (b);
    JsonValue p (JsonValue::Type::Object); p["trackIndex"] = JsonValue (0); p["param"] = JsonValue ("Volume"); p["points"] = pts;
    assert (core.command ("setAutomation", p));
    assert (core.state.tracks[0].automation.size() == 1);
    assert (std::abs (core.state.tracks[0].automation[0].valueAt (5.0) - 0.55) < 1e-9);
    assert (core.command ("setFx", commandPayload ({ { "trackIndex", JsonValue (0) }, { "band", JsonValue (2) }, { "field", JsonValue ("gainDb") }, { "value", JsonValue (6.0) } })));
    assert (std::abs (core.state.tracks[0].fx.eq[2].gainDb - 6.0) < 1e-12);
    EqBand band; band.freq = 2500.0; band.gainDb = 6.0; band.q = 0.9;
    Biquad q = makeBiquad (band, 48000.0);
    assert (std::isfinite (q.b0) && std::isfinite (q.a1));
    float y = 0.0f;
    for (int i = 0; i < 256; ++i) y = q.process (i % 2 ? 0.5f : -0.5f);
    assert (std::isfinite (y));
    assert (std::abs (compressorGainDb (-6.0, -18.0, 3.0) + 8.0) < 1e-9);
    DynamicsProcessor comp;
    Dynamics d; d.enabled = true; d.thresholdDb = -18; d.ratio = 4; comp.configure (48000.0, d);
    float l = 0.9f, r = 0.9f; comp.process (l, r);
    assert (std::isfinite (l));
    MeterAccumulator meter;
    for (int i = 0; i < 1000; ++i) meter.add (0.25f, -0.25f);
    assert (std::isfinite (meter.lufs()));
    assert (meter.peakValue() >= 0.25);
    std::cout << "j3/j4 punch, automation, EQ, dynamique, LUFS : PASS\n";
}

static void testJ5J6MidiPrefsVideo()
{
    ProjectCore core;
    assert (core.command ("applyTemplate", commandPayload ({ { "name", JsonValue ("Démo 4 pistes") } })));
    assert (core.state.tracks.size() == 4);
    assert (core.state.media.size() == 4);
    assert (core.state.videoEnabled == false);
    JsonValue notes (JsonValue::Type::Array);
    for (int i = 0; i < 3; ++i)
    {
        JsonValue n (JsonValue::Type::Object);
        n["startBars"] = JsonValue (1.0 + i * 0.27);
        n["lenBars"] = JsonValue (0.25);
        n["pitch"] = JsonValue (60 + i);
        n["velocity"] = JsonValue (100);
        notes.array.push_back (n);
    }
    JsonValue p (JsonValue::Type::Object); p["trackIndex"] = JsonValue (0); p["notes"] = notes;
    assert (core.command ("setMidiNotes", p));
    assert (core.state.tracks[0].instrument);
    assert (core.command ("quantizeMidi", commandPayload ({ { "trackIndex", JsonValue (0) }, { "gridBars", JsonValue (0.25) } })));
    assert (std::abs (core.state.tracks[0].midiNotes[1].startBars - 1.25) < 1e-9);
    assert (core.command ("setPreferences", commandPayload ({ { "autoSave", JsonValue (true) }, { "highContrast", JsonValue (true) }, { "autoSaveSeconds", JsonValue (15.0) } })));
    assert (core.state.preferences.highContrast);
    assert (core.command ("setControlRoom", commandPayload ({ { "monitorDb", JsonValue (-3.0) }, { "mono", JsonValue (true) }, { "dim", JsonValue (true) } })));
    assert (core.state.controlRoom.mono && core.state.controlRoom.dim);
    assert (! core.command ("setVideoEnabled", commandPayload ({ { "enabled", JsonValue (true) } })));
    assert (core.state.videoEnabled == false);
    assert (core.lastError.find ("test final") != std::string::npos);
    const std::string original = "ALPHA Studio J2-J6 :: médias ✦";
    assert (base64Decode (base64Encode (original)) == original);
    uint32_t seed = 7;
    assert (std::isfinite (triangularDither (seed)));
    std::vector<MidiNote> smfNotes;
    smfNotes.push_back ({ 1.0, 0.25, 60, 100, true });
    smfNotes.push_back ({ 1.25, 0.5, 64, 90, true });
    const auto smf = makeSmf (smfNotes, 480);
    assert (smf.compare (0, 4, "MThd") == 0);
    const auto parsed = parseSmf (smf);
    assert (parsed.error.empty());
    assert (parsed.notes.size() == 2);
    assert (parsed.notes[0].pitch == 60);
    assert (std::abs (parsed.notes[1].startBars - 1.25) < 1e-9);
    std::cout << "j5/j6 modèle, MIDI, préférences, Control Room, vidéo verrouillée : PASS\n";
}

static void testAuditHardening()
{
    // S5 : grammaire numérique JSON stricte, sans valeur non finie.
    std::string err;
    JsonValue strict = JsonValue::parse ("{\"x\":-2.5e+1,\"y\":0,\"z\":1.25}", err);
    assert (err.empty());
    assert (std::abs (jNumber (strict, "x") + 25.0) < 1e-12);
    assert (std::abs (jNumber (strict, "y")) < 1e-12);
    const char* invalidNumbers[] = {
        "{\"x\":1.}", "{\"x\":1e}", "{\"x\":1e+}", "{\"x\":01}",
        "{\"x\":+1}", "{\"x\":1e999}", "{\"x\":NaN}", "{\"x\":.5}"
    };
    for (const char* text : invalidNumbers)
    {
        err.clear();
        const auto bad = JsonValue::parse (text, err);
        (void) bad;
        assert (! err.empty());
    }

    // S6 : paire UTF-16 valide, substituts isolés ou mal appariés rejetés.
    err.clear();
    JsonValue unicode = JsonValue::parse ("{\"a\":\"\\uD83D\\uDE00\"}", err);
    assert (err.empty());
    assert (jString (unicode, "a") == "\xf0\x9f\x98\x80");
    const char* invalidUnicode[] = {
        "{\"a\":\"\\uD83D\"}", "{\"a\":\"\\uDE00\"}",
        "{\"a\":\"\\uD83D\\uD83D\"}", "{\"a\":\"\\uD83Dx\"}"
    };
    for (const char* text : invalidUnicode)
    {
        err.clear();
        const auto bad = JsonValue::parse (text, err);
        (void) bad;
        assert (! err.empty());
    }

    // S2/S3/S4 : SMF borné, formats 0/1, PPQN réel, Note Off avant Note On au même tick.
    std::vector<MidiNote> repeat;
    repeat.push_back ({ 1.0, 0.25, 60, 100, true });
    repeat.push_back ({ 1.25, 0.25, 60, 110, true });
    const auto smf = makeSmf (repeat, 480);
    size_t p = 22; // MThd 14 octets + en-tête MTrk 8 octets.
    bool ok = true;
    std::vector<int> statuses;
    std::vector<uint32_t> deltas;
    while (p < smf.size())
    {
        const uint32_t delta = readVarLen (smf, p, smf.size(), ok);
        assert (ok && p < smf.size());
        const int status = static_cast<uint8_t> (smf[p++]);
        if (status == 0xff)
        {
            p += 1;
            const uint32_t l = readVarLen (smf, p, smf.size(), ok);
            assert (ok && (size_t) l <= smf.size() - p);
            p += (size_t) l;
            break;
        }
        statuses.push_back (status);
        deltas.push_back (delta);
        p += 2;
    }
    assert (statuses.size() >= 4);
    assert (statuses[1] == 0x80);
    assert (statuses[2] == 0x90);
    assert (deltas[2] == 0);

    const auto smf960 = makeSmf (repeat, 960);
    const auto parsed960 = parseSmf (smf960);
    assert (parsed960.error.empty());
    assert (parsed960.ticksPerQuarter == 960);
    std::string bad = smf;
    bad[9] = 2;
    assert (! parseSmf (bad).error.empty()); // format SMF 2 rejeté
    bad = smf; bad[12] = static_cast<char> (0x80); bad[13] = 0;
    assert (! parseSmf (bad).error.empty()); // division SMPTE rejetée explicitement
    bad = smf; bad[18] = 0x7f; bad[19] = static_cast<char> (0xff); bad[20] = static_cast<char> (0xff); bad[21] = static_cast<char> (0xff);
    assert (! parseSmf (bad).error.empty()); // longueur MTrk excessive
    assert (! parseSmf (smf.substr (0, smf.size() - 2)).error.empty()); // piste tronquée
    std::cout << "audit S2/S3/S4/S5/S6 : PASS\n";
}

// =====================================================================
// Audit v6 — modèle étendu réel : types de canaux, routage, départs,
// inserts persistés, Quick Controls, marqueurs, carte de tempo, mesures,
// informations projet, espaces de travail, instantanés, projets récents,
// raccourcis, éditeur logique MIDI, modificateurs MIDI, pistes vides,
// dossiers de greffons, disposition d'interface et fermeture de projet.
// =====================================================================
static void testAuditV6ExtendedModel()
{
    ProjectCore core;
    core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Chant") } }));
    core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Synthé") } }));
    assert (core.state.tracks.size() == 2);

    // --- type de canal réel : audio / instrument / midi / group / fx
    assert (core.command ("setChannelType", commandPayload ({ { "index", JsonValue (1) }, { "type", JsonValue ("instrument") } })));
    assert (core.state.tracks[1].channelType == "instrument");
    assert (core.state.tracks[1].instrument);          // drapeau legacy synchronisé
    assert (core.command ("setChannelType", commandPayload ({ { "index", JsonValue (0) }, { "type", JsonValue ("midi") } })));
    assert (core.state.tracks[0].channelType == "midi" && ! core.state.tracks[0].instrument);
    assert (! core.command ("setChannelType", commandPayload ({ { "index", JsonValue (0) }, { "type", JsonValue ("inconnu") } })));
    assert (core.lastError.find ("inconnu") != std::string::npos);

    // --- routage réel : entrées/sorties, canal MIDI, bus, latence, transposition
    assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) },
                                                              { "inputDevice", JsonValue ("ASIO Delta 1010") },
                                                              { "inputChannel", JsonValue (2) },
                                                              { "outputDevice", JsonValue ("Bus C") },
                                                              { "bus", JsonValue (2) },
                                                              { "midiChannel", JsonValue (7) },
                                                              { "delaySamples", JsonValue (128) },
                                                              { "transposeSemitones", JsonValue (-2) } })));
    const auto& t0 = core.state.tracks[0];
    assert (t0.inputDevice == "ASIO Delta 1010" && t0.inputChannel == 2);
    assert (t0.bus == 2 && t0.outputDevice == "Bus C");
    assert (t0.midiChannel == 7 && t0.delaySamples == 128 && t0.transposeSemitones == -2);

    // --- départs auxiliaires réels (pré/post fader, niveau, activation)
    assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "bus", JsonValue (1) },
                                                       { "db", JsonValue (-9.0) }, { "preFader", JsonValue (true) } })));
    assert (core.state.tracks[0].sends.size() == 1);
    assert (core.state.tracks[0].sends[0].bus == 1 && core.state.tracks[0].sends[0].preFader);
    assert (core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) },
                                                       { "field", JsonValue ("db") }, { "value", JsonValue (-3.5) } })));
    assert (std::abs (core.state.tracks[0].sends[0].db + 3.5) < 1e-9);
    assert (core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) },
                                                       { "field", JsonValue ("enabled") }, { "value", JsonValue (false) } })));
    assert (! core.state.tracks[0].sends[0].enabled);
    assert (! core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (5) } })));
    assert (core.command ("removeSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) } })));
    assert (core.state.tracks[0].sends.empty());

    // --- inserts réels : ajout, ordre, bypass, paramètres, état binaire, suppression
    assert (core.command ("addInsert", commandPayload ({ { "index", JsonValue (0) },
                                                        { "uid", JsonValue ("VST3|Comp|AlphaAudio|1111AAAA") },
                                                        { "name", JsonValue ("Compresseur") },
                                                        { "format", JsonValue ("VST3") },
                                                        { "file", JsonValue ("C:/VST3/Comp.vst3") },
                                                        { "manufacturer", JsonValue ("AlphaAudio") },
                                                        { "category", JsonValue ("Dynamics") },
                                                        { "latencySamples", JsonValue (64) } })));
    assert (core.command ("addInsert", commandPayload ({ { "index", JsonValue (0) },
                                                        { "uid", JsonValue ("VST3|EQ|AlphaAudio|2222BBBB") },
                                                        { "name", JsonValue ("Égaliseur") },
                                                        { "slot", JsonValue (0) } })));
    assert (core.state.tracks[0].inserts.size() == 2);
    assert (core.state.tracks[0].inserts[0].name == "Égaliseur");   // insertion à l'emplacement demandé
    assert (core.state.tracks[0].inserts[1].latencySamples == 64);
    assert (core.command ("setInsertBypass", commandPayload ({ { "index", JsonValue (0) }, { "insertIndex", JsonValue (1) },
                                                               { "bypassed", JsonValue (true) } })));
    assert (core.state.tracks[0].inserts[1].bypassed);
    assert (core.command ("setInsertParameter", commandPayload ({ { "index", JsonValue (0) }, { "insertIndex", JsonValue (1) },
                                                                  { "paramIndex", JsonValue (2) }, { "value", JsonValue (0.75) } })));
    assert (core.state.tracks[0].inserts[1].params.size() == 3);
    assert (std::abs (core.state.tracks[0].inserts[1].params[2] - 0.75) < 1e-9);
    assert (core.command ("setInsertState", commandPayload ({ { "index", JsonValue (0) }, { "insertIndex", JsonValue (1) },
                                                              { "stateBase64", JsonValue ("QUJDRA==") } })));
    assert (core.state.tracks[0].inserts[1].stateBase64 == "QUJDRA==");
    assert (core.state.tracks[0].inserts[1].name == "Compresseur");
    assert (core.command ("moveInsert", commandPayload ({ { "index", JsonValue (0) }, { "insertIndex", JsonValue (0) }, { "to", JsonValue (1) } })));
    assert (core.state.tracks[0].inserts[0].name == "Compresseur");          // déplacement réel
    assert (core.state.tracks[0].inserts[1].name == "Égaliseur");
    assert (core.state.tracks[0].inserts[0].stateBase64 == "QUJDRA==");      // l'état suit l'insert
    assert (! core.command ("addInsert", commandPayload ({ { "index", JsonValue (0) } })));   // greffon sans identifiant réel
    assert (core.command ("removeInsert", commandPayload ({ { "index", JsonValue (0) }, { "insertIndex", JsonValue (1) } })));
    assert (core.state.tracks[0].inserts.size() == 1);
    assert (core.state.tracks[0].inserts[0].name == "Compresseur");
    // inserts de bus réels
    assert (core.command ("addInsert", commandPayload ({ { "kind", JsonValue ("bus") }, { "busIndex", JsonValue (0) },
                                                         { "uid", JsonValue ("VST3|Limit|Alpha|3333") },
                                                         { "name", JsonValue ("Limiteur") } })));
    assert (core.state.buses[0].inserts.size() == 1);

    // --- persistance réelle des inserts/départs/types dans le .alphaproj
    const std::string doc = core.serialize();
    assert (doc.find ("\"inserts\"") != std::string::npos);
    assert (doc.find ("\"channelType\":\"midi\"") != std::string::npos);
    ProjectCore reloaded;
    assert (reloaded.load (doc));
    assert (reloaded.state.tracks[0].inserts.size() == 1);
    assert (reloaded.state.tracks[0].inserts[0].stateBase64 == "QUJDRA==");
    assert (reloaded.state.tracks[0].channelType == "midi");
    assert (reloaded.state.tracks[0].midiChannel == 7);
    assert (reloaded.state.buses[0].inserts.size() == 1);

    // --- Quick Controls réellement affectés et appliqués au moteur
    assert (core.command ("setQuickControl", commandPayload ({ { "index", JsonValue (0) }, { "slot", JsonValue (0) },
                                                               { "target", JsonValue ("track") }, { "param", JsonValue ("pan") },
                                                               { "label", JsonValue ("Panoramique") } })));
    assert (core.state.tracks[0].quickControls[0].assigned);
    assert (core.command ("applyQuickControl", commandPayload ({ { "index", JsonValue (0) }, { "slot", JsonValue (0) },
                                                                 { "value", JsonValue (-0.4) } })));
    assert (std::abs (core.state.tracks[0].pan + 0.4) < 1e-9);
    assert (! core.command ("applyQuickControl", commandPayload ({ { "index", JsonValue (0) }, { "slot", JsonValue (3) } })));
    assert (core.lastError.find ("non affecté") != std::string::npos);

    // --- marqueurs : ajout réel, tri, renommage, suppression
    assert (core.command ("setTransportState", commandPayload ({ { "positionBars", JsonValue (13.0) } })));
    assert (core.command ("addMarker", commandPayload ({ { "name", JsonValue ("Couplet 3") } })));
    assert (! core.state.markers.empty());
    const size_t before = core.state.markers.size();
    for (size_t i = 1; i < core.state.markers.size(); ++i)
        assert (core.state.markers[i - 1].bars <= core.state.markers[i].bars);   // réellement triés
    bool found = false;
    int markerIndex = 0;
    for (size_t i = 0; i < core.state.markers.size(); ++i)
        if (core.state.markers[i].name == "Couplet 3") { found = true; markerIndex = static_cast<int> (i); }
    assert (found);
    assert (core.command ("renameMarker", commandPayload ({ { "markerIndex", JsonValue (markerIndex) }, { "name", JsonValue ("Pont B") } })));
    assert (core.state.markers[static_cast<size_t> (markerIndex)].name == "Pont B");
    assert (core.command ("removeMarker", commandPayload ({ { "markerIndex", JsonValue (markerIndex) } })));
    assert (core.state.markers.size() == before - 1);
    assert (! core.command ("removeMarker", commandPayload ({ { "markerIndex", JsonValue (9999) } })));

    // --- carte de tempo réelle : conversion mesure ↔ secondes intégrée
    ProjectCore tempo;
    tempo.command ("setTempo", commandPayload ({ { "bpm", JsonValue (120.0) } }));
    assert (std::abs (tempo.state.secondsAtBars (3.0) - 4.0) < 1e-9);       // 2 mesures à 120 BPM = 4 s
    assert (tempo.command ("addTempoEvent", commandPayload ({ { "bars", JsonValue (3.0) }, { "bpm", JsonValue (60.0) } })));
    assert (tempo.state.tempoEvents.size() == 2);
    assert (std::abs (tempo.state.secondsAtBars (5.0) - 12.0) < 1e-9);      // 4 s + 2 mesures à 60 BPM = 8 s
    assert (std::abs (tempo.state.bpmAt (4.0) - 60.0) < 1e-9);
    assert (std::abs (tempo.state.barsAtSeconds (12.0) - 5.0) < 1e-9);      // conversion inverse réelle
    assert (tempo.command ("removeTempoEvent", commandPayload ({ { "bars", JsonValue (3.0) } })));
    assert (tempo.state.tempoEvents.size() == 1);
    assert (! tempo.command ("removeTempoEvent", commandPayload ({ { "bars", JsonValue (1.0) } })));  // le projet garde un tempo

    // --- changements de mesure réels
    assert (core.command ("addSignature", commandPayload ({ { "bars", JsonValue (9.0) }, { "numerator", JsonValue (3) }, { "denominator", JsonValue (4) } })));
    assert (core.state.signatureAt (10.0).numerator == 3);
    assert (! core.command ("addSignature", commandPayload ({ { "bars", JsonValue (17.0) }, { "numerator", JsonValue (5) }, { "denominator", JsonValue (3) } })));
    assert (core.lastError.find ("puissance de 2") != std::string::npos);
    assert (core.command ("removeSignature", commandPayload ({ { "bars", JsonValue (9.0) } })));

    // --- informations projet réelles
    assert (core.command ("setProjectInfo", commandPayload ({ { "author", JsonValue ("ALPHA Production") },
                                                              { "copyright", JsonValue ("2026") },
                                                              { "notes", JsonValue ("Mixage voix") },
                                                              { "sampleRate", JsonValue ("96000") },
                                                              { "bitDepth", JsonValue ("32") },
                                                              { "startTimecode", JsonValue ("01:00:00:00") } })));
    assert (core.state.info.author == "ALPHA Production" && core.state.info.sampleRate == "96000");
    assert (core.state.info.startTimecode == "01:00:00:00");

    // --- espaces de travail réellement mémorisés, rappelés, verrouillés, supprimés
    assert (core.command ("storeWorkspace", commandPayload ({ { "name", JsonValue ("Mixage voix") },
                                                              { "barW", JsonValue (120.0) },
                                                              { "scrollLeft", JsonValue (400.0) },
                                                              { "positionBars", JsonValue (17.0) },
                                                              { "selectedTrack", JsonValue (1) } })));
    assert (core.state.workspaces.size() == 5);
    core.state.positionBars = 1.0;
    assert (core.command ("recallWorkspace", commandPayload ({ { "name", JsonValue ("Mixage voix") } })));
    assert (std::abs (core.state.positionBars - 17.0) < 1e-9);
    assert (core.state.selectedTrack == 1);
    assert (core.state.recalledWorkspace == "Mixage voix");
    assert (core.command ("setWorkspaceLock", commandPayload ({ { "name", JsonValue ("Mixage voix") }, { "locked", JsonValue (true) } })));
    assert (! core.command ("storeWorkspace", commandPayload ({ { "name", JsonValue ("Mixage voix") }, { "barW", JsonValue (30.0) } })));
    assert (core.lastError.find ("verrouillé") != std::string::npos);
    assert (! core.command ("deleteWorkspace", commandPayload ({ { "name", JsonValue ("Mixage voix") } })));
    assert (core.command ("setWorkspaceLock", commandPayload ({ { "name", JsonValue ("Mixage voix") }, { "locked", JsonValue (false) } })));
    assert (core.command ("deleteWorkspace", commandPayload ({ { "name", JsonValue ("Mixage voix") } })));
    assert (core.state.workspaces.size() == 4);

    // --- instantanés de mixage réellement mémorisés et rappelés
    core.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-2.0) } }));
    assert (core.command ("storeSnapshot", commandPayload ({ { "name", JsonValue ("Mix A") } })));
    core.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-30.0) } }));
    assert (std::abs (core.state.tracks[0].volumeDb + 30.0) < 1e-9);
    assert (core.command ("recallSnapshot", commandPayload ({ { "name", JsonValue ("Mix A") } })));
    assert (std::abs (core.state.tracks[0].volumeDb + 2.0) < 1e-9);         // niveau réellement restauré
    assert (core.command ("deleteSnapshot", commandPayload ({ { "name", JsonValue ("Mix A") } })));
    assert (core.state.snapshots.empty());
    assert (! core.command ("storeSnapshot", commandPayload ({})));          // nom requis

    // --- projets récents réellement gérés
    assert (core.command ("addRecent", commandPayload ({ { "path", JsonValue ("C:/Alpha/Demo.alphaproj") }, { "name", JsonValue ("Demo") } })));
    assert (core.command ("addRecent", commandPayload ({ { "path", JsonValue ("C:/Alpha/Mix.alphaproj") }, { "name", JsonValue ("Mix") } })));
    assert (core.state.recents.size() == 2 && core.state.recents[0].name == "Mix");
    assert (core.command ("addRecent", commandPayload ({ { "path", JsonValue ("C:/Alpha/Demo.alphaproj") }, { "name", JsonValue ("Demo") } })));
    assert (core.state.recents.size() == 2 && core.state.recents[0].name == "Demo");  // pas de doublon réel
    assert (core.command ("clearRecents", commandPayload ({})));
    assert (core.state.recents.empty());
    assert (! core.command ("addRecent", commandPayload ({})));

    // --- raccourcis clavier réellement persistés dans le projet
    assert (core.state.keyCommands.size() == ProjectState::defaultKeyCommands().size());
    assert (core.command ("setKeyCommand", commandPayload ({ { "combo", JsonValue ("F9") }, { "action", JsonValue ("cycle") } })));
    bool f9 = false;
    for (const auto& k : core.state.keyCommands) if (k.combo == "F9" && k.action == "cycle") f9 = true;
    assert (f9);
    assert (core.command ("setKeyCommand", commandPayload ({ { "combo", JsonValue ("F9") }, { "action", JsonValue ("metronome") } })));
    int f9count = 0;
    for (const auto& k : core.state.keyCommands) if (k.combo == "F9") { ++f9count; assert (k.action == "metronome"); }
    assert (f9count == 1);                                                   // réellement remplacé, pas dupliqué
    assert (core.command ("resetKeyCommands", commandPayload ({})));
    assert (core.state.keyCommands.size() == ProjectState::defaultKeyCommands().size());
    assert (! core.command ("setKeyCommand", commandPayload ({ { "combo", JsonValue ("") } })));

    // --- éditeur logique MIDI : règles réellement appliquées aux notes
    ProjectCore midi;
    midi.command ("addTrack", commandPayload ({ { "name", JsonValue ("Batterie") } }));
    JsonValue notes (JsonValue::Type::Array);
    for (int i = 0; i < 8; ++i)
    {
        JsonValue n (JsonValue::Type::Object);
        n["startBars"] = JsonValue (1.0 + i * 0.26);
        n["lenBars"] = JsonValue (0.25);
        n["pitch"] = JsonValue (36 + (i % 3) * 12);
        n["velocity"] = JsonValue (40 + i * 10);
        notes.array.push_back (n);
    }
    assert (midi.command ("setMidiNotes", commandPayload ({ { "index", JsonValue (0) }, { "notes", notes } })));
    assert (midi.state.tracks[0].midiNotes.size() == 8);
    assert (midi.command ("storeLogicalRule", commandPayload ({ { "name", JsonValue ("Vélocité fixe") },
                                                                { "ruleIndex", JsonValue (0) },   // remplace la règle par défaut
                                                                { "action", JsonValue ("setVelocity") },
                                                                { "actionValue", JsonValue (110.0) },
                                                                { "pitchMin", JsonValue (36) }, { "pitchMax", JsonValue (48) } })));
    assert (midi.state.logicalRules.size() == 1);
    assert (midi.command ("applyLogicalEdit", commandPayload ({ { "ruleIndex", JsonValue (0) } })));
    int touched = 0, unchanged = 0;
    for (const auto& n : midi.state.tracks[0].midiNotes)
    {
        if (n.pitch >= 36 && n.pitch <= 48) { assert (n.velocity == 110); ++touched; }
        else ++unchanged;
    }
    assert (touched > 0 && unchanged > 0);                                   // filtre réellement sélectif
    assert (midi.state.lastLogicalTouched == touched);
    // quantification réelle sur la grille
    assert (midi.command ("storeLogicalRule", commandPayload ({ { "name", JsonValue ("Quantize 1/16") },
                                                                { "action", JsonValue ("quantize") },
                                                                { "grid", JsonValue ("1/16") },
                                                                { "pitchMin", JsonValue (0) }, { "pitchMax", JsonValue (127) } })));
    assert (midi.command ("applyLogicalEdit", commandPayload ({ { "ruleIndex", JsonValue (1) } })));
    for (const auto& n : midi.state.tracks[0].midiNotes)
    {
        const double k = (n.startBars - 1.0) / 0.25;
        assert (std::abs (k - std::round (k)) < 1e-6);                       // réellement calé sur 1/16
    }
    // suppression réelle par règle
    assert (midi.command ("storeLogicalRule", commandPayload ({ { "name", JsonValue ("Effacer graves") },
                                                                { "action", JsonValue ("deleteNotes") },
                                                                { "pitchMin", JsonValue (0) }, { "pitchMax", JsonValue (40) } })));
    const size_t beforeDelete = midi.state.tracks[0].midiNotes.size();
    assert (midi.command ("applyLogicalEdit", commandPayload ({ { "ruleIndex", JsonValue (2) } })));
    assert (midi.state.tracks[0].midiNotes.size() < beforeDelete);
    for (const auto& n : midi.state.tracks[0].midiNotes) assert (n.pitch > 40);
    assert (! midi.command ("applyLogicalEdit", commandPayload ({ { "ruleIndex", JsonValue (99) } })));
    assert (midi.command ("deleteLogicalRule", commandPayload ({ { "ruleIndex", JsonValue (2) } })));
    assert (midi.state.logicalRules.size() == 2);

    // --- modificateurs MIDI réellement appliqués (transformation non destructive)
    ProjectCore mod;
    mod.command ("addTrack", commandPayload ({ { "name", JsonValue ("Basse") } }));
    JsonValue mn (JsonValue::Type::Array);
    JsonValue n0 (JsonValue::Type::Object);
    n0["startBars"] = JsonValue (1.0); n0["lenBars"] = JsonValue (0.5);
    n0["pitch"] = JsonValue (48); n0["velocity"] = JsonValue (80);
    mn.array.push_back (n0);
    assert (mod.command ("setMidiNotes", commandPayload ({ { "index", JsonValue (0) }, { "notes", mn } })));
    assert (mod.command ("storeMidiModifier", commandPayload ({ { "name", JsonValue ("Octave + vélocité") },
                                                                { "modifierIndex", JsonValue (0) },   // remplace le preset par défaut
                                                                { "transposeSemitones", JsonValue (12.0) },
                                                                { "velocityScale", JsonValue (0.5) },
                                                                { "velocityOffset", JsonValue (10.0) },
                                                                { "lengthScale", JsonValue (2.0) },
                                                                { "delayBars", JsonValue (0.25) } })));
    assert (mod.command ("applyMidiModifier", commandPayload ({ { "modifierIndex", JsonValue (0) }, { "trackIndex", JsonValue (0) } })));
    assert (mod.state.tracks[0].midiNotes[0].pitch == 60);
    assert (mod.state.tracks[0].midiNotes[0].velocity == 50);
    assert (std::abs (mod.state.tracks[0].midiNotes[0].lenBars - 1.0) < 1e-9);
    assert (std::abs (mod.state.tracks[0].midiNotes[0].startBars - 1.25) < 1e-9);
    assert (mod.command ("deleteMidiModifier", commandPayload ({ { "modifierIndex", JsonValue (0) } })));
    assert (! mod.command ("applyMidiModifier", commandPayload ({ { "modifierIndex", JsonValue (0) } })));

    // --- transposition réelle
    assert (mod.command ("transposeMidi", commandPayload ({ { "trackIndex", JsonValue (0) }, { "semitones", JsonValue (-5) } })));
    assert (mod.state.tracks[0].midiNotes[0].pitch == 55);
    assert (mod.state.tracks[0].transposeSemitones == -5);

    // --- retrait réel des pistes vides
    ProjectCore empty;
    empty.command ("addTrack", commandPayload ({ { "name", JsonValue ("Vide 1") } }));
    empty.command ("addTrack", commandPayload ({ { "name", JsonValue ("Vide 2") } }));
    empty.command ("addClip", commandPayload ({ { "index", JsonValue (0) }, { "clip", commandPayload ({ { "name", JsonValue ("Prise") }, { "media", JsonValue ("Media/a.wav") }, { "startBars", JsonValue (1.0) }, { "lenBars", JsonValue (2.0) } }) } }));
    assert (empty.state.tracks.size() == 2);
    assert (empty.command ("removeEmptyTracks", commandPayload ({})));
    assert (empty.state.tracks.size() == 1 && empty.state.lastRemovedEmpty == 1);
    assert (empty.state.tracks[0].name == "Vide 1");

    // --- dossiers de greffons réellement enregistrés
    assert (core.command ("addPluginFolder", commandPayload ({ { "path", JsonValue ("C:/Program Files/Common Files/VST3") } })));
    assert (core.state.pluginFolders.size() == 1);
    assert (core.command ("addPluginFolder", commandPayload ({ { "path", JsonValue ("C:/Program Files/Common Files/VST3") } })));
    assert (core.state.pluginFolders.size() == 1);                           // pas de doublon
    assert (core.command ("removePluginFolder", commandPayload ({ { "path", JsonValue ("C:/Program Files/Common Files/VST3") } })));
    assert (core.state.pluginFolders.empty());
    assert (! core.command ("removePluginFolder", commandPayload ({ { "path", JsonValue ("X") } })));

    // --- disposition d'interface réellement persistée dans le projet
    assert (core.command ("setUiLayout", commandPayload ({ { "rulerFormat", JsonValue ("timecode") },
                                                           { "snapMode", JsonValue ("magnet") },
                                                           { "nudgeMode", JsonValue ("frames") },
                                                           { "editMode", JsonValue ("range") },
                                                           { "timebase", JsonValue ("linear") },
                                                           { "showInspector", JsonValue (false) },
                                                           { "trackHeight", JsonValue (96.0) } })));
    assert (core.state.layout.rulerFormat == "timecode" && core.state.layout.timebase == "linear");
    assert (! core.state.layout.showInspector);
    assert (std::abs (core.state.tracks[0].height - 96.0) < 1e-9);           // hauteur réellement propagée
    assert (! core.command ("setUiLayout", commandPayload ({ { "rulerFormat", JsonValue ("bidule") } })));
    assert (! core.command ("setUiLayout", commandPayload ({ { "timebase", JsonValue ("bidule") } })));

    // --- persistance complète du modèle étendu (enregistrement/fermeture/réouverture)
    const std::string full = core.serialize();
    assert (full.find ("\"workspaces\"") != std::string::npos);
    assert (full.find ("\"keyCommands\"") != std::string::npos);
    assert (full.find ("\"logicalRules\"") != std::string::npos);
    assert (full.find ("\"midiModifiers\"") != std::string::npos);
    assert (full.find ("\"quickControls\"") != std::string::npos);
    assert (full.find ("\"tempoEvents\"") != std::string::npos);
    assert (full.find ("\"signatures\"") != std::string::npos);
    assert (full.find ("\"snapshots\"") != std::string::npos);
    assert (full.find ("\"info\"") != std::string::npos);
    assert (full.find ("\"layout\"") != std::string::npos);
    ProjectCore again;
    assert (again.load (full));
    assert (again.state.layout.rulerFormat == "timecode");
    assert (again.state.info.author == "ALPHA Production");
    assert (again.state.workspaces.size() == core.state.workspaces.size());
    assert (again.state.keyCommands.size() == core.state.keyCommands.size());
    assert (again.state.tracks.size() == core.state.tracks.size());
    assert (again.state.tracks[0].quickControls[0].param == "pan");
    assert (again.serialize() == core.serialize());                          // aller-retour stable

    // --- migration réelle d'un ancien projet schéma 2 vers le schéma courant
    std::string legacy = "{\"format\":\"ALPHAPROJ\",\"schema\":2,\"name\":\"Ancien\",\"bpm\":100.0,"
                         "\"tracks\":[{\"id\":\"t0\",\"name\":\"Voix\",\"volumeDb\":-4.0}],"
                         "\"buses\":[{\"name\":\"Bus A\",\"volumeDb\":0.0,\"pan\":0.0,\"mute\":false}]}";
    ProjectCore migrated;
    assert (migrated.load (legacy));
    assert (migrated.state.schema == 3);
    assert (migrated.state.tracks.size() == 1);
    assert (migrated.state.tracks[0].channelType == "audio");
    assert (migrated.state.tempoEvents.size() == 1 && std::abs (migrated.state.tempoEvents[0].bpm - 100.0) < 1e-9);
    assert (migrated.state.buses.size() == 4);                               // bus manquants réellement recréés
    assert (migrated.state.keyCommands.size() == ProjectState::defaultKeyCommands().size());
    assert (migrated.state.layout.trackHeight > 0.0);
    assert (std::abs (migrated.state.secondsAtBars (3.0) - 4.8) < 1e-9);     // tempo hérité du fichier

    // --- fermeture réelle du projet puis réouverture
    ProjectCore closeable;
    closeable.command ("addTrack", commandPayload ({ { "name", JsonValue ("Guitare") } }));
    closeable.state.path = "C:/Alpha/Guitare.alphaproj";
    assert (closeable.command ("closeProject", commandPayload ({})));
    assert (closeable.state.closed);
    assert (closeable.state.tracks.empty());
    assert (! closeable.state.recents.empty() && closeable.state.recents[0].path == "C:/Alpha/Guitare.alphaproj");
    assert (closeable.state.workspaces.size() == 4);                         // les réglages d'interface survivent
    assert (closeable.command ("newProject", commandPayload ({})));
    assert (! closeable.state.closed);

    // --- historique réel : chaque commande du modèle étendu est annulable
    ProjectCore hist;
    hist.command ("addTrack", commandPayload ({ { "name", JsonValue ("Piste") } }));
    hist.command ("setChannelType", commandPayload ({ { "index", JsonValue (0) }, { "type", JsonValue ("instrument") } }));
    hist.command ("addInsert", commandPayload ({ { "index", JsonValue (0) }, { "uid", JsonValue ("VST3|X|Y|Z") }, { "name", JsonValue ("X") } }));
    assert (hist.state.tracks[0].inserts.size() == 1);
    assert (hist.command ("undo", commandPayload ({})));
    assert (hist.state.tracks[0].inserts.empty());
    assert (hist.state.tracks[0].channelType == "instrument");
    assert (hist.command ("undo", commandPayload ({})));
    assert (hist.state.tracks[0].channelType == "audio");
    assert (hist.command ("redo", commandPayload ({})));
    assert (hist.state.tracks[0].channelType == "instrument");
    assert (hist.command ("redo", commandPayload ({})));
    assert (hist.state.tracks[0].inserts.size() == 1);
    // commande sans effet réel : aucun faux niveau d'historique
    const size_t levels = hist.history.size();
    assert (hist.command ("setChannelType", commandPayload ({ { "index", JsonValue (0) }, { "type", JsonValue ("instrument") } })));
    assert (hist.history.size() == levels);

    // --- AUDIT v6 (A121/A55) : médias réellement supprimés et renommés,
    //     avec répercussion sur les événements qui les référencent + undo.
    ProjectCore med;
    med.state = ProjectState();
    med.history.initialise (med.state, "Test médias");
    med.command ("addTrack", commandPayload ({ { "name", JsonValue ("Piste médias") } }));
    med.command ("addClip", commandPayload ({ { "trackIndex", JsonValue (0) }, { "name", JsonValue ("Prise.wav") },
                                              { "media", JsonValue ("Media/Prise.wav") }, { "startBars", JsonValue (1.0) },
                                              { "lenBars", JsonValue (4.0) } }));
    assert (med.state.tracks[0].clips.size() == 1);
    assert (med.command ("renameMedia", commandPayload ({ { "path", JsonValue ("Media/Prise.wav") },
                                                          { "newName", JsonValue ("Media/Prise-v2.wav") } })));
    assert (med.state.tracks[0].clips[0].media == "Media/Prise-v2.wav");
    assert (med.command ("setClipLength", commandPayload ({ { "trackIndex", JsonValue (0) }, { "clipIndex", JsonValue (0) },
                                                             { "lenBars", JsonValue (8.0) } })));
    assert (med.state.tracks[0].clips[0].lenBars == 8.0);
    assert (med.command ("removeMedia", commandPayload ({ { "path", JsonValue ("Media/Prise-v2.wav") } })));
    assert (med.state.tracks[0].clips.empty());
    assert (med.command ("undo", commandPayload ({})));
    assert (med.state.tracks[0].clips.size() == 1);   // suppression annulable
    assert (! med.command ("removeMedia", commandPayload ({})));   // chemin requis
    // --- échecs : aucune référence du projet ne doit être modifiée ---
    assert (! med.command ("renameMedia", commandPayload ({ { "path", JsonValue ("Media/Prise-v2.wav") },
                                                             { "newName", JsonValue ("") } })));   // newName requis
    assert (med.state.tracks[0].clips[0].media == "Media/Prise-v2.wav");   // référence intacte après échec
    assert (! med.command ("renameMedia", commandPayload ({ { "path", JsonValue ("") },
                                                             { "newName", JsonValue ("x.wav") } })));
    assert (med.state.tracks[0].clips[0].media == "Media/Prise-v2.wav");
    // removeMedia d'un chemin inconnu : les références existantes restent intactes
    assert (med.command ("removeMedia", commandPayload ({ { "path", JsonValue ("Media/Autre.wav") } })));
    assert (med.state.tracks[0].clips.size() == 1);
    assert (med.state.tracks[0].clips[0].media == "Media/Prise-v2.wav");

    std::cout << "audit v6 modèle étendu (canaux, routage, départs, inserts, Quick Controls, marqueurs,\n"
                 "  tempo, mesures, infos, espaces, instantanés, récents, raccourcis, logique MIDI,\n"
                 "  modificateurs, pistes vides, greffons, interface, migration, fermeture, historique) : PASS\n";
}


// =====================================================================
// AUDIT DE DISPONIBILITÉ (19/11) — capacités RÉELLES ajoutées au moteur :
// Control Room complète appliquée au chemin d'écoute, timecode projet validé,
// raccourcis mémorisés/retirés, événements de tempo et signatures. Chaque
// échec doit être refusé avec sa raison réelle et ne rien modifier.
// =====================================================================
static void testAuditDisponibilite()
{
    ProjectCore core;
    core.resetTo (ProjectState(), "Disponibilité");

    // --- Control Room : tous les réglages réels sont acceptés et mémorisés
    JsonValue crp (JsonValue::Type::Object);
    crp["monitorDb"] = JsonValue (-6.0);
    crp["dimDb"] = JsonValue (-30.0);
    crp["talkDb"] = JsonValue (-9.0);
    crp["monADb"] = JsonValue (-3.0);
    crp["monBDb"] = JsonValue (-8.0);
    crp["monCDb"] = JsonValue (-5.0);
    crp["phonesDb"] = JsonValue (-14.0);
    crp["activeMonitor"] = JsonValue ("B");
    crp["talkback"] = JsonValue (true);
    crp["listen"] = JsonValue (true);
    crp["mono"] = JsonValue (true);
    crp["dim"] = JsonValue (true);
    crp["exclusiveMonitor"] = JsonValue (false);
    assert (core.command ("setControlRoom", crp));
    assert (core.state.controlRoom.activeMonitor == "B");
    assert (std::abs (core.state.controlRoom.dimDb + 30.0) < 1e-9);
    assert (std::abs (core.state.controlRoom.talkDb + 9.0) < 1e-9);
    assert (std::abs (core.state.controlRoom.monCDb + 5.0) < 1e-9);
    assert (std::abs (core.state.controlRoom.phonesDb + 14.0) < 1e-9);
    assert (core.state.controlRoom.talkback && core.state.controlRoom.listen);
    assert (core.state.controlRoom.mono && core.state.controlRoom.dim);
    assert (! core.state.controlRoom.exclusiveMonitor);

    // --- bornes réelles : aucune valeur hors limites ne passe
    JsonValue dimHigh (JsonValue::Type::Object); dimHigh["dimDb"] = JsonValue (12.0);
    assert (core.command ("setControlRoom", dimHigh));
    assert (std::abs (core.state.controlRoom.dimDb) < 1e-9);              // plafonné à 0 dB
    JsonValue monLow (JsonValue::Type::Object); monLow["monitorDb"] = JsonValue (-999.0);
    assert (core.command ("setControlRoom", monLow));
    assert (std::abs (core.state.controlRoom.monitorDb + 60.0) < 1e-9);    // borné à −60 dB

    // --- chemin d'écoute inconnu : refus réel, état inchangé
    JsonValue badMon (JsonValue::Type::Object); badMon["activeMonitor"] = JsonValue ("Z");
    assert (! core.command ("setControlRoom", badMon));
    assert (core.state.controlRoom.activeMonitor == "B");
    assert (core.lastError.find ("inconnu") != std::string::npos);

    // --- persistance réelle aller-retour (projet .alphaproj)
    const auto round = stateFromJson (stateToJson (core.state));
    assert (round.controlRoom.activeMonitor == "B");
    assert (std::abs (round.controlRoom.talkDb + 9.0) < 1e-9);
    assert (std::abs (round.controlRoom.monCDb + 5.0) < 1e-9);
    assert (round.controlRoom.listen && round.controlRoom.talkback);

    // --- timecode projet réel : format validé, images bornées par la cadence
    JsonValue tc (JsonValue::Type::Object);
    tc["startTimecode"] = JsonValue ("01:02:03:12");
    tc["timecodeFps"] = JsonValue (24.0);
    assert (core.command ("setTimecode", tc));
    assert (core.state.info.startTimecode == "01:02:03:12");
    assert (core.state.info.timecodeFrames == 12);
    assert (std::abs (core.state.info.timecodeFps - 24.0) < 1e-9);
    JsonValue tcCourt (JsonValue::Type::Object); tcCourt["startTimecode"] = JsonValue ("12:34");
    assert (! core.command ("setTimecode", tcCourt));
    assert (core.state.info.startTimecode == "01:02:03:12");               // inchangé après échec
    JsonValue tcHeure (JsonValue::Type::Object); tcHeure["startTimecode"] = JsonValue ("25:00:00:00");
    assert (! core.command ("setTimecode", tcHeure));
    JsonValue tcImages (JsonValue::Type::Object);
    tcImages["startTimecode"] = JsonValue ("00:00:00:40");
    tcImages["timecodeFps"] = JsonValue (25.0);
    assert (! core.command ("setTimecode", tcImages));
    assert (core.state.info.startTimecode == "01:02:03:12");
    assert (core.lastError.find ("incompatibles") != std::string::npos);

    // --- raccourcis réels : affectation mémorisée, retrait réel, refus honnête
    JsonValue kc (JsonValue::Type::Object);
    kc["combo"] = JsonValue ("Ctrl+Maj+T");
    kc["action"] = JsonValue ("tempo");
    assert (core.command ("setKeyCommand", kc));
    bool found = false;
    for (const auto& k : core.state.keyCommands) if (k.combo == "Ctrl+Maj+T" && k.action == "tempo") found = true;
    assert (found);
    JsonValue kcDel (JsonValue::Type::Object); kcDel["combo"] = JsonValue ("Ctrl+Maj+T");
    assert (core.command ("removeKeyCommand", kcDel));
    found = false;
    for (const auto& k : core.state.keyCommands) if (k.combo == "Ctrl+Maj+T") found = true;
    assert (! found);
    assert (! core.command ("removeKeyCommand", kcDel));                   // déjà retiré
    assert (core.lastError.find ("Aucun raccourci") != std::string::npos);
    JsonValue kcVide (JsonValue::Type::Object);
    kcVide["combo"] = JsonValue ("");
    kcVide["action"] = JsonValue ("tempo");
    assert (! core.command ("setKeyCommand", kcVide));
    assert (core.command ("resetKeyCommands", JsonValue (JsonValue::Type::Object)));
    assert (! core.state.keyCommands.empty());                             // jeu par défaut réel

    // --- tempo : événements réels, carte de tempo réellement lue par le noyau
    JsonValue t9 (JsonValue::Type::Object); t9["bars"] = JsonValue (9.0); t9["bpm"] = JsonValue (140.0);
    assert (core.command ("addTempoEvent", t9));
    assert (std::abs (core.state.bpmAt (10.0) - 140.0) < 1e-9);
    JsonValue t1 (JsonValue::Type::Object); t1["bars"] = JsonValue (1.0); t1["bpm"] = JsonValue (100.0);
    assert (core.command ("addTempoEvent", t1));
    assert (std::abs (core.state.bpm - 100.0) < 1e-9);                     // tempo du projet mis à jour
    JsonValue d9 (JsonValue::Type::Object); d9["bars"] = JsonValue (9.0);
    assert (core.command ("removeTempoEvent", d9));
    assert (std::abs (core.state.bpmAt (10.0) - 100.0) < 1e-9);
    JsonValue d1 (JsonValue::Type::Object); d1["bars"] = JsonValue (1.0);
    assert (! core.command ("removeTempoEvent", d1));                      // le projet garde un tempo
    assert (core.lastError.find ("conserver un tempo") != std::string::npos);

    // --- signature réelle (utilisée par le Beat Calculator)
    JsonValue sig (JsonValue::Type::Object);
    sig["bars"] = JsonValue (5.0); sig["numerator"] = JsonValue (7); sig["denominator"] = JsonValue (8);
    assert (core.command ("addSignature", sig));
    JsonValue sigBad (JsonValue::Type::Object);
    sigBad["bars"] = JsonValue (6.0); sigBad["numerator"] = JsonValue (4); sigBad["denominator"] = JsonValue (3);
    assert (! core.command ("addSignature", sigBad));
    assert (core.lastError.find ("puissance de 2") != std::string::npos);

    std::cout << "audit de disponibilité (Control Room réelle, timecode validé, raccourcis mémorisés,\n"
                 "  tempo et signatures réels, échecs refusés sans effet) : PASS\n";
}

static void testSyncC1C3()
{
    /* C1/C3 — replaceState est une vue PARTIELLE : toute section absente du
       document d'interface doit conserver la valeur du modèle. */
    ProjectCore core;
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Piste A") } })));
    assert (core.command ("setKeyCommand", commandPayload ({ { "combo", JsonValue ("Ctrl+Maj+K") }, { "action", JsonValue ("mixer") }, { "replaceExisting", JsonValue (true) } })));
    assert (core.command ("addTempoEvent", commandPayload ({ { "bars", JsonValue (9.0) }, { "bpm", JsonValue (140.0) } })));
    assert (core.command ("addSignature", commandPayload ({ { "bars", JsonValue (5.0) }, { "numerator", JsonValue (7.0) }, { "denominator", JsonValue (8.0) } })));
    assert (core.command ("setTimecode", commandPayload ({ { "startTimecode", JsonValue ("01:00:00:00") }, { "timecodeFps", JsonValue (24.0) } })));
    assert (core.command ("storeWorkspace", commandPayload ({ { "name", JsonValue ("Mix soir") } })));
    assert (core.command ("addPluginFolder", commandPayload ({ { "path", JsonValue ("D:/VST3") } })));
    assert (core.command ("setChannelType", commandPayload ({ { "index", JsonValue (0) }, { "type", JsonValue ("instrument") } })));
    assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "midiChannel", JsonValue (7.0) } })));
    assert (core.command ("setRecordingOptions", commandPayload ({ { "punchEnabled", JsonValue (true) }, { "punchInBars", JsonValue (5.0) }, { "punchOutBars", JsonValue (13.0) } })));

    alpha::InsertState ins;
    ins.uid = "999"; ins.name = "Comp X"; ins.format = "VST3";
    ins.file = "D:/VST3/comp.vst3"; ins.stateBase64 = "QUJD"; ins.bypassed = true;
    core.state.tracks[0].inserts.push_back (ins);
    alpha::SendState snd; snd.bus = 2; snd.db = -6.0;
    core.state.tracks[0].sends.push_back (snd);
    core.state.tracks[0].height = 123.0;
    core.state.tracks[0].frozen = true;
    core.state.tracks[0].quickControls[0].assigned = true;
    core.state.tracks[0].quickControls[0].label = "Gain";

    /* Payload partiel construit comme l'ancien pont : uniquement les sections
       d'interface, sans keyCommands/tempoEvents/inserts/sends/etc. */
    JsonValue st (JsonValue::Type::Object);
    st["format"] = JsonValue ("ALPHAPROJ");
    st["name"] = JsonValue ("Nom UI");
    st["bpm"] = JsonValue (122.0);
    JsonValue tr (JsonValue::Type::Array);
    JsonValue t0 (JsonValue::Type::Object);
    t0["name"] = JsonValue ("Piste A renommée UI");
    t0["volumeDb"] = JsonValue (-3.0);
    t0["mute"] = JsonValue (true);
    JsonValue clips (JsonValue::Type::Array);
    t0["clips"] = clips;
    tr.array.push_back (t0);
    st["tracks"] = tr;
    JsonValue partial (JsonValue::Type::Object);
    partial["state"] = st;
    assert (core.command ("replaceState", partial));

    /* Ce que l'interface a transmis est appliqué… */
    assert (core.state.name == "Nom UI");
    assert (std::abs (core.state.bpm - 122.0) < 1e-12);
    assert (core.state.tracks.size() == 1);
    assert (core.state.tracks[0].name == "Piste A renommée UI");
    assert (std::abs (core.state.tracks[0].volumeDb + 3.0) < 1e-12);
    assert (core.state.tracks[0].mute);

    /* …et TOUT le reste du modèle est préservé (C1). */
    bool foundKey = false;
    for (const auto& k : core.state.keyCommands)
        if (k.combo == "Ctrl+Maj+K" && k.action == "mixer") foundKey = true;
    assert (foundKey);
    bool foundTempo = false;
    for (const auto& e : core.state.tempoEvents)
        if (std::abs (e.bars - 9.0) < 1e-12 && std::abs (e.bpm - 140.0) < 1e-12) foundTempo = true;
    assert (foundTempo);
    bool foundSig = false;
    for (const auto& g : core.state.signatures)
        if (g.numerator == 7 && g.denominator == 8) foundSig = true;
    assert (foundSig);
    assert (core.state.info.startTimecode == "01:00:00:00");
    assert (std::abs (core.state.info.timecodeFps - 24.0) < 1e-12);
    bool foundWs = false;
    for (const auto& w : core.state.workspaces) if (w.name == "Mix soir") foundWs = true;
    assert (foundWs);
    assert (core.state.pluginFolders.size() == 1 && core.state.pluginFolders[0] == "D:/VST3");
    assert (core.state.punchEnabled && std::abs (core.state.punchInBars - 5.0) < 1e-12
            && std::abs (core.state.punchOutBars - 13.0) < 1e-12);
    assert (core.state.tracks[0].inserts.size() == 1);
    assert (core.state.tracks[0].inserts[0].uid == "999");
    assert (core.state.tracks[0].inserts[0].stateBase64 == "QUJD");
    assert (core.state.tracks[0].inserts[0].bypassed);
    assert (core.state.tracks[0].sends.size() == 1 && core.state.tracks[0].sends[0].bus == 2);
    assert (core.state.tracks[0].quickControls[0].assigned);
    assert (core.state.tracks[0].channelType == "instrument");
    assert (core.state.tracks[0].midiChannel == 7);
    assert (std::abs (core.state.tracks[0].height - 123.0) < 1e-12);
    assert (core.state.tracks[0].frozen);

    /* Une clé PRÉSENTE mais vide reste une intention réelle : clips vidés. */
    assert (core.state.tracks[0].clips.empty());

    /* C2 — replaceState sans effet : ni niveau d'historique, ni dirty. */
    core.markSaved();
    const size_t histBefore = core.history.size();
    JsonValue full (JsonValue::Type::Object);
    full["state"] = stateToJson (core.state);
    assert (core.command ("replaceState", full));
    assert (core.history.size() == histBefore);
    assert (! core.dirty);

    /* Round-trip .alphaproj complet : inserts, timecode, raccourcis survivent. */
    ProjectCore loaded;
    assert (loaded.load (core.serialize()));
    assert (loaded.state.tracks[0].inserts.size() == 1);
    assert (loaded.state.tracks[0].inserts[0].stateBase64 == "QUJD");
    assert (loaded.state.tracks[0].sends.size() == 1);
    assert (loaded.state.info.startTimecode == "01:00:00:00");
    bool loadedKey = false;
    for (const auto& k : loaded.state.keyCommands) if (k.combo == "Ctrl+Maj+K") loadedKey = true;
    assert (loadedKey);
    std::cout << "sync C1/C2/C3 : replaceState fusionnant, sans effet, round-trip complet : PASS\n";
}

/* ============================================================ cycle 2 ======
   C4 (marqueurs : ids de session, ciblage fiable), C6 (raccourcis sans
   doublon), C8 (cohérence BPM / carte de tempo / tempo fixe choisi) et
   demande 6 (bascules de transport réellement mémorisées et validées). */
static void testCycle2C4C8Transport()
{
    /* ---- C4 — ids de session des marqueurs ---- */
    ProjectCore core;
    assert (core.state.markers.size() == 8);
    for (const auto& m : core.state.markers) assert (! m.id.empty());
    const std::string idIntro = core.state.markers[0].id;

    // addMarker trie par mesure : les ids restent attachés aux bons marqueurs.
    assert (core.command ("addMarker", commandPayload ({ { "bars", JsonValue (5.0) }, { "name", JsonValue ("Pont") } })));
    assert (core.state.markers.size() == 9);
    assert (core.state.markers[1].name == "Pont");
    assert (core.state.markers[0].id == idIntro);
    const std::string idPont = core.state.markers[1].id;
    assert (idPont != idIntro);

    // removeMarker par id : l'id gagne sur un index erroné (R2).
    assert (core.command ("removeMarker", commandPayload ({ { "id", JsonValue (idPont) }, { "markerIndex", JsonValue (0) } })));
    assert (core.state.markers.size() == 8);
    for (const auto& m : core.state.markers) assert (m.id != idPont);
    assert (core.state.markers[0].id == idIntro);

    // renameMarker par id.
    assert (core.command ("renameMarker", commandPayload ({ { "id", JsonValue (idIntro) }, { "name", JsonValue ("Ouverture") } })));
    assert (core.state.markers[0].name == "Ouverture");

    // Undo réel : le marqueur supprimé revient avec son id (pas de collision).
    assert (core.command ("undo", commandPayload ({})));   // annule renameMarker
    assert (core.state.markers[0].name == "Intro");
    assert (core.command ("undo", commandPayload ({})));   // annule removeMarker
    assert (core.state.markers.size() == 9);
    bool pontRevient = false;
    for (const auto& m : core.state.markers) if (m.id == idPont && m.name == "Pont") pontRevient = true;
    assert (pontRevient);
    assert (core.command ("redo", commandPayload ({})));
    assert (core.command ("redo", commandPayload ({})));
    assert (core.state.markers.size() == 8);
    assert (core.state.markers[0].name == "Ouverture");

    // Ciblage bars+nom sans id (chemin des fenêtres qui n'ont pas l'id).
    assert (core.command ("removeMarker", commandPayload ({ { "bars", JsonValue (9.0) }, { "name", JsonValue ("Couplet 1") } })));
    for (const auto& m : core.state.markers) assert (m.name != "Couplet 1");

    // id inconnu → échec réel, aucune suppression accidentelle.
    const size_t avant = core.state.markers.size();
    assert (! core.command ("removeMarker", commandPayload ({ { "id", JsonValue ("m999") } })));
    assert (core.state.markers.size() == avant);
    assert (! core.lastError.empty());

    // setMarkers (markersFromSilences, chargement) : ids attribués et uniques.
    JsonValue liste (JsonValue::Type::Object);
    JsonValue arr (JsonValue::Type::Array);
    for (int i = 0; i < 3; ++i)
    {
        JsonValue e (JsonValue::Type::Object);
        e["bars"] = JsonValue (1.0 + 8.0 * (double) i);
        e["name"] = JsonValue ("Silence " + std::to_string (i + 1));
        arr.array.push_back (e);
    }
    liste["markers"] = arr;
    assert (core.command ("setMarkers", liste));
    assert (core.state.markers.size() == 3);
    for (size_t i = 0; i < core.state.markers.size(); ++i)
    {
        assert (! core.state.markers[i].id.empty());
        for (size_t k = i + 1; k < core.state.markers.size(); ++k)
            assert (core.state.markers[i].id != core.state.markers[k].id);
    }

    // Les ids survivent au round-trip .alphaproj.
    {
        ProjectCore reload;
        assert (reload.load (core.serialize()));
        assert (reload.state.markers.size() == core.state.markers.size());
        for (size_t i = 0; i < reload.state.markers.size(); ++i)
            assert (reload.state.markers[i].id == core.state.markers[i].id);
    }

    /* ---- C6 — raccourcis réels sans doublon ---- */
    assert (core.command ("setKeyCommand", commandPayload ({ { "combo", JsonValue ("Ctrl+Shift+K") }, { "action", JsonValue ("mixer") }, { "replaceExisting", JsonValue (true) } })));
    assert (core.command ("setKeyCommand", commandPayload ({ { "combo", JsonValue ("Ctrl+Shift+K") }, { "action", JsonValue ("automation") }, { "replaceExisting", JsonValue (true) } })));
    int vus = 0;
    for (const auto& k : core.state.keyCommands) if (k.combo == "Ctrl+Shift+K") { ++vus; assert (k.action == "automation"); }
    assert (vus == 1);
    assert (core.command ("removeKeyCommand", commandPayload ({ { "combo", JsonValue ("Ctrl+Shift+K") } })));
    vus = 0;
    for (const auto& k : core.state.keyCommands) if (k.combo == "Ctrl+Shift+K") ++vus;
    assert (vus == 0);
    assert (core.command ("resetKeyCommands", commandPayload ({})));
    assert (core.state.keyCommands.size() == ProjectState::defaultKeyCommands().size());
    assert (core.state.keyCommands[0].combo == "Space" && core.state.keyCommands[0].action == "play");

    /* ---- C8 — cohérence BPM / carte de tempo ---- */
    assert (core.command ("setTempo", commandPayload ({ { "bpm", JsonValue (140.0) } })));
    assert (core.state.bpm == 140.0);
    assert (core.state.tempoEvents.size() == 1);
    assert (core.state.tempoEvents[0].bpm == 140.0);
    assert (core.state.bpmAt (50.0) == 140.0);          // la barre de transport et le noyau disent la même chose
    assert (core.state.fixedTempo == 140.0);

    // setFixedTempo utilise la valeur CHOISIE (plus de 120 en dur).
    assert (core.command ("setFixedTempo", commandPayload ({ { "tempo", JsonValue (93.5) } })));
    assert (core.state.tempoMode == "fixed");
    assert (core.state.fixedTempo == 93.5);
    assert (core.state.bpm == 93.5);
    assert (core.state.bpmAt (1.0) == 93.5);
    // Absent ou hors limites → échec réel sans modification.
    assert (! core.command ("setFixedTempo", commandPayload ({ { "enabled", JsonValue (true) } })));
    assert (! core.command ("setFixedTempo", commandPayload ({ { "tempo", JsonValue (500.0) } })));
    assert (core.state.bpm == 93.5);

    // Mode piste : la carte de tempo pilote bpmAt ; mode invalide refusé.
    assert (core.command ("addTempoEvent", commandPayload ({ { "bars", JsonValue (9.0) }, { "bpm", JsonValue (180.0) } })));
    assert (core.command ("setTempoMode", commandPayload ({ { "mode", JsonValue ("track") } })));
    assert (core.state.tempoMode == "track");
    assert (core.state.bpmAt (1.0) == 93.5);
    assert (core.state.bpmAt (9.0) == 180.0);
    assert (! core.command ("setTempoMode", commandPayload ({ { "mode", JsonValue ("libre") } })));
    assert (core.state.tempoMode == "track");

    /* ---- demande 6 — bascules de transport réelles et validées ---- */
    assert (core.state.autoRead);                        // AutoR activé par défaut (comme Cubase)
    assert (core.command ("setAutoRead", commandPayload ({ { "enabled", JsonValue (false) } })));
    assert (! core.state.autoRead);
    assert (! core.command ("setAutoRead", commandPayload ({})));   // 'enabled' requis
    assert (core.command ("setAutoWrite", commandPayload ({ { "enabled", JsonValue (true) } })));
    assert (core.state.autoWrite);
    assert (core.command ("setKeepVisible", commandPayload ({ { "enabled", JsonValue (true) } })));
    assert (core.state.keepVisible);
    assert (core.command ("setAutoQuantize", commandPayload ({ { "enabled", JsonValue (true) }, { "grid", JsonValue ("1/32") } })));
    assert (core.state.autoQuantize && core.state.autoQuantizeGrid == "1/32");
    assert (! core.command ("setAutoQuantize", commandPayload ({ { "enabled", JsonValue (true) }, { "grid", JsonValue ("1/7") } })));
    assert (core.state.autoQuantizeGrid == "1/32");
    assert (core.command ("setRecMode", commandPayload ({ { "mode", JsonValue ("Prises") } })));
    assert (core.state.recMode == "Prises");
    assert (! core.command ("setRecMode", commandPayload ({ { "mode", JsonValue ("Superposer") } })));
    assert (core.state.recMode == "Prises");

    // Punch In/Out indépendants ; punchEnabled = « un des deux au moins ».
    assert (core.command ("setRecordingOptions", commandPayload ({ { "punchInEnabled", JsonValue (true) } })));
    assert (core.state.punchInEnabled && ! core.state.punchOutEnabled);
    assert (core.state.punchEnabled);
    assert (core.command ("setRecordingOptions", commandPayload ({ { "punchInEnabled", JsonValue (false) } })));
    assert (! core.state.punchEnabled);
    // Legacy : punchEnabled seul arme les deux points.
    assert (core.command ("setRecordingOptions", commandPayload ({ { "punchEnabled", JsonValue (true) } })));
    assert (core.state.punchInEnabled && core.state.punchOutEnabled);

    /* ---- persistance et fusion C1 des nouveaux champs ---- */
    {
        ProjectCore reload;
        assert (reload.load (core.serialize()));
        assert (reload.state.recMode == "Prises");
        assert (reload.state.autoWrite);
        assert (! reload.state.autoRead);
        assert (reload.state.keepVisible);
        assert (reload.state.autoQuantize && reload.state.autoQuantizeGrid == "1/32");
        assert (reload.state.tempoMode == "track");
        assert (reload.state.fixedTempo == 93.5);
        assert (reload.state.punchInEnabled && reload.state.punchOutEnabled);
    }
    JsonValue uiDoc (JsonValue::Type::Object);
    JsonValue st (JsonValue::Type::Object);
    st["bpm"] = JsonValue (120.0);
    st["tracks"] = JsonValue (JsonValue::Type::Array);
    uiDoc["state"] = st;
    assert (core.command ("replaceState", uiDoc));
    assert (core.state.recMode == "Prises");             // clés absentes → conservées (C1)
    assert (core.state.tempoMode == "track");
    assert (! core.state.autoRead);
    assert (core.state.fixedTempo == 93.5);
    st["recMode"] = JsonValue ("Conserver");             // clé présente → intention réelle
    uiDoc["state"] = st;                                 // JsonValue copie : réaffecter
    assert (core.command ("replaceState", uiDoc));
    assert (core.state.recMode == "Conserver");
    assert (core.state.tempoMode == "track");

    std::cout << "cycle 2 (C4/C6/C8/transport) : ids marqueurs fiables, raccourcis sans doublon,\n"
                 "  tempo cohérent, bascules transport réelles et validées : PASS\n";
}


/* ==================================================================
   POINT 1 — architecture des pistes et des canaux (modèle) :
   ids uniques après suppressions/duplications, types de canaux réels,
   mono/phase, départs pré/post-fader avec cible FX/Groupe validée,
   persistance .alphaproj complète et fusion C1 des nouveaux champs.
   ================================================================== */
static void testPoint1TracksAndChannels()
{
    ProjectCore core;

    // ---- 1. ids uniques : suppressions + duplications en cascade ----
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("B") } })));
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("C") } })));
    const std::string idA = core.state.tracks[0].id, idC = core.state.tracks[2].id;
    assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (1) } })));   // taille retombe à 2
    assert (core.command ("duplicateTrack", commandPayload ({ { "index", JsonValue (0) } }))); // avant : id = "native_2" = collision avec C ?
    assert (core.command ("duplicateTrack", commandPayload ({ { "index", JsonValue (0) } })));
    assert (core.state.tracks.size() == 4);
    {   // aucun id dupliqué, même après suppressions/duplications répétées
        std::vector<std::string> ids;
        for (const auto& t : core.state.tracks) ids.push_back (t.id);
        std::sort (ids.begin(), ids.end());
        assert (std::unique (ids.begin(), ids.end()) == ids.end());
        assert (std::find (ids.begin(), ids.end(), idA) != ids.end());
        assert (std::find (ids.begin(), ids.end(), idC) != ids.end());
    }
    // les clips dupliqués ne partagent plus leurs ids avec l'original
    assert (core.command ("addClip", commandPayload ({ { "trackIndex", JsonValue (0) }, { "name", JsonValue ("Prise.wav") },
                                                       { "media", JsonValue ("Media/Prise.wav") }, { "startBars", JsonValue (1.0) }, { "lenBars", JsonValue (2.0) } })));
    const std::string clipId = core.state.tracks[0].clips[0].id;
    assert (! clipId.empty());
    assert (core.command ("duplicateTrack", commandPayload ({ { "index", JsonValue (0) } })));
    assert (core.state.tracks.size() == 5);
    assert (core.state.tracks[1].clips.size() == 1);
    assert (core.state.tracks[1].clips[0].id != clipId);            // id de clip unique
    assert (core.state.tracks[1].id != core.state.tracks[0].id);    // id de piste unique

    // ---- 2. types de canaux réels (audio/midi/instrument/group/fx) ----
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("GRP") }, { "channelType", JsonValue ("group") } })));
    const int grp = (int) core.state.tracks.size() - 1;
    assert (core.state.tracks[(size_t) grp].channelType == "group");
    assert (! core.state.tracks[(size_t) grp].instrument);
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("RVB") }, { "channelType", JsonValue ("fx") } })));
    const int fx = (int) core.state.tracks.size() - 1;
    assert (core.state.tracks[(size_t) fx].channelType == "fx");
    // conversion group/fx : clips réellement retirés, armement désactivé
    assert (core.command ("addClip", commandPayload ({ { "trackIndex", JsonValue (grp) }, { "name", JsonValue ("X.wav") },
                                                       { "media", JsonValue ("Media/X.wav") }, { "startBars", JsonValue (1.0) }, { "lenBars", JsonValue (1.0) } })));
    assert (core.state.tracks[(size_t) grp].clips.size() == 1);
    assert (core.command ("setChannelType", commandPayload ({ { "index", JsonValue (grp) }, { "type", JsonValue ("group") } })));
    assert (core.state.tracks[(size_t) grp].clips.empty());          // un groupe ne porte pas de clips
    assert (! core.state.tracks[(size_t) grp].arm);
    // POINT 1 (finalisation) : les 11 types réels sont acceptés par le modèle ;
    // les types « voie » (folder/marker/tempo/arrange/ruler/video/automation)
    // gardent leur identité complète mais ne sont JAMAIS injectés comme canaux
    // audio par le moteur (armement désactivé, départs retirés).
    assert (core.command ("setChannelType", commandPayload ({ { "index", JsonValue (grp) }, { "type", JsonValue ("video") } })));
    assert (core.state.tracks[(size_t) grp].channelType == "video");
    assert (! core.state.tracks[(size_t) grp].arm);
    assert (core.state.tracks[(size_t) grp].sends.empty());
    assert (core.command ("setChannelType", commandPayload ({ { "index", JsonValue (grp) }, { "type", JsonValue ("group") } })));
    assert (core.state.tracks[(size_t) grp].channelType == "group");
    // type vraiment inconnu refusé sans effet
    assert (! core.command ("setChannelType", commandPayload ({ { "index", JsonValue (grp) }, { "type", JsonValue ("sfx") } })));
    assert (core.state.tracks[(size_t) grp].channelType == "group");

    // ---- 3. mono + inversion de phase : propriétés de canal réelles ----
    assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("mono") }, { "value", JsonValue (true) } })));
    assert (core.state.tracks[0].mono);
    assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("phaseInvert") }, { "value", JsonValue (true) } })));
    assert (core.state.tracks[0].phaseInvert);
    assert (core.command ("setBus", commandPayload ({ { "index", JsonValue (1) }, { "field", JsonValue ("mono") }, { "value", JsonValue (true) } })));
    assert (core.state.buses[1].mono);
    assert (! core.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("inconnu") }, { "value", JsonValue (1.0) } })));

    // ---- 4. départs pré/post-fader avec cible réelle (bus OU piste FX/Groupe) ----
    assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "bus", JsonValue (1) }, { "db", JsonValue (-6.0) },
                                                       { "preFader", JsonValue (true) }, { "enabled", JsonValue (true) } })));
    assert (core.state.tracks[0].sends.size() == 1);
    assert (core.state.tracks[0].sends[0].preFader);
    assert (core.state.tracks[0].sends[0].targetTrack == -1);
    assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetTrack", JsonValue (fx) }, { "db", JsonValue (-12.0) } })));
    assert (core.state.tracks[0].sends.size() == 2);
    assert (core.state.tracks[0].sends[1].targetTrack == fx);
    // cible invalide (piste audio) refusée sans effet
    assert (! core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetTrack", JsonValue (0) } })));
    assert (core.state.tracks[0].sends.size() == 2);
    // pré → post, niveau, activation, cible modifiables
    assert (core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) }, { "field", JsonValue ("preFader") }, { "value", JsonValue (false) } })));
    assert (! core.state.tracks[0].sends[0].preFader);
    assert (core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) }, { "db", JsonValue (-3.5) }, { "enabled", JsonValue (false) } })));
    assert (std::abs (core.state.tracks[0].sends[0].db + 3.5) < 1e-9);
    assert (! core.state.tracks[0].sends[0].enabled);
    assert (! core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) }, { "field", JsonValue ("targetTrack") }, { "value", JsonValue (1.0) } })));  // piste 1 = audio → refusé
    assert (core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) }, { "field", JsonValue ("targetTrack") }, { "value", JsonValue ((double) fx) } })));
    assert (core.state.tracks[0].sends[0].targetTrack == fx);
    assert (core.command ("removeSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (1) } })));
    assert (core.state.tracks[0].sends.size() == 1);

    // ---- 5. persistance .alphaproj complète des nouveaux champs ----
    {
        ProjectCore reload;
        assert (reload.load (core.serialize()));
        assert (reload.state.tracks.size() == core.state.tracks.size());
        assert (reload.state.tracks[0].mono);
        assert (reload.state.tracks[0].phaseInvert);
        assert (reload.state.tracks[(size_t) grp].channelType == "group");
        assert (reload.state.tracks[(size_t) fx].channelType == "fx");
        assert (reload.state.buses[1].mono);
        assert (reload.state.tracks[0].sends.size() == 1);
        assert (reload.state.tracks[0].sends[0].targetTrack == fx);
        assert (! reload.state.tracks[0].sends[0].preFader);
        std::vector<std::string> ids;
        for (const auto& t : reload.state.tracks) ids.push_back (t.id);
        std::sort (ids.begin(), ids.end());
        assert (std::unique (ids.begin(), ids.end()) == ids.end());   // ids conservés et uniques
    }

    // ---- 6. fusion C1 : clés absentes conservées, clés présentes appliquées ----
    {
        JsonValue uiDoc (JsonValue::Type::Object);
        JsonValue st (JsonValue::Type::Object);
        JsonValue tracks (JsonValue::Type::Array);
        JsonValue t0 (JsonValue::Type::Object);
        t0["mono"] = JsonValue (false);          // intention réelle : repasser en stéréo
        tracks.array.push_back (t0);             // piste 1+ : aucune clé → tout conservé
        st["tracks"] = tracks;
        uiDoc["state"] = st;
        assert (core.command ("replaceState", uiDoc));
        assert (! core.state.tracks[0].mono);                 // clé présente → appliquée
        assert (core.state.tracks[0].phaseInvert);            // clé absente → conservée
        assert (core.state.tracks[0].sends.size() == 1);      // départs conservés
        assert (core.state.tracks[(size_t) fx].channelType == "fx");
    }

    std::cout << "point 1 (pistes/canaux) : ids uniques après suppressions+duplications, types réels,\n"
                 "  mono/phase, départs pré/post-fader avec cible FX validée, persistance et fusion : PASS\n";
}

// POINT 1 (finalisation) : références inter-pistes par ID STABLE, routage
// validé (existence, type, boucles), appartenance dossier, migration des
// anciens projets, round-trip exact. Aucune déclaration par simple présence
// de code : chaque comportement est exercé via les commandes réelles.
static void testPoint1FinalStableRouting()
{
    using namespace alpha;
    ProjectCore core;

    // piste audio A, groupes G1/G2, effet F, dossier D
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("G1") }, { "channelType", JsonValue ("group") } })));
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("G2") }, { "channelType", JsonValue ("group") } })));
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("F") }, { "channelType", JsonValue ("fx") } })));
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("D") }, { "channelType", JsonValue ("folder") } })));
    const std::string idA = core.state.tracks[0].id;
    const std::string idG1 = core.state.tracks[1].id;
    const std::string idG2 = core.state.tracks[2].id;
    const std::string idF = core.state.tracks[3].id;
    const std::string idD = core.state.tracks[4].id;

    // ---- routage par ID : validations réelles ----
    assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue ("native_999") } })));  // inexistante
    assert (core.state.tracks[0].outputTrackId.empty());
    assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idA) } })));           // auto-référence
    assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idD) } })));           // dossier ≠ sommation
    assert (core.state.tracks[0].outputTrackId.empty());
    assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idG1) } })));
    assert (core.state.tracks[0].outputTrackId == idG1);
    assert (core.state.tracks[0].outputDevice == "G1");     // libellé cohérent

    // boucle refusée : G1 -> A interdit car A -> G1 existe déjà ? (A n'est pas
    // sommation : refus par type) ; vraie boucle G1 -> G2 puis G2 -> G1.
    assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (1) }, { "outputTrackId", JsonValue (idG2) } })));
    assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (2) }, { "outputTrackId", JsonValue (idG1) } })));
    assert (core.state.tracks[2].outputTrackId.empty());    // refus SANS effet
    assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (1) }, { "outputTrackId", JsonValue (idG1) } })));          // G1 -> G1

    // ---- appartenance dossier validée ----
    assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "parent", JsonValue (idG1) } })));   // parent non-dossier
    assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (4) }, { "parent", JsonValue (idD) } })));    // soi-même
    assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "parent", JsonValue (idD) } })));
    assert (core.state.tracks[0].parent == idD);

    // ---- départ vers FX par ID + référence stable après SUPPRESSION ----
    assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetId", JsonValue (idF) }, { "db", JsonValue (-6.0) } })));
    assert (core.state.tracks[0].sends.size() == 1);
    assert (core.state.tracks[0].sends[0].targetId == idF);
    assert (core.state.tracks[0].sends[0].targetTrack == 3);
    // suppression de G2 (indice 2) : les indices de F et D décalent,
    // mais les références PAR ID doivent suivre sans se corrompre.
    assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (2) } })));
    assert (core.state.tracks.size() == 4);
    const int newIdxF = core.state.trackIndexById (idF);
    assert (newIdxF == 2);                                   // F a bien décalé
    assert (core.state.tracks[0].outputTrackId == idG1);     // A -> G1 intact
    assert (core.state.tracks[0].sends[0].targetId == idF);  // cible par ID intacte
    assert (core.state.tracks[0].sends[0].targetTrack == newIdxF);   // cache recalculé
    assert (core.state.tracks[0].parent == idD);

    // suppression de la CIBLE d'un départ : retombée explicite (-1/bus), jamais
    // de pointage vers une autre piste.
    assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (newIdxF) } })));
    assert (core.state.tracks[0].sends[0].targetTrack == -1);
    assert (core.state.tracks[0].sends[0].targetId.empty());
    // suppression du dossier parent : appartenance retirée proprement
    assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (core.state.trackIndexById (idD)) } })));
    assert (core.state.tracks[0].parent.empty());

    // ---- round-trip : les relations survivent à serialize/load ----
    assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("F2") }, { "channelType", JsonValue ("fx") } })));
    const std::string idF2 = core.state.tracks.back().id;
    assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetId", JsonValue (idF2) } })));
    {
        ProjectCore reload;
        assert (reload.load (core.serialize()));
        const int ri = reload.state.trackIndexById (idA);
        assert (ri >= 0);
        assert (reload.state.tracks[(size_t) ri].outputTrackId == idG1);
        bool found = false;
        for (const auto& snd : reload.state.tracks[(size_t) ri].sends)
            if (snd.targetId == idF2) found = true;
        assert (found);                                       // relation de départ exacte
    }

    // ---- migration d'un ANCIEN projet : targetTrack (indice) sans targetId ----
    {
        ProjectState legacy;
        TrackState a; a.id = "native_0"; a.name = "A"; a.channelType = "audio";
        TrackState f; f.id = "native_1"; f.name = "F"; f.channelType = "fx";
        SendState snd; snd.targetTrack = 1; snd.db = -3.0;    // ancien format : indice seul
        a.sends.push_back (snd);
        legacy.tracks = { a, f };
        legacy.normaliseMedia();                              // remap : l'id est figé
        assert (legacy.tracks[0].sends[0].targetId == "native_1");
        assert (legacy.tracks[0].sends[0].targetTrack == 1);
        // indice périmé (cible disparue) : retombée explicite, pas de corruption
        ProjectState broken;
        TrackState b; b.id = "native_0"; b.name = "B"; b.channelType = "audio";
        SendState s2; s2.targetTrack = 5;                     // indice hors limites
        b.sends.push_back (s2);
        broken.tracks = { b };
        broken.normaliseMedia();
        assert (broken.tracks[0].sends[0].targetTrack == -1);
        assert (broken.tracks[0].sends[0].targetId.empty());
    }

    // ---- 8 départs maximum, cohérent modèle/moteur/interface ----
    {
        ProjectCore cap;
        assert (cap.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
        assert (cap.command ("addTrack", commandPayload ({ { "name", JsonValue ("F") }, { "channelType", JsonValue ("fx") } })));
        const std::string capF = cap.state.tracks[1].id;
        for (int k = 0; k < 8; ++k)
            assert (cap.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetId", JsonValue (capF) }, { "db", JsonValue ((double) -k) } })));
        assert (cap.state.tracks[0].sends.size() == 8);
        assert (! cap.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetId", JsonValue (capF) } })));  // 9e refusé
        assert (cap.state.tracks[0].sends.size() == 8);
    }

    std::cout << "point 1 finalisation (références stables) : routage par ID validé\n"
                 "  (existence, type, boucles, auto-référence), départs recalculés après\n"
                 "  suppressions, migration anciens projets, round-trip, plafond 8 départs : PASS\n";
}

// ===========================================================================
// CORRECTIONS COMPLÉMENTAIRES DU POINT 1 — architecture des pistes et des
// canaux (hors MIDI) : hiérarchie de dossiers, intégrité des identifiants et
// des références, routage structurel, les 12 types, bus à identité stable,
// instantanés et fusion d'interface. Chaque comportement est exercé par les
// commandes RÉELLES du noyau puis vérifié sur l'état résultant : aucune
// assertion sur la présence de code, aucun succès supposé.
// ===========================================================================
static std::string referencesDump (const alpha::ProjectCore& core)
{
    std::string out;
    for (const auto& t : core.state.tracks)
    {
        out += t.id + "|" + t.name + "|" + t.channelType + "|p=" + t.parent + "|o=" + t.outputTrackId
             + "|b=" + std::to_string (t.bus) + "/" + t.busId + "|s=" + std::to_string (t.sends.size());
        for (const auto& sd : t.sends)
            out += "{" + sd.targetId + "," + sd.busId + "," + std::to_string (sd.targetTrack) + "," + std::to_string (sd.bus) + "}";
        out += ";";
    }
    for (const auto& b : core.state.buses)
        out += "B:" + b.id + "/" + b.name + "/" + std::to_string (b.sends.size()) + ";";
    return out;
}
static bool anyParentCycle (const alpha::ProjectState& s)
{
    for (size_t i = 0; i < s.tracks.size(); ++i)
        if (s.parentChainCycles (static_cast<int> (i))) return true;
    return false;
}
static int parentLinks (const alpha::ProjectState& s)
{
    int n = 0;
    for (const auto& t : s.tracks) if (! t.parent.empty()) ++n;
    return n;
}
static std::string idsOf (const alpha::ProjectState& s)
{
    std::string out;
    for (const auto& t : s.tracks) out += t.id + ",";
    return out;
}

static void testPoint1ComplementaryArchitecture()
{
    using namespace alpha;

    // ------------------------------------------------------------------ 12.1
    // Cycles de hiérarchie de dossiers : validation AVANT la modification,
    // refus explicite SANS effet (état et historique inchangés).
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("DA") }, { "channelType", JsonValue ("folder") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("DB") }, { "channelType", JsonValue ("folder") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("DC") }, { "channelType", JsonValue ("folder") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Piste") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Repères") }, { "channelType", JsonValue ("marker") } })));
        const std::string a = core.state.tracks[0].id, b = core.state.tracks[1].id, c = core.state.tracks[2].id;

        // --- auto-appartenance refusée
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "parent", JsonValue (a) } })));
        assert (core.state.tracks[0].parent.empty());
        assert (core.lastError.find ("propre dossier") != std::string::npos);

        // --- cycle direct : A dans B accepté, puis B dans A REFUSÉ
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "parent", JsonValue (b) } })));
        assert (core.state.tracks[0].parent == b);
        const std::string avant = referencesDump (core);
        const size_t historique = core.history.size();
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (1) }, { "parent", JsonValue (a) } })));
        assert (core.lastError.find ("cycle") != std::string::npos);
        assert (referencesDump (core) == avant);                 // refus sans AUCUN effet
        assert (core.history.size() == historique);              // aucun faux niveau d'historique
        assert (! anyParentCycle (core.state));

        // --- cycle indirect A→B→C→A : la chaîne est acceptée, sa fermeture refusée
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (1) }, { "parent", JsonValue (c) } })));
        assert (core.state.tracks[0].parent == b && core.state.tracks[1].parent == c);
        assert (! anyParentCycle (core.state));
        const std::string avant2 = referencesDump (core);
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (2) }, { "parent", JsonValue (a) } })));
        assert (core.lastError.find ("descendant") != std::string::npos);
        assert (referencesDump (core) == avant2);
        assert (! anyParentCycle (core.state));

        // --- déplacement (moveTrack) d'un dossier dans son propre descendant : refusé
        assert (! core.command ("moveTrack", commandPayload ({ { "index", JsonValue (2) }, { "toIndex", JsonValue (0) }, { "parent", JsonValue (a) } })));
        assert (core.state.tracks[2].parent.empty());
        assert (! anyParentCycle (core.state));

        // --- une voie de timeline ne se range pas dans un dossier
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (4) }, { "parent", JsonValue (b) } })));
        assert (core.lastError.find ("ne se range pas") != std::string::npos);
        assert (core.state.tracks[4].parent.empty());
        // une piste réelle, si
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (3) }, { "parent", JsonValue (b) } })));
        assert (core.state.tracks[3].parent == b);

        // --- dossier introuvable, puis parent qui n'est pas un dossier
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (3) }, { "parent", JsonValue ("native_999") } })));
        assert (core.state.tracks[3].parent == b);               // inchangé
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (3) }, { "parent", JsonValue (core.state.tracks[4].id) } })));
        assert (core.lastError.find ("n'est pas un dossier") != std::string::npos);
        assert (core.state.tracks[3].parent == b);

        // --- création directement dans un dossier : validée, refusée si dossier invalide
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Dans B") }, { "parent", JsonValue (b) } })));
        assert (core.state.tracks.back().parent == b);
        const size_t nb = core.state.tracks.size();
        assert (! core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Fantôme") }, { "parent", JsonValue ("native_404") } })));
        assert (core.state.tracks.size() == nb);                 // aucune piste fantôme créée
        assert (core.lastError.find ("dossier introuvable") != std::string::npos);
        std::cout << "  12.1 cycles de dossiers (direct, indirect, descendant, voie, création) : OK\n";
    }

    // ------------------------------------------------------------------ 12.2
    // Chargement d'un ANCIEN projet cyclique : réparation réelle, sans boucle
    // infinie, sans perte de piste et en préservant le maximum de liens.
    {
        ProjectState cyc;
        TrackState a; a.id = "native_0"; a.name = "A"; a.channelType = "folder"; a.parent = "native_1";
        TrackState b; b.id = "native_1"; b.name = "B"; b.channelType = "folder"; b.parent = "native_2";
        TrackState c; c.id = "native_2"; c.name = "C"; c.channelType = "folder"; c.parent = "native_0";
        TrackState d; d.id = "native_3"; d.name = "D"; d.channelType = "audio";  d.parent = "native_1";
        TrackState e; e.id = "native_4"; e.name = "E"; e.channelType = "audio";  e.parent = "native_0";
        cyc.tracks = { a, b, c, d, e };
        // références cassées du même document ancien : destination disparue et
        // départ vers une piste qui n'est pas un FX/Groupe.
        cyc.tracks[3].outputTrackId = "native_77";
        SendState snd; snd.targetId = "native_2"; snd.db = -6.0; snd.bus = 1;
        cyc.tracks[4].sends.push_back (snd);
        ProjectCore loaded;
        assert (loaded.load (stateToJson (cyc).dump()));
        assert (loaded.state.tracks.size() == 5);                // aucune piste perdue
        assert (! anyParentCycle (loaded.state));                // aucun cycle ne subsiste
        assert (parentLinks (loaded.state) == 4);                // UN seul lien coupé (préservation maximale)
        assert (loaded.state.trackById ("native_3")->parent == "native_1");   // liens valides conservés
        assert (loaded.state.trackById ("native_4")->parent == "native_0");
        assert (loaded.state.trackById ("native_2")->parent.empty());         // le maillon qui fermait la boucle
        assert (loaded.state.tracks[3].outputTrackId.empty());   // destination inexistante retirée
        assert (loaded.state.tracks[4].sends.size() == 1);       // départ conservé…
        assert (loaded.state.tracks[4].sends[0].targetId.empty());// …sans cible incompatible
        assert (loaded.state.tracks[4].sends[0].targetTrack == -1);
        bool signale = false;
        for (const auto& n : loaded.state.structureNotes)
            if (n.find ("cycle de dossiers") != std::string::npos) signale = true;
        assert (signale);                                        // réparation signalée, jamais silencieuse
        // l'état est stable : une mutation suivante ne change plus la hiérarchie
        const int liens = parentLinks (loaded.state);
        assert (loaded.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("mute") }, { "value", JsonValue (true) } })));
        assert (parentLinks (loaded.state) == liens);
        assert (! anyParentCycle (loaded.state));
        // auto-cycle trivial (un dossier dans lui-même) : réparé aussi
        ProjectState selfcyc;
        TrackState s1; s1.id = "native_0"; s1.name = "S"; s1.channelType = "folder"; s1.parent = "native_0";
        selfcyc.tracks = { s1 };
        ProjectCore selfLoaded;
        assert (selfLoaded.load (stateToJson (selfcyc).dump()));
        assert (selfLoaded.state.tracks.size() == 1 && selfLoaded.state.tracks[0].parent.empty());
        assert (! anyParentCycle (selfLoaded.state));
        std::cout << "  12.2 ancien projet cyclique réparé (A→B→C→A, auto-cycle) sans boucle infinie : OK\n";
    }

    // ------------------------------------------------------------------ 12.3
    // Suppression d'un DOSSIER parent à plusieurs niveaux : les enfants
    // remontent dans le dossier du dessus, aucune référence orpheline.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Racine") }, { "channelType", JsonValue ("folder") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Sous") }, { "channelType", JsonValue ("folder") }, { "parent", JsonValue (core.state.tracks[0].id) } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Groupe") }, { "channelType", JsonValue ("group") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Audio") } })));
        const std::string root = core.state.tracks[0].id, sub = core.state.tracks[1].id;
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (2) }, { "parent", JsonValue (sub) } })));
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (3) }, { "parent", JsonValue (sub) } })));
        assert (core.state.tracks[2].parent == sub && core.state.tracks[3].parent == sub);
        // suppression du dossier intermédiaire : ses deux enfants remontent dans « Racine »
        assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (1) } })));
        assert (core.state.tracks.size() == 3);
        assert (core.state.trackIndexById (sub) < 0);
        for (const auto& t : core.state.tracks)
        {
            assert (t.parent != sub);                            // aucun orphelin
            const TrackState* par = core.state.trackById (t.parent);
            assert (par == nullptr || par->channelType == "folder");
        }
        int remontes = 0;
        for (const auto& t : core.state.tracks) if (t.parent == root) ++remontes;
        assert (remontes == 2);                                  // Groupe + Audio dans « Racine »
        assert (! anyParentCycle (core.state));
        // suppression du dossier racine : tout redevient plat, aucune référence
        assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (core.state.trackIndexById (root)) } })));
        assert (parentLinks (core.state) == 0);
        assert (core.state.tracks.size() == 2);
        std::cout << "  12.3 suppression de dossier multi-niveaux : enfants réaffectés, aucun orphelin : OK\n";
    }

    // ------------------------------------------------------------------ 12.4
    // Identifiants stables et uniques : créations, duplications, renommage,
    // déplacement, rechargement — aucune référence ne casse.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("G") }, { "channelType", JsonValue ("group") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("F") }, { "channelType", JsonValue ("fx") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("D") }, { "channelType", JsonValue ("folder") } })));
        const std::string idA = core.state.tracks[0].id, idG = core.state.tracks[1].id;
        const std::string idF = core.state.tracks[2].id, idD = core.state.tracks[3].id;
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idG) }, { "parent", JsonValue (idD) } })));
        assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetId", JsonValue (idF) }, { "db", JsonValue (-8.0) } })));

        // renommage des trois canaux référencés : AUCUNE référence ne bouge
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (1) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Groupe renommé") } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (2) }, { "field", JsonValue ("name") }, { "value", JsonValue ("FX renommé") } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (3) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Dossier renommé") } })));
        assert (core.state.tracks[0].outputTrackId == idG);
        assert (core.state.tracks[0].parent == idD);
        assert (core.state.tracks[0].sends[0].targetId == idF);
        assert (core.state.tracks[1].name == "Groupe renommé");

        // duplications répétées : ids uniques, aucune référence interne de l'original
        for (int k = 0; k < 3; ++k)
            assert (core.command ("duplicateTrack", commandPayload ({ { "index", JsonValue (0) } })));
        assert (core.command ("duplicateTrack", commandPayload ({ { "index", JsonValue (core.state.trackIndexById (idD)) } })));
        assert (core.command ("duplicateTrack", commandPayload ({ { "index", JsonValue (core.state.trackIndexById (idG)) } })));
        {
            std::vector<std::string> ids;
            for (const auto& t : core.state.tracks)
            {
                assert (! t.id.empty());
                assert (std::find (ids.begin(), ids.end(), t.id) == ids.end());   // unicité réelle
                ids.push_back (t.id);
            }
            std::vector<std::string> clips;
            for (const auto& t : core.state.tracks)
                for (const auto& cl : t.clips)
                {
                    if (cl.id.empty()) continue;
                    assert (std::find (clips.begin(), clips.end(), cl.id) == clips.end());
                    clips.push_back (cl.id);
                }
        }
        // la copie d'un dossier ne reprend pas les enfants de l'original
        const size_t copieD = static_cast<size_t> (core.state.trackIndexById (idD) + 1);
        assert (core.state.tracks[copieD].channelType == "folder");
        int enfantsCopie = 0;
        for (const auto& t : core.state.tracks) if (t.parent == core.state.tracks[copieD].id) ++enfantsCopie;
        assert (enfantsCopie == 0);
        assert (core.state.tracks[0].outputTrackId == idG && core.state.tracks[0].parent == idD);

        // déplacement réel : position changée, sous-arbre et références intacts
        const int idxD = core.state.trackIndexById (idD);
        assert (core.command ("moveTrack", commandPayload ({ { "index", JsonValue (idxD) }, { "toIndex", JsonValue (0) } })));
        assert (core.state.tracks[0].id == idD);                 // dossier en tête
        assert (core.state.trackIndexById (idA) > 0);
        assert (core.state.tracks[static_cast<size_t> (core.state.trackIndexById (idA))].parent == idD);
        assert (core.state.tracks[static_cast<size_t> (core.state.trackIndexById (idA))].outputTrackId == idG);
        assert (! anyParentCycle (core.state));
        // déplacement AVEC changement de dossier parent (sous-dossier)
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("D2") }, { "channelType", JsonValue ("folder") } })));
        const std::string idD2 = core.state.tracks.back().id;
        assert (core.command ("moveTrack", commandPayload ({ { "index", JsonValue (0) }, { "toIndex", JsonValue (0) }, { "parent", JsonValue (idD2) } })));
        assert (core.state.tracks[0].id == idD && core.state.tracks[0].parent == idD2);
        assert (core.state.tracks[static_cast<size_t> (core.state.trackIndexById (idA))].parent == idD);   // le sous-arbre a suivi
        assert (! anyParentCycle (core.state));
        assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (core.state.trackIndexById (idD2)) } })));
        assert (core.state.tracks[static_cast<size_t> (core.state.trackIndexById (idD))].parent.empty());

        // sauvegarde/rechargement : identité et relations restaurées exactement
        {
            ProjectCore reload;
            assert (reload.load (core.serialize()));
            assert (idsOf (reload.state) == idsOf (core.state));
            assert (reload.state.tracks[static_cast<size_t> (reload.state.trackIndexById (idA))].parent == idD);
            assert (reload.state.tracks[static_cast<size_t> (reload.state.trackIndexById (idA))].outputTrackId == idG);
            bool depart = false;
            for (const auto& sd : reload.state.tracks[static_cast<size_t> (reload.state.trackIndexById (idA))].sends)
                if (sd.targetId == idF) depart = true;
            assert (depart);
            assert (! anyParentCycle (reload.state));
        }
        std::cout << "  12.4 ids stables/uniques (créations, duplications, renommage, déplacement, reload) : OK\n";
    }

    // ------------------------------------------------------------------ 12.5
    // Suppression d'une piste multi-référencée et d'un bus référencé.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("B") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("G") }, { "channelType", JsonValue ("group") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("F") }, { "channelType", JsonValue ("fx") } })));
        const std::string idG = core.state.tracks[2].id, idF = core.state.tracks[3].id;
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idG) } })));
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (1) }, { "outputTrackId", JsonValue (idG) } })));
        assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetId", JsonValue (idF) }, { "db", JsonValue (-4.0) } })));
        assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (1) }, { "targetId", JsonValue (idF) }, { "db", JsonValue (-9.0) } })));
        // A et B sommés dans G, départs vers F : suppression de G (multi-référencée)
        assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (core.state.trackIndexById (idG)) } })));
        for (const auto& t : core.state.tracks)
        {
            assert (t.outputTrackId != idG);                     // plus aucune destination disparue
            assert (t.outputTrackId.empty() || core.state.trackById (t.outputTrackId) != nullptr);
            for (const auto& sd : t.sends)
                assert (sd.targetId.empty() || core.state.trackById (sd.targetId) != nullptr);
        }
        assert (core.state.tracks[0].sends.size() == 1);         // départ conservé…
        assert (core.state.tracks[0].sends[0].targetId == idF);  // …sa cible FX existe toujours
        // suppression de F : les départs retombent explicitement sur leur bus
        assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (core.state.trackIndexById (idF)) } })));
        assert (core.state.tracks[0].sends.size() == 1);
        assert (core.state.tracks[0].sends[0].targetId.empty() && core.state.tracks[0].sends[0].targetTrack == -1);
        assert (core.state.tracks[0].sends[0].busId == core.state.buses[static_cast<size_t> (core.state.tracks[0].sends[0].bus)].id);

        // ---- bus : identité stable, création, refus, suppression réaffectée
        assert (core.command ("addBus", commandPayload ({ { "name", JsonValue ("Bus E") } })));
        assert (core.state.buses.size() == 5);
        const std::string idBusE = core.state.buses[4].id;
        assert (! idBusE.empty());
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "busId", JsonValue (idBusE) } })));
        assert (core.state.tracks[0].bus == 4 && core.state.tracks[0].busId == idBusE);
        assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (1) }, { "busId", JsonValue (idBusE) }, { "db", JsonValue (-3.0) } })));
        assert (core.state.tracks[1].sends.back().busId == idBusE);
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "busId", JsonValue ("bus_999") } })));
        assert (core.state.tracks[0].busId == idBusE);           // refus sans effet
        assert (core.command ("removeBus", commandPayload ({ { "id", JsonValue (idBusE) } })));
        assert (core.state.buses.size() == 4);
        assert (core.state.busIndexById (idBusE) < 0);
        for (const auto& t : core.state.tracks)
        {
            assert (t.busId != idBusE);
            assert (t.bus >= 0 && t.bus < static_cast<int> (core.state.buses.size()));
            assert (t.busId == core.state.buses[static_cast<size_t> (t.bus)].id);   // indice et identité cohérents
            for (const auto& sd : t.sends)
            {
                assert (sd.busId != idBusE);
                assert (sd.bus >= 0 && sd.bus < static_cast<int> (core.state.buses.size()));
                assert (sd.busId == core.state.buses[static_cast<size_t> (sd.bus)].id);
            }
        }
        bool noteBus = false;
        for (const auto& n : core.state.structureNotes)
            if (n.find ("supprimé") != std::string::npos) noteBus = true;
        assert (noteBus);                                        // réaffectation signalée
        // plus aucun retrait quand il ne reste qu'un bus
        while (core.state.buses.size() > 1)
            assert (core.command ("removeBus", commandPayload ({ { "index", JsonValue (0) } })));
        assert (! core.command ("removeBus", commandPayload ({ { "index", JsonValue (0) } })));
        assert (core.state.buses.size() == 1);
        assert (core.state.tracks[0].bus == 0 && core.state.tracks[0].busId == core.state.buses[0].id);
        // nom de bus : unique et non vide (le nom est le libellé de sortie)
        assert (core.command ("addBus", commandPayload ({ { "name", JsonValue ("Bus X") } })));
        assert (! core.command ("addBus", commandPayload ({ { "name", JsonValue ("Bus X") } })));
        assert (! core.command ("setBus", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Bus X") } })));   // nom déjà porté
        assert (core.state.buses[1].name == "Bus X");
        assert (! core.command ("setBus", commandPayload ({ { "index", JsonValue (1) }, { "field", JsonValue ("name") }, { "value", JsonValue ("") } })));       // nom vide
        assert (core.state.buses[1].name == "Bus X");
        assert (core.command ("setBus", commandPayload ({ { "index", JsonValue (1) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Bus Y") } })));    // renommage réel…
        assert (core.state.buses[1].name == "Bus Y" && ! core.state.buses[1].id.empty());                                                // …identité stable inchangée
        // type de bus vérifié : un bus est un Groupe ou un FX, rien d'autre
        assert (! core.command ("setBusRouting", commandPayload ({ { "index", JsonValue (0) }, { "channelType", JsonValue ("audio") } })));
        assert (core.command ("setBusRouting", commandPayload ({ { "index", JsonValue (0) }, { "channelType", JsonValue ("fx") } })));
        assert (core.state.buses[0].channelType == "fx");
        // ciblage d'un bus par identité stable
        assert (! core.command ("setBusRouting", commandPayload ({ { "id", JsonValue ("bus_4242") }, { "solo", JsonValue (true) } })));
        assert (core.command ("setBusRouting", commandPayload ({ { "id", JsonValue (core.state.buses[0].id) }, { "solo", JsonValue (true) } })));
        assert (core.state.buses[0].solo);
        std::cout << "  12.5 suppressions multi-référencées (piste, bus) : nettoyage et réaffectation réels : OK\n";
    }

    // ------------------------------------------------------------------ 12.6
    // Les 12 types vérifiés un par un : création, identité, refus, reload,
    // compatibilité dossiers, conséquences des conversions.
    {
        const char* types[12] = { "audio", "instrument", "midi", "group", "fx", "folder",
                                  "marker", "tempo", "arrange", "ruler", "video", "automation" };
        ProjectCore core;
        for (int i = 0; i < 12; ++i)
        {
            assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue (std::string ("T_") + types[i]) },
                                                               { "channelType", JsonValue (std::string (types[i])) } })));
            assert (core.state.tracks.back().channelType == types[i]);   // type réel conservé
            assert (! core.state.tracks.back().id.empty());
        }
        assert (core.state.tracks.size() == 12);
        // type inconnu : refusé explicitement (avant : accepté puis réécrit en silence)
        assert (! core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Illégale") }, { "channelType", JsonValue ("sampler") } })));
        assert (core.lastError.find ("type de canal inconnu") != std::string::npos);
        assert (core.state.tracks.size() == 12);
        assert (! core.command ("setChannelType", commandPayload ({ { "index", JsonValue (0) }, { "type", JsonValue ("aux") } })));
        assert (core.state.tracks[0].channelType == "audio");
        // les 12 types survivent à un enregistrement/rechargement
        {
            ProjectCore reload;
            assert (reload.load (core.serialize()));
            assert (reload.state.tracks.size() == 12);
            for (int i = 0; i < 12; ++i)
            {
                assert (reload.state.tracks[static_cast<size_t> (i)].channelType == types[i]);
                assert (reload.state.tracks[static_cast<size_t> (i)].id == core.state.tracks[static_cast<size_t> (i)].id);
            }
        }
        // compatibilité dossiers : seules les voies de timeline sont refusées
        const std::string folder = core.state.tracks[5].id;
        for (int i = 0; i < 12; ++i)
        {
            if (i == 5) continue;
            const bool lane = (i >= 6);
            const bool ok = core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (i) }, { "parent", JsonValue (folder) } }));
            assert (ok == (! lane));
            assert (core.state.tracks[static_cast<size_t> (i)].parent == (lane ? std::string() : folder));
        }
        assert (! anyParentCycle (core.state));
        // conversion d'un dossier qui contient des pistes : enfants réaffectés
        {
            ProjectCore conv;
            assert (conv.command ("addTrack", commandPayload ({ { "name", JsonValue ("Racine") }, { "channelType", JsonValue ("folder") } })));
            assert (conv.command ("addTrack", commandPayload ({ { "name", JsonValue ("D") }, { "channelType", JsonValue ("folder") }, { "parent", JsonValue (conv.state.tracks[0].id) } })));
            assert (conv.command ("addTrack", commandPayload ({ { "name", JsonValue ("Enfant") }, { "parent", JsonValue (conv.state.tracks[1].id) } })));
            const std::string root = conv.state.tracks[0].id, sub = conv.state.tracks[1].id;
            assert (conv.state.tracks[2].parent == sub);
            assert (conv.command ("setChannelType", commandPayload ({ { "index", JsonValue (1) }, { "type", JsonValue ("audio") } })));
            assert (conv.state.tracks[1].channelType == "audio");
            assert (conv.state.tracks[2].parent == root);        // remonté dans « Racine », pas orphelin
            assert (conv.state.trackById (conv.state.tracks[2].parent)->channelType == "folder");
            assert (! anyParentCycle (conv.state));
            // conversion en voie de timeline : appartenance retirée
            assert (conv.command ("setChannelType", commandPayload ({ { "index", JsonValue (2) }, { "type", JsonValue ("marker") } })));
            assert (conv.state.tracks[2].channelType == "marker");
            assert (conv.state.tracks[2].parent.empty());
        }
        // conversion d'un Groupe/FX référencé : les connexions incompatibles tombent
        {
            ProjectCore conv;
            assert (conv.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
            assert (conv.command ("addTrack", commandPayload ({ { "name", JsonValue ("G") }, { "channelType", JsonValue ("group") } })));
            const std::string idGconv = conv.state.tracks[1].id;
            assert (conv.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idGconv) } })));
            assert (conv.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "targetId", JsonValue (idGconv) } })));
            assert (conv.command ("setChannelType", commandPayload ({ { "index", JsonValue (1) }, { "type", JsonValue ("audio") } })));
            assert (conv.state.tracks[0].outputTrackId.empty());           // destination retirée
            assert (conv.state.tracks[0].sends.size() == 1);
            assert (conv.state.tracks[0].sends[0].targetId.empty());       // cible retirée, départ conservé
            assert (conv.state.tracks[0].sends[0].targetTrack == -1);
            // reconvertie en Groupe, la piste peut à nouveau être une destination
            assert (conv.command ("setChannelType", commandPayload ({ { "index", JsonValue (1) }, { "type", JsonValue ("group") } })));
            assert (conv.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idGconv) } })));
            assert (conv.state.tracks[0].outputTrackId == idGconv);
        }
        std::cout << "  12.6 les 12 types (création, refus, reload, dossiers, conversions) : OK\n";
    }

    // ------------------------------------------------------------------ 12.7
    // Identifiants dupliqués ou absents (document corrompu) : détectés et
    // réparés ; les références conservées visent le premier porteur de l'id.
    {
        ProjectState broken;
        TrackState a; a.id = "dup"; a.name = "A"; a.channelType = "audio"; a.outputTrackId = "g";
        TrackState b; b.id = "dup"; b.name = "B"; b.channelType = "audio"; b.parent = "fd";
        TrackState c; c.id = "";    c.name = "C"; c.channelType = "audio";
        TrackState g; g.id = "g";   g.name = "G"; g.channelType = "group";
        TrackState fd; fd.id = "fd"; fd.name = "D"; fd.channelType = "folder";
        broken.tracks = { a, b, c, g, fd };
        ProjectCore loaded;
        assert (loaded.load (stateToJson (broken).dump()));
        assert (loaded.state.tracks.size() == 5);
        std::vector<std::string> ids;
        for (const auto& t : loaded.state.tracks)
        {
            assert (! t.id.empty());
            assert (std::find (ids.begin(), ids.end(), t.id) == ids.end());
            ids.push_back (t.id);
        }
        assert (loaded.state.tracks[0].id == "dup");                       // le premier porteur conserve l'id
        assert (loaded.state.tracks[0].outputTrackId == "g");              // référence intacte
        assert (loaded.state.tracks[1].parent == "fd");                    // appartenance intacte
        assert (loaded.state.trackById ("g") != nullptr);
        bool noteId = false;
        for (const auto& n : loaded.state.structureNotes)
            if (n.find ("dupliqué") != std::string::npos || n.find ("absent") != std::string::npos) noteId = true;
        assert (noteId);
        // bus d'un ancien projet : identité stable attribuée au chargement
        assert (! loaded.state.buses.empty());
        for (const auto& bus : loaded.state.buses) assert (! bus.id.empty());
        for (const auto& t : loaded.state.tracks) assert (! t.busId.empty());
        std::cout << "  12.7 ids dupliqués/absents et bus anciens : détectés et réparés : OK\n";
    }

    // ------------------------------------------------------------------ 12.8
    // Instantanés de mixage : appariement par IDENTITÉ STABLE (un rappel après
    // suppression ne verse plus le mixage d'une piste sur une autre).
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("P1") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("P2") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("P3") } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-1.0) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (1) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-2.0) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (2) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-3.0) } })));
        assert (core.command ("storeSnapshot", commandPayload ({ { "name", JsonValue ("Mix") } })));
        assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (0) } })));      // P1 supprimée
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-40.0) } })));
        assert (core.command ("recallSnapshot", commandPayload ({ { "name", JsonValue ("Mix") } })));
        assert (core.state.tracks.size() == 2);
        assert (core.state.tracks[0].name == "P2");
        assert (std::abs (core.state.tracks[0].volumeDb + 2.0) < 1e-9);    // SON niveau, pas celui de P1
        assert (std::abs (core.state.tracks[1].volumeDb + 3.0) < 1e-9);
        // l'instantané survit à un enregistrement/rechargement, avec l'identité
        // des pistes et des bus, et le rappel reste apparié par id
        {
            ProjectCore reload;
            assert (reload.load (core.serialize()));
            assert (reload.state.snapshots.size() == 1);
            assert (reload.state.snapshots[0].tracks.size() == 3);         // prise de vue complète
            assert (reload.state.snapshots[0].tracks[1].id == core.state.tracks[0].id);
            assert (! reload.state.snapshots[0].buses.empty());
            assert (! reload.state.snapshots[0].buses[0].id.empty());
            assert (reload.command ("setTrack", commandPayload ({ { "index", JsonValue (0) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-50.0) } })));
            assert (reload.command ("recallSnapshot", commandPayload ({ { "name", JsonValue ("Mix") } })));
            assert (std::abs (reload.state.tracks[0].volumeDb + 2.0) < 1e-9);   // rappel par id après rechargement
        }
        std::cout << "  12.8 instantanés appariés par id stable (suppression, rechargement) : OK\n";
    }

    // ------------------------------------------------------------------ 12.9
    // Fusion d'interface partielle : les références stables (dossier,
    // destination, bus) ne sont plus réinitialisées à chaque commit.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("D") }, { "channelType", JsonValue ("folder") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("G") }, { "channelType", JsonValue ("group") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
        const std::string idD = core.state.tracks[0].id, idG = core.state.tracks[1].id;
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (2) }, { "outputTrackId", JsonValue (idG) }, { "parent", JsonValue (idD) }, { "bus", JsonValue (2) } })));
        const std::string busId = core.state.tracks[2].busId;
        assert (! busId.empty());
        JsonValue st (JsonValue::Type::Object);
        st["format"] = JsonValue ("ALPHAPROJ");
        JsonValue tr (JsonValue::Type::Array);
        for (int i = 0; i < 3; ++i)
        {
            JsonValue t (JsonValue::Type::Object);
            t["name"] = JsonValue (core.state.tracks[static_cast<size_t> (i)].name);
            t["volumeDb"] = JsonValue (-5.0);      // payload partiel : ni parent, ni outputTrackId, ni busId
            tr.array.push_back (t);
        }
        st["tracks"] = tr;
        JsonValue partial (JsonValue::Type::Object);
        partial["state"] = st;
        assert (core.command ("replaceState", partial));
        assert (std::abs (core.state.tracks[2].volumeDb + 5.0) < 1e-9);    // l'édition UI est appliquée
        assert (core.state.tracks[2].parent == idD);                       // hiérarchie conservée
        assert (core.state.tracks[2].outputTrackId == idG);                // routage conservé
        assert (core.state.tracks[2].busId == busId && core.state.tracks[2].bus == 2);
        std::cout << "  12.9 commit d'interface partiel : hiérarchie, routage et bus conservés : OK\n";
    }

    // ------------------------------------------------------------------ 12.10
    // Routage structurel : destination inexistante refusée, aucune boucle,
    // connexions conformes à la structure réelle après rechargement.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("G1") }, { "channelType", JsonValue ("group") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("G2") }, { "channelType", JsonValue ("group") } })));
        const std::string idA = core.state.tracks[0].id;
        const std::string idG1 = core.state.tracks[1].id, idG2 = core.state.tracks[2].id;
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (1) }, { "outputTrackId", JsonValue (idG2) } })));
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (2) }, { "outputTrackId", JsonValue (idG1) } })));   // boucle
        assert (core.state.tracks[2].outputTrackId.empty());
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idA) } })));      // soi-même
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue ("native_123") } })));
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "outputTrackId", JsonValue (idG1) } })));
        assert (core.state.tracks[0].outputTrackId == idG1);
        {
            ProjectCore reload;
            assert (reload.load (core.serialize()));
            assert (reload.state.tracks[0].outputTrackId == idG1);
            assert (reload.state.tracks[1].outputTrackId == idG2);
            assert (reload.state.tracks[2].outputTrackId.empty());
            for (size_t i = 0; i < reload.state.tracks.size(); ++i)
            {
                const auto& t = reload.state.tracks[i];
                if (t.outputTrackId.empty()) continue;
                const TrackState* dst = reload.state.trackById (t.outputTrackId);
                assert (dst != nullptr);
                assert (TrackState::isSummingChannelType (dst->channelType));      // structure réelle
                assert (! reload.state.outputChainCycles (t.id));
            }
        }
        std::cout << "  12.10 routage structurel (boucles, destinations, reload exact) : OK\n";
    }

    // ------------------------------------------------------------------ 12.11
    // Volet 5 — commandes telles que l'INTERFACE les émet : bus visé par
    // identité stable (menus de canal et « Connexions VST »), création et
    // suppression de bus, départ auxiliaire par identité, sortie de dossier.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Voix") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Piano") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Dossier") }, { "channelType", JsonValue ("folder") } })));
        assert (core.state.buses.size() >= 2);
        const std::string bus0 = core.state.buses[0].id, bus1 = core.state.buses[1].id;
        assert (! bus0.empty() && ! bus1.empty() && bus0 != bus1);

        // création d'un bus depuis l'interface : identité stable unique, jamais l'indice
        assert (core.command ("addBus", commandPayload ({ { "name", JsonValue ("Bus E") } })));
        const std::string busC = core.state.buses.back().id;
        assert (! busC.empty() && busC != bus0 && busC != bus1);
        const size_t nbAvant = core.state.buses.size();
        // nom déjà porté : refus explicite (deux bus homonymes = destinations indiscernables)
        assert (! core.command ("addBus", commandPayload ({ { "name", JsonValue ("Bus E") } })));
        assert (core.state.buses.size() == nbAvant && ! core.lastError.empty());
        // type invalide : un bus est un Groupe ou un FX, rien d'autre
        assert (! core.command ("addBus", commandPayload ({ { "name", JsonValue ("Bus F") }, { "channelType", JsonValue ("audio") } })));
        assert (core.state.buses.size() == nbAvant && ! core.lastError.empty());

        // destination d'une piste demandée par busId (menu « Sortie » du canal)
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "busId", JsonValue (busC) }, { "outputTrackId", JsonValue ("") } })));
        assert (core.state.tracks[0].busId == busC);
        assert (core.state.tracks[0].bus == core.state.busIndexById (busC));
        assert (core.state.tracks[0].outputDevice == "Bus E");   // libellé cohérent avec la structure réelle
        // busId inconnu : refusé, rien ne bouge (jamais replié sur l'indice 0)
        const std::string busAvant = core.state.tracks[1].busId;
        assert (! core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (1) }, { "busId", JsonValue ("bus-inexistant") } })));
        assert (core.state.tracks[1].busId == busAvant && ! core.lastError.empty());

        // départ auxiliaire créé puis réglé par identité stable
        assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (0) }, { "busId", JsonValue (bus1) }, { "db", JsonValue (-6.0) } })));
        assert (core.state.tracks[0].sends[0].busId == bus1);
        assert (core.state.tracks[0].sends[0].bus == core.state.busIndexById (bus1));
        assert (core.command ("setSend", commandPayload ({ { "index", JsonValue (0) }, { "sendIndex", JsonValue (0) }, { "busId", JsonValue (busC) }, { "db", JsonValue (-3.0) } })));
        assert (core.state.tracks[0].sends[0].busId == busC && core.state.tracks[0].sends[0].db == -3.0);
        assert (! core.command ("addSend", commandPayload ({ { "index", JsonValue (1) }, { "busId", JsonValue ("bus-inexistant") } })));
        assert (core.state.tracks[1].sends.empty());

        // réglage, renommage et routage d'un bus par identité stable
        assert (core.command ("setBus", commandPayload ({ { "busId", JsonValue (busC) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-4.5) } })));
        assert (core.state.buses[static_cast<size_t> (core.state.busIndexById (busC))].volumeDb == -4.5);
        assert (core.command ("setBus", commandPayload ({ { "busId", JsonValue (busC) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Bus E bis") } })));
        assert (core.state.buses[static_cast<size_t> (core.state.busIndexById (busC))].name == "Bus E bis");
        assert (core.state.tracks[0].busId == busC);              // renommer ne casse aucune référence
        assert (core.command ("setBusRouting", commandPayload ({ { "busId", JsonValue (busC) }, { "outputChannel", JsonValue (4) } })));
        assert (core.state.buses[static_cast<size_t> (core.state.busIndexById (busC))].outputChannel == 4);
        assert (! core.command ("setBus", commandPayload ({ { "busId", JsonValue ("bus-inexistant") }, { "field", JsonValue ("mute") }, { "value", JsonValue (true) } })));
        assert (! core.command ("setBusRouting", commandPayload ({ { "busId", JsonValue ("bus-inexistant") }, { "outputChannel", JsonValue (0) } })));
        assert (! core.lastError.empty());

        // réordonnancement des bus : les références suivent l'IDENTITÉ, pas l'indice
        const int idxC = core.state.busIndexById (busC);
        assert (idxC > 0);
        std::swap (core.state.buses[0], core.state.buses[static_cast<size_t> (idxC)]);
        core.state.normaliseMedia();                              // recalcul réel des caches d'indice
        assert (core.state.tracks[0].busId == busC);
        assert (core.state.tracks[0].bus == core.state.busIndexById (busC));
        assert (core.state.tracks[0].bus == 0);                   // l'indice a suivi l'identité
        assert (core.state.tracks[0].sends[0].busId == busC);
        assert (core.state.tracks[0].sends[0].bus == core.state.busIndexById (busC));

        // suppression du bus visé : TOUTES les références sont réaffectées et signalées
        core.state.structureNotes.clear();
        assert (core.command ("removeBus", commandPayload ({ { "busId", JsonValue (busC) } })));
        assert (core.state.busIndexById (busC) < 0);
        assert (! core.state.tracks[0].busId.empty() && core.state.tracks[0].busId != busC);
        assert (core.state.tracks[0].bus == core.state.busIndexById (core.state.tracks[0].busId));
        assert (! core.state.tracks[0].sends[0].busId.empty() && core.state.tracks[0].sends[0].busId != busC);
        assert (! core.state.structureNotes.empty());             // réparation publiée, jamais silencieuse
        // suppression par identité inconnue : refus explicite
        assert (! core.command ("removeBus", commandPayload ({ { "busId", JsonValue ("bus-inexistant") } })));
        // au moins un bus subsiste toujours
        while (core.state.buses.size() > 1)
            assert (core.command ("removeBus", commandPayload ({ { "busId", JsonValue (core.state.buses.back().id) } })));
        assert (core.state.buses.size() == 1);
        assert (! core.command ("removeBus", commandPayload ({ { "busId", JsonValue (core.state.buses[0].id) } })));
        assert (core.state.buses.size() == 1 && ! core.lastError.empty());
        assert (! core.state.tracks[0].busId.empty());
        assert (core.state.tracks[0].bus == 0);

        // rangement puis sortie de dossier, tels que les menus de piste les émettent
        const std::string idDos = core.state.tracks[static_cast<size_t> (core.state.trackIndexById ("Dossier") >= 0
            ? core.state.trackIndexById ("Dossier") : 2)].id;
        assert (! idDos.empty());
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "parent", JsonValue (idDos) } })));
        assert (core.state.tracks[0].parent == idDos);            // rangement réel dans le dossier
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (0) }, { "parent", JsonValue ("") } })));
        assert (core.state.tracks[0].parent.empty());             // sortie de dossier réelle (racine)
        assert (! anyParentCycle (core.state));

        // reload : identité des bus et références conservées exactement
        {
            ProjectCore reload;
            assert (reload.load (core.serialize()));
            assert (reload.state.buses.size() == core.state.buses.size());
            for (size_t i = 0; i < reload.state.buses.size(); ++i)
                assert (reload.state.buses[i].id == core.state.buses[i].id);
            assert (reload.state.tracks[0].busId == core.state.tracks[0].busId);
            assert (reload.state.tracks[0].bus == core.state.tracks[0].bus);
            assert (reload.state.tracks[0].sends.size() == core.state.tracks[0].sends.size());
            assert (reload.state.tracks[0].sends[0].busId == core.state.tracks[0].sends[0].busId);
            assert (! anyParentCycle (reload.state));
        }
        std::cout << "  12.11 commandes de l'interface : bus par identité stable, création/suppression, sortie de dossier : OK\n";
    }

    // ------------------------------------------------------------------ 12.12
    // replaceState() — APPARIEMENT PAR IDENTIFIANT STABLE (défaut prioritaire).
    // Chaque scénario vérifie les valeurs RÉELLES du modèle après exécution :
    // réorganisation, document partiel (sans parent / outputTrackId / busId),
    // clé présente mais vide, piste absente du document, nouvelle piste,
    // ancien document sans identifiant, référence disparue, identité des bus.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Dossier D") }, { "channelType", JsonValue ("folder") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Groupe G") }, { "channelType", JsonValue ("group") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("FX F") }, { "channelType", JsonValue ("fx") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("B") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("C") } })));
        const std::string idD = core.state.tracks[0].id, idG = core.state.tracks[1].id, idF = core.state.tracks[2].id;
        const std::string idA = core.state.tracks[3].id, idB = core.state.tracks[4].id, idC = core.state.tracks[5].id;
        // A : dans le dossier D, sommée dans le groupe G, bus 3, mono + phase,
        //     un départ vers le FX F.
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (3) }, { "parent", JsonValue (idD) },
                                                                   { "outputTrackId", JsonValue (idG) }, { "bus", JsonValue (2) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (3) }, { "field", JsonValue ("mono") }, { "value", JsonValue (true) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (3) }, { "field", JsonValue ("phaseInvert") }, { "value", JsonValue (true) } })));
        assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (3) }, { "targetTrack", JsonValue (2) }, { "db", JsonValue (-6.0) } })));
        // B : même dossier D, mais destination DIFFÉRENTE (FX F) et bus 2.
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (4) }, { "parent", JsonValue (idD) },
                                                                   { "outputTrackId", JsonValue (idF) }, { "bus", JsonValue (1) } })));
        // C : hors dossier, bus 2, niveau propre.
        assert (core.command ("setTrackRouting", commandPayload ({ { "index", JsonValue (5) }, { "bus", JsonValue (1) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (3) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-1.0) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (4) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-2.0) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (5) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-3.0) } })));
        assert (core.command ("setBus", commandPayload ({ { "index", JsonValue (1) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-4.5) } })));
        const std::string busA = core.state.tracks[3].busId, busB = core.state.tracks[4].busId, busC = core.state.tracks[5].busId;
        assert (! busA.empty() && busA == core.state.buses[2].id);
        assert (busB == core.state.buses[1].id && busC == core.state.buses[1].id);
        assert (core.state.tracks[3].sends.size() == 1 && core.state.tracks[3].sends[0].targetId == idF);
        assert (core.state.structureNotes.empty());

        // ---- outillage du scénario : documents d'interface ----
        auto obj = [] (std::initializer_list<std::pair<const char*, JsonValue>> v) {
            JsonValue o (JsonValue::Type::Object);
            for (const auto& kv : v) o[kv.first] = kv.second;
            return o;
        };
        // une entrée = (id, clés) ; un id vide signifie « piste sans identifiant »
        auto makeDoc = [&obj] (const std::vector<std::pair<std::string, JsonValue>>& entrees) {
            JsonValue st (JsonValue::Type::Object);
            st["format"] = JsonValue ("ALPHAPROJ");
            JsonValue tr (JsonValue::Type::Array);
            for (const auto& e : entrees)
            {
                JsonValue t = e.second;
                if (! e.first.empty()) t["id"] = JsonValue (e.first);
                tr.array.push_back (t);
            }
            st["tracks"] = tr;
            JsonValue doc (JsonValue::Type::Object);
            doc["state"] = st;
            return doc;
        };
        auto byId = [&core] (const std::string& id) -> const TrackState* {
            for (const auto& t : core.state.tracks) if (t.id == id) return &t;
            return nullptr;
        };
        auto ordre = [&core] () {
            std::string out;
            for (const auto& t : core.state.tracks) out += t.id + "|";
            return out;
        };
        auto note = [&core] (const char* fragment) {
            for (const auto& n : core.state.structureNotes)
                if (n.find (fragment) != std::string::npos) return true;
            return false;
        };

        // ---- 1. RÉORGANISATION : ordre C, B, A, F, G, D, un seul champ édité ----
        assert (core.command ("replaceState", makeDoc ({
            { idC, obj ({ { "volumeDb", JsonValue (-11.0) } }) },
            { idB, obj ({ { "volumeDb", JsonValue (-12.0) } }) },
            { idA, obj ({ { "volumeDb", JsonValue (-13.0) } }) },
            { idF, obj ({ { "volumeDb", JsonValue (-16.0) } }) },
            { idG, obj ({ { "volumeDb", JsonValue (-14.0) } }) },
            { idD, obj ({ { "volumeDb", JsonValue (-15.0) } }) } })));
        assert (core.state.tracks.size() == 6);
        assert (ordre() == idC + "|" + idB + "|" + idA + "|" + idF + "|" + idG + "|" + idD + "|");   // ordre du document appliqué
        // chaque piste a reçu SON édition et conservé SES propriétés
        assert (std::abs (byId (idC)->volumeDb + 11.0) < 1e-9);
        assert (std::abs (byId (idB)->volumeDb + 12.0) < 1e-9);
        assert (std::abs (byId (idA)->volumeDb + 13.0) < 1e-9);
        assert (std::abs (byId (idD)->volumeDb + 15.0) < 1e-9);
        assert (byId (idA)->name == "A" && byId (idA)->channelType == "audio");
        assert (byId (idA)->parent == idD);                       // SON dossier, pas celui d'une autre
        assert (byId (idA)->outputTrackId == idG);                // SA destination
        assert (byId (idA)->busId == busA && byId (idA)->bus == 2);
        assert (byId (idA)->mono && byId (idA)->phaseInvert);
        assert (byId (idA)->sends.size() == 1 && byId (idA)->sends[0].targetId == idF);
        assert (byId (idB)->parent == idD && byId (idB)->outputTrackId == idF && byId (idB)->busId == busB);
        assert (byId (idC)->parent.empty() && byId (idC)->outputTrackId.empty() && byId (idC)->busId == busC);
        assert (byId (idD)->channelType == "folder" && byId (idD)->name == "Dossier D");
        assert (byId (idG)->channelType == "group" && byId (idG)->name == "Groupe G");
        assert (byId (idF)->channelType == "fx" && byId (idF)->name == "FX F");
        // aucune « réparation » n'était nécessaire : rien ne doit être annoncé
        assert (core.state.structureNotes.empty());
        assert (! anyParentCycle (core.state));

        // ---- 2. DOCUMENT PARTIEL : ni parent, ni outputTrackId, ni busId ----
        assert (core.command ("replaceState", makeDoc ({
            { idC, obj ({ { "name", JsonValue ("C renommée") } }) },
            { idB, obj ({ { "name", JsonValue ("B renommée") } }) },
            { idA, obj ({ { "name", JsonValue ("A renommée") } }) },
            { idF, obj ({}) }, { idG, obj ({}) }, { idD, obj ({}) } })));
        assert (byId (idA)->name == "A renommée" && byId (idA)->parent == idD);
        assert (byId (idA)->outputTrackId == idG && byId (idA)->busId == busA);
        assert (std::abs (byId (idA)->volumeDb + 13.0) < 1e-9);   // clé absente → valeur conservée
        assert (byId (idB)->name == "B renommée" && byId (idB)->parent == idD && byId (idB)->outputTrackId == idF);
        assert (byId (idC)->name == "C renommée" && byId (idC)->parent.empty() && byId (idC)->busId == busC);
        assert (byId (idD)->channelType == "folder" && byId (idG)->channelType == "group" && byId (idF)->channelType == "fx");
        assert (core.state.structureNotes.empty());

        // ---- 3. CLÉ PRÉSENTE MAIS VIDE = modification volontaire ----
        assert (core.command ("replaceState", makeDoc ({
            { idA, obj ({ { "parent", JsonValue ("") }, { "outputTrackId", JsonValue ("") } }) },
            { idC, obj ({}) }, { idB, obj ({}) }, { idF, obj ({}) }, { idG, obj ({}) }, { idD, obj ({}) } })));
        assert (byId (idA)->parent.empty());                      // sortie réelle du dossier
        assert (byId (idA)->outputTrackId.empty());               // routage réellement vidé
        assert (byId (idA)->busId == busA);                       // bus non concerné : conservé
        assert (byId (idB)->parent == idD && byId (idB)->outputTrackId == idF);   // B n'a rien demandé
        // ---- 3bis. et une clé présente NON vide réintègre la piste ----
        assert (core.command ("replaceState", makeDoc ({
            { idA, obj ({ { "parent", JsonValue (idD) }, { "outputTrackId", JsonValue (idG) } }) },
            { idC, obj ({}) }, { idB, obj ({}) }, { idF, obj ({}) }, { idG, obj ({}) }, { idD, obj ({}) } })));
        assert (byId (idA)->parent == idD && byId (idA)->outputTrackId == idG);

        // ---- 4. PISTE ABSENTE DU DOCUMENT (document incomplet) ----
        assert (core.command ("replaceState", makeDoc ({
            { idA, obj ({ { "volumeDb", JsonValue (-21.0) } }) },
            { idF, obj ({}) }, { idG, obj ({}) }, { idD, obj ({}) } })));       // ni B ni C
        assert (core.state.tracks.size() == 6);                                 // aucune suppression silencieuse
        assert (byId (idB) != nullptr && byId (idC) != nullptr);
        assert (byId (idB)->parent == idD && byId (idB)->outputTrackId == idF && byId (idB)->busId == busB);
        assert (byId (idC)->busId == busC && byId (idC)->name == "C renommée");
        assert (std::abs (byId (idA)->volumeDb + 21.0) < 1e-9);
        // ordre du document, puis les pistes non listées dans leur ordre relatif
        assert (ordre() == idA + "|" + idF + "|" + idG + "|" + idD + "|" + idC + "|" + idB + "|");
        assert (note ("Document d'interface incomplet") && note ("« B renommée »") && note ("« C renommée »"));   // écart publié
        assert (! note ("Identifiant de piste"));

        // ---- 5. NOUVELLE PISTE (entrée sans identifiant) ----
        assert (core.command ("replaceState", makeDoc ({
            { idA, obj ({}) }, { idF, obj ({}) }, { idG, obj ({}) }, { idD, obj ({}) }, { idB, obj ({}) }, { idC, obj ({}) },
            { "", obj ({ { "name", JsonValue ("Nouvelle") }, { "channelType", JsonValue ("audio") }, { "volumeDb", JsonValue (-20.0) } }) } })));
        assert (core.state.tracks.size() == 7);
        const TrackState* nouv = byId (core.state.tracks[6].id);
        assert (nouv && nouv->name == "Nouvelle" && nouv->channelType == "audio");
        assert (std::abs (nouv->volumeDb + 20.0) < 1e-9);
        assert (nouv->parent.empty());                              // aucune propriété d'une autre piste
        assert (nouv->outputTrackId.empty());
        assert (nouv->sends.empty());
        assert (! nouv->id.empty() && ! nouv->mono && ! nouv->phaseInvert);
        {   // identifiants uniques
            std::vector<std::string> ids;
            for (const auto& t : core.state.tracks) ids.push_back (t.id);
            std::sort (ids.begin(), ids.end());
            assert (std::unique (ids.begin(), ids.end()) == ids.end());
        }
        assert (note ("Identifiant de piste absent réparé"));        // réparation réelle ET publiée
        const std::string idN = nouv->id;
        // les autres pistes n'ont rien reçu de la nouvelle
        assert (byId (idA)->parent == idD && byId (idA)->outputTrackId == idG && byId (idA)->mono && byId (idA)->phaseInvert);
        assert (byId (idA)->sends.size() == 1 && byId (idA)->sends[0].targetId == idF);

        // ---- 6. ANCIEN DOCUMENT SANS AUCUN IDENTIFIANT (repli positionnel) ----
        {
            const std::string avant = ordre();
            std::vector<std::pair<std::string, JsonValue>> entrees;
            for (size_t i = 0; i < core.state.tracks.size(); ++i)
                entrees.push_back ({ "", obj ({ { "volumeDb", JsonValue (-30.0 - static_cast<double> (i)) } }) });
            assert (core.command ("replaceState", makeDoc (entrees)));
            assert (ordre() == avant);                              // les ids du projet sont restitués
            assert (! note ("Identifiant de piste"));               // aucune réparation imaginaire annoncée
            assert (byId (idA)->parent == idD && byId (idA)->outputTrackId == idG && byId (idA)->busId == busA);
            assert (byId (idA)->name == "A renommée" && byId (idA)->mono && byId (idA)->phaseInvert);
            assert (byId (idA)->sends.size() == 1 && byId (idA)->sends[0].targetId == idF);
            assert (byId (idB)->parent == idD && byId (idB)->outputTrackId == idF && byId (idB)->busId == busB);
            assert (byId (idD)->channelType == "folder" && byId (idG)->channelType == "group" && byId (idF)->channelType == "fx");
            assert (std::abs (byId (idA)->volumeDb + 30.0) < 1e-9);  // position 0 du document = piste 0 du projet
        }

        // ---- 7. RÉFÉRENCE DISPARUE : jamais réintroduite, réparation publiée ----
        {
            int idxN = -1;
            for (size_t i = 0; i < core.state.tracks.size(); ++i) if (core.state.tracks[i].id == idN) idxN = static_cast<int> (i);
            assert (idxN >= 0);
            assert (core.command ("removeTrack", commandPayload ({ { "index", JsonValue (idxN) } })));
            assert (byId (idN) == nullptr);
            // un document d'interface périmé déclare encore la piste supprimée
            // comme dossier : la référence ne doit PAS revenir dans le projet.
            assert (core.command ("replaceState", makeDoc ({
                { idA, obj ({ { "parent", JsonValue (idN) }, { "outputTrackId", JsonValue (idN) } }) },
                { idC, obj ({}) }, { idB, obj ({}) }, { idF, obj ({}) }, { idG, obj ({}) }, { idD, obj ({}) } })));
            assert (byId (idA)->parent.empty());                     // dossier inexistant → appartenance supprimée
            assert (byId (idA)->outputTrackId.empty());              // destination inexistante → routage réinitialisé
            assert (note ("dossier inexistant") || note ("Appartenance de « A renommée » supprimée"));
            assert (note ("Routage de « A renommée » réinitialisé"));
            for (const auto& t : core.state.tracks)
            {
                assert (t.parent != idN && t.outputTrackId != idN);
                for (const auto& sd : t.sends) assert (sd.targetId != idN);
            }
            assert (! anyParentCycle (core.state));
        }

        // ---- 8. BUS SANS IDENTIFIANT DANS LE DOCUMENT : identité héritée ----
        {
            JsonValue st (JsonValue::Type::Object);
            st["format"] = JsonValue ("ALPHAPROJ");
            JsonValue tr (JsonValue::Type::Array);
            const std::vector<std::string> tous { idA, idC, idB, idF, idG, idD };
            for (const auto& id : tous) { JsonValue t (JsonValue::Type::Object); t["id"] = JsonValue (id); tr.array.push_back (t); }
            st["tracks"] = tr;
            JsonValue bs (JsonValue::Type::Array);
            for (const auto& b : core.state.buses)
            {
                JsonValue e (JsonValue::Type::Object);
                e["name"] = JsonValue (b.name);          // ancien document : le nom seul
                bs.array.push_back (e);
            }
            st["buses"] = bs;
            JsonValue doc (JsonValue::Type::Object);
            doc["state"] = st;
            const std::vector<std::string> idsAvant = [&core] () {
                std::vector<std::string> v; for (const auto& b : core.state.buses) v.push_back (b.id); return v;
            } ();
            assert (core.command ("replaceState", doc));
            assert (core.state.buses.size() == idsAvant.size());
            for (size_t i = 0; i < idsAvant.size(); ++i) assert (core.state.buses[i].id == idsAvant[i]);   // ids conservés
            assert (std::abs (core.state.buses[1].volumeDb + 4.5) < 1e-9);        // champ absent → conservé
            assert (byId (idA)->busId == busA && byId (idA)->bus == 2);           // références intactes
            assert (byId (idB)->busId == busB && byId (idC)->busId == busC);
            assert (! note ("réaffectée au bus"));                                // aucune réaffectation
        }

        std::cout << "  12.12 replaceState par identifiant stable : réorganisation, document partiel/incomplet,\n"
                     "        nouvelle piste, ancien document sans id, clé vide, référence disparue, bus : OK\n";
    }

    // ------------------------------------------------------------------ 12.13
    // replaceState() — BUS : réorganisation, document partiel (bus non listés),
    // ancien document sans identifiant de bus, clé déclarée vs absente.
    // Vérifié sur les valeurs RÉELLES du modèle après exécution.
    {
        ProjectCore core;
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("Groupe G") }, { "channelType", JsonValue ("group") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("A") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("B") } })));
        assert (core.command ("addTrack", commandPayload ({ { "name", JsonValue ("C") } })));
        const std::string idG = core.state.tracks[0].id, idA = core.state.tracks[1].id,
                          idB = core.state.tracks[2].id, idC = core.state.tracks[3].id;
        assert (core.state.buses.size() == 4);
        const std::string bus0 = core.state.buses[0].id, bus1 = core.state.buses[1].id,
                          bus2 = core.state.buses[2].id, bus3 = core.state.buses[3].id;
        // réglages distincts par bus (nom, niveau, sortie physique)
        assert (core.command ("setBus", commandPayload ({ { "id", JsonValue (bus1) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Retours") } })));
        assert (core.command ("setBus", commandPayload ({ { "id", JsonValue (bus1) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-4.5) } })));
        assert (core.command ("setBus", commandPayload ({ { "id", JsonValue (bus2) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Effets") } })));
        assert (core.command ("setBus", commandPayload ({ { "id", JsonValue (bus2) }, { "field", JsonValue ("volumeDb") }, { "value", JsonValue (-7.5) } })));
        assert (core.command ("setBus", commandPayload ({ { "id", JsonValue (bus3) }, { "field", JsonValue ("name") }, { "value", JsonValue ("Sous mix") } })));
        assert (core.command ("setBusRouting", commandPayload ({ { "busId", JsonValue (bus3) }, { "outputDevice", JsonValue ("Sorties 3-4") }, { "outputChannel", JsonValue (2) } })));
        // affectations distinctes des pistes + départ vers un bus
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (1) }, { "field", JsonValue ("bus") }, { "value", JsonValue (1) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (2) }, { "field", JsonValue ("bus") }, { "value", JsonValue (2) } })));
        assert (core.command ("setTrack", commandPayload ({ { "index", JsonValue (3) }, { "field", JsonValue ("bus") }, { "value", JsonValue (3) } })));
        assert (core.command ("addSend", commandPayload ({ { "index", JsonValue (1) }, { "busId", JsonValue (bus2) }, { "db", JsonValue (-8.0) } })));
        assert (core.state.tracks[1].busId == bus1 && core.state.tracks[2].busId == bus2 && core.state.tracks[3].busId == bus3);

        auto obj = [] (const std::vector<std::pair<const char*, JsonValue>>& v) {
            JsonValue o (JsonValue::Type::Object);
            for (const auto& kv : v) o[kv.first] = kv.second;
            return o;
        };
        auto makeDoc = [&obj] (const std::vector<std::pair<std::string, JsonValue>>& pistes,
                               const std::vector<std::pair<std::string, JsonValue>>& bus,
                               bool avecBus = true) {
            JsonValue st (JsonValue::Type::Object);
            st["format"] = JsonValue ("ALPHAPROJ");
            JsonValue tr (JsonValue::Type::Array);
            for (const auto& e : pistes)
            {
                JsonValue t = e.second;
                if (! e.first.empty()) t["id"] = JsonValue (e.first);
                tr.array.push_back (t);
            }
            st["tracks"] = tr;
            if (avecBus)
            {
                JsonValue bs (JsonValue::Type::Array);
                for (const auto& e : bus)
                {
                    JsonValue b = e.second;
                    if (! e.first.empty()) b["id"] = JsonValue (e.first);
                    bs.array.push_back (b);
                }
                st["buses"] = bs;
            }
            JsonValue doc (JsonValue::Type::Object);
            doc["state"] = st;
            return doc;
        };
        auto toutes = [&obj] () {
            return std::vector<std::pair<std::string, JsonValue>> {
                { "", obj ({}) }, { "", obj ({}) }, { "", obj ({}) }, { "", obj ({}) } };
        };
        (void) toutes;
        auto busById = [&core] (const std::string& id) -> const BusState* {
            for (const auto& b : core.state.buses) if (b.id == id) return &b;
            return nullptr;
        };
        auto trackById = [&core] (const std::string& id) -> const TrackState* {
            for (const auto& t : core.state.tracks) if (t.id == id) return &t;
            return nullptr;
        };
        auto ordreBus = [&core] () {
            std::string out;
            for (const auto& b : core.state.buses) out += b.id + "|";
            return out;
        };
        auto note = [&core] (const char* fragment) {
            for (const auto& n : core.state.structureNotes)
                if (n.find (fragment) != std::string::npos) return true;
            return false;
        };
        const std::vector<std::pair<std::string, JsonValue>> pistes = {
            { idG, obj ({}) }, { idA, obj ({}) }, { idB, obj ({}) }, { idC, obj ({}) } };

        // ---- 1. RÉORGANISATION des bus : ordre inversé, un champ édité chacun
        assert (core.command ("replaceState", makeDoc (pistes, {
            { bus3, obj ({ { "volumeDb", JsonValue (-1.5) } }) },
            { bus2, obj ({ { "volumeDb", JsonValue (-2.5) } }) },
            { bus1, obj ({ { "volumeDb", JsonValue (-3.5) } }) },
            { bus0, obj ({ { "volumeDb", JsonValue (-0.5) } }) } })) );
        assert (core.state.buses.size() == 4);
        assert (ordreBus () == bus3 + "|" + bus2 + "|" + bus1 + "|" + bus0 + "|");   // ordre du document appliqué
        // chaque bus a reçu SON édition et conservé SES propriétés
        assert (std::abs (busById (bus3)->volumeDb + 1.5) < 1e-9 && busById (bus3)->name == "Sous mix");
        assert (busById (bus3)->outputDevice == "Sorties 3-4" && busById (bus3)->outputChannel == 2);
        assert (std::abs (busById (bus2)->volumeDb + 2.5) < 1e-9 && busById (bus2)->name == "Effets");
        assert (std::abs (busById (bus1)->volumeDb + 3.5) < 1e-9 && busById (bus1)->name == "Retours");
        assert (std::abs (busById (bus0)->volumeDb + 0.5) < 1e-9 && busById (bus0)->name == "Bus A");
        // les pistes suivent leur bus par ID : l'indice est résolu dans le NOUVEL ordre
        assert (trackById (idA)->busId == bus1 && trackById (idA)->bus == 2);
        assert (trackById (idB)->busId == bus2 && trackById (idB)->bus == 1);
        assert (trackById (idC)->busId == bus3 && trackById (idC)->bus == 0);
        assert (trackById (idA)->sends.size () == 1 && trackById (idA)->sends[0].busId == bus2
                && trackById (idA)->sends[0].bus == 1);
        assert (! note ("réaffectée au bus") && ! note ("n'existe plus"));
        assert (core.state.structureNotes.empty ());

        // ---- 2. DOCUMENT PARTIEL : deux bus sur quatre listés
        assert (core.command ("replaceState", makeDoc (pistes, {
            { bus2, obj ({ { "name", JsonValue ("Effets renommes") } }) },
            { bus0, obj ({}) } })) );
        assert (core.state.buses.size () == 4);                       // les bus non listés sont CONSERVÉS
        assert (busById (bus1) != nullptr && busById (bus3) != nullptr);
        assert (busById (bus3)->name == "Sous mix" && std::abs (busById (bus3)->volumeDb + 1.5) < 1e-9);
        assert (busById (bus1)->name == "Retours" && std::abs (busById (bus1)->volumeDb + 3.5) < 1e-9);
        assert (busById (bus2)->name == "Effets renommes");           // édition appliquée
        assert (note ("bus non listé(s) conservé(s)"));               // et l'écart est publié
        assert (! note ("réaffectée au bus"));                        // aucune référence cassée
        assert (trackById (idA)->busId == bus1 && trackById (idC)->busId == bus3);
        assert (trackById (idA)->bus == core.state.busIndexById (bus1));
        assert (trackById (idC)->bus == core.state.busIndexById (bus3));

        // ---- 3. ANCIEN document SANS identifiant de bus : appariement par nom
        {
            JsonValue st (JsonValue::Type::Object);
            st["format"] = JsonValue ("ALPHAPROJ");
            JsonValue tr (JsonValue::Type::Array);
            for (const auto& id : { idG, idA, idB, idC })
            {
                JsonValue t (JsonValue::Type::Object);
                t["id"] = JsonValue (id);
                tr.array.push_back (t);
            }
            st["tracks"] = tr;
            JsonValue bs (JsonValue::Type::Array);
            for (const char* nom : { "Bus A", "Retours", "Effets renommes", "Sous mix" })
            {
                JsonValue b (JsonValue::Type::Object);
                b["name"] = JsonValue (nom);          // aucun id : document antérieur à l'identité stable
                bs.array.push_back (b);
            }
            st["buses"] = bs;
            JsonValue doc (JsonValue::Type::Object);
            doc["state"] = st;
            assert (core.command ("replaceState", doc));
        }
        assert (core.state.buses.size () == 4);
        // les identifiants existants sont retrouvés par le nom, pas remplacés
        assert (ordreBus ().find (bus0) != std::string::npos && ordreBus ().find (bus1) != std::string::npos
                && ordreBus ().find (bus2) != std::string::npos && ordreBus ().find (bus3) != std::string::npos);
        assert (busById (bus1) != nullptr && busById (bus1)->name == "Retours");
        assert (busById (bus2) != nullptr && busById (bus2)->name == "Effets renommes");
        assert (busById (bus3) != nullptr && busById (bus3)->name == "Sous mix"
                && busById (bus3)->outputDevice == "Sorties 3-4");     // sortie physique conservée
        assert (trackById (idA)->busId == bus1 && trackById (idB)->busId == bus2 && trackById (idC)->busId == bus3);
        assert (trackById (idA)->sends.size () == 1 && trackById (idA)->sends[0].busId == bus2);

        // ---- 4. CLÉ DÉCLARÉE vs ABSENTE sur un bus + bus réellement nouveau
        assert (core.command ("replaceState", makeDoc (pistes, {
            { bus0, obj ({ { "mute", JsonValue (true) }, { "volumeDb", JsonValue (-9.0) } }) },
            { bus1, obj ({}) },
            { bus2, obj ({}) },
            { bus3, obj ({}) },
            { "",   obj ({ { "name", JsonValue ("Bus ajoute") }, { "channelType", JsonValue ("fx") } }) } })) );
        assert (core.state.buses.size () == 5);
        const BusState* ajoute = nullptr;
        for (const auto& b : core.state.buses) if (b.name == "Bus ajoute") ajoute = &b;
        assert (ajoute != nullptr && ! ajoute->id.empty () && ajoute->channelType == "fx");
        assert (std::abs (busById (bus0)->volumeDb + 9.0) < 1e-9 && busById (bus0)->mute);   // champs déclarés appliqués
        assert (busById (bus1)->name == "Retours" && std::abs (busById (bus1)->volumeDb + 3.5) < 1e-9);
        assert (trackById (idA)->busId == bus1 && trackById (idC)->busId == bus3);

        std::cout << "  12.13 bus dans replaceState : réorganisation, document partiel (bus conservés),\n"
                     "        ancien document sans id (appariement par nom), clé déclarée/absente, nouveau bus : OK\n";
    }

    std::cout << "corrections complémentaires du point 1 (architecture pistes/dossiers/références) :\n"
                 "  cycles de dossiers refusés et réparés, ids stables et uniques, suppressions\n"
                 "  nettoyées, bus à identité stable, 12 types vérifiés, instantanés et fusion,\n"
                 "  replaceState apparié par identifiant stable : PASS\n";
}

int main()
{
    testJ2JsonAndProject();
    testJ2UnlimitedHistoryReal();
    testJ2EditingAndPersistence();
    testJ3J4AutomationAndDsp();
    testJ5J6MidiPrefsVideo();
    testAuditHardening();
    testAuditV6ExtendedModel();
    testAuditDisponibilite();
    testSyncC1C3();
    testCycle2C4C8Transport();
    testPoint1TracksAndChannels();
    testPoint1FinalStableRouting();
    testPoint1ComplementaryArchitecture();
    std::cout << "OK — noyau C++ J2→J6 + audit v6 + disponibilité + sync C1/C2/C3 + cycle 2 + point 1 (pistes/canaux)\n"
                 "  + corrections complémentaires du point 1 (architecture pistes/dossiers/références) : 12 groupes de tests PASS.\n";
    return 0;
}
