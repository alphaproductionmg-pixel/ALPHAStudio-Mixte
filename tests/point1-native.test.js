'use strict';
/* POINT 1 — pistes et canaux : non-régression du pont natif et de l'interface.
   Vérifie que l'identité RÉELLE des canaux (type, id unique, mono, phase,
   routage, départs avec cible) survit au trajet moteur → interface → modèle,
   et que les commandes de type/routage/départs sont réellement envoyées. */
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { createHarness } = require('./support/harness.js');

const ROOT = path.resolve(__dirname, '..');
const read = (p) => fs.readFileSync(path.join(ROOT, p), 'utf8');
const clone = (o) => JSON.parse(JSON.stringify(o));

function fx() {
  return {
    eqEnabled: false,
    eq: [
      { freq: 100, gainDb: 0, q: 0.707, enabled: true, lowShelf: true, highShelf: false },
      { freq: 500, gainDb: 0, q: 0.707, enabled: true, lowShelf: false, highShelf: false },
      { freq: 2400, gainDb: 0, q: 0.707, enabled: true, lowShelf: false, highShelf: false },
      { freq: 8000, gainDb: 0, q: 0.707, enabled: true, lowShelf: false, highShelf: true }
    ],
    dynamics: { thresholdDb: -18, ratio: 3, attackMs: 5, releaseMs: 80, makeupDb: 0, enabled: false }
  };
}

function baseTrack(i, over) {
  return Object.assign({
    id: 'native_' + i,
    name: 'Piste ' + i,
    colour: '#4f7fa8',
    volumeDb: -6, pan: 0, mute: false, solo: false, arm: false, instrument: false,
    bus: 0, sendDb: 0, fx: fx(), clips: [], midiNotes: [], automation: [],
    channelType: 'audio', mono: false, phaseInvert: false, outputDevice: '',
    midiChannel: 1, inputChannel: 0, sends: [], inserts: [], quickControls: [],
    height: 64, visible: true, frozen: false, locked: false,
    transposeSemitones: 0, delaySamples: 0, outputChannel: 0
  }, over || {});
}

function makeSnapshot() {
  return {
    schema: 2, format: 'ALPHAPROJ', name: 'Test POINT 1',
    createdUtc: '', modifiedUtc: '', bpm: 120, masterDb: 0,
    looping: false, metronome: false, loopStartBars: 1, loopEndBars: 9,
    punchEnabled: false, punchInBars: 1, punchInEnabled: false, punchOutBars: 9, punchOutEnabled: false,
    precountBars: 1, latencyMs: 0,
    tracks: [
      baseTrack(0, {
        id: 'native_7', name: 'VOIX LEAD', kind: 'audio', channelType: 'audio',
        mono: true, phaseInvert: true, outputDevice: 'Sous-mix Voix', inputChannel: 4,
        sends: [
          { bus: 2, db: -6, preFader: true, enabled: true, targetTrack: 3 },
          { bus: 1, db: -12, preFader: false, enabled: false, targetTrack: -1 }
        ]
      }),
      baseTrack(1, { id: 'native_9', name: 'SYNTH', kind: 'instrument', channelType: 'instrument', midiChannel: 7 }),
      baseTrack(2, { id: 'native_12', name: 'SORTIE MIDI', kind: 'midi', channelType: 'midi', midiChannel: 3 }),
      baseTrack(3, { id: 'native_3', name: 'FX Réverb', kind: 'fx', channelType: 'fx' }),
      baseTrack(4, { id: 'native_5', name: 'Sous-mix Voix', kind: 'group', channelType: 'group' }),
      baseTrack(5, { id: 'native_1', name: 'Repères', kind: 'marker', channelType: 'marker' })
    ],
    buses: [
      { index: 0, name: 'Bus A', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { index: 1, name: 'Bus B', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { index: 2, name: 'Bus C', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { index: 3, name: 'Bus D', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { index: 4, name: 'Bus E', volumeDb: -3, pan: 0, mute: false, solo: false, mono: true, outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { index: 5, name: 'Bus F', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] }
    ],
    markers: [], media: [], templates: [], preferences: {}, controlRoom: {},
    positionBars: 1, playing: false, recording: false,
    sampleRate: 48000, device: 'Carte simulée', status: 'Moteur POINT 1 prêt',
    projectPath: '', autosavePath: '', projectLengthBars: 84,
    history: [], historyCount: 0, historyIndex: 0, canUndo: false, canRedo: false, dirty: false,
    videoEnabled: false, videoPolicy: 'after_final_confirmed_test'
  };
}

async function ready() {
  const h = createHarness({ nativeBridge: true });
  h.runTimers(0);
  assert.equal(h.native.calls[0].name, 'getState');
  const snapshot = makeSnapshot();
  h.native.completeNative(snapshot);
  await h.flush();
  return { h, snapshot };
}

test('point1a — identité RÉELLE des canaux publiée à l’interface (aucun type générique)', async () => {
  const { h } = await ready();
  const rows = h.A.TRACKS.slice(4);
  assert.equal(rows.length, 6);
  assert.deepEqual(rows.map((t) => t.kind),
    ['audio', 'instrument', 'midi', 'fx', 'group', 'marker']);
  assert.deepEqual(rows.map((t) => t.id),
    ['native_7', 'native_9', 'native_12', 'native_3', 'native_5', 'native_1']);
  // mono, phase, routage et canal MIDI du modèle sont visibles de l'UI.
  assert.equal(rows[0].mon, true);
  assert.equal(rows[0].phase, true);
  assert.equal(rows[0].out, 'Sous-mix Voix');
  assert.equal(rows[0].inch, 4);
  assert.equal(rows[1].midich, 7);
  assert.equal(rows[2].midich, 3);
  // Les départs réels (niveau, prise, cible) sont publiés.
  assert.equal(rows[0].sends.length, 2);
  assert.equal(rows[0].sends[0].targetTrack, 3);
  assert.equal(rows[0].sends[0].preFader, true);
  assert.equal(rows[0].sends[1].enabled, false);
  h.native.completeNative(makeSnapshot());
  await h.flush();
});

test('point1b — id unique de bout en bout : clips et commits référencent l’id du modèle', async () => {
  const { h, snapshot } = await ready();
  // Les parties (clips) référencent l'id UNIQUE, pas un id d'index.
  snapshot.tracks[0].clips = [{ id: 'clip-1', name: 'Prise', media: 'Media/V.wav', startBars: 5, lenBars: 4, offsetBars: 0, loop: false }];
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(snapshot);
  // le snapshot enrichi doit être APPLIQUÉ avant l'édition UI (chaîne de
  // promesses nativeCall → then → applyState : plusieurs ticks).
  for (let k = 0; k < 6; k++) await h.flush();
  assert.equal(h.A.PARTS.length, 1);
  assert.equal(h.A.PARTS[0].track, 'native_7');
  // Un commit UI renvoie l'id unique et les champs étendus normalisés.
  h.A.PARTS[0].start = 6;
  h.document.dispatchEvent({ type: 'pointerup', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.equal(reps.length, 1);
  const st = reps[0].data.state;
  assert.equal(st.tracks[0].id, 'native_7');
  assert.equal(st.tracks[0].channelType, 'audio');
  assert.equal(st.tracks[0].mono, true);
  assert.equal(st.tracks[0].phaseInvert, true);
  assert.equal(st.tracks[0].outputDevice, 'Sous-mix Voix');
  assert.equal(st.tracks[0].inputChannel, 4);
  assert.equal(st.tracks[0].sends[0].targetTrack, 3);
  assert.equal(st.tracks[1].channelType, 'instrument');
  assert.equal(st.tracks[3].channelType, 'fx');
  assert.equal(st.tracks[4].channelType, 'group');
  assert.equal(st.tracks[0].clips[0].startBars, 6);
  h.native.completeNative(makeSnapshot());
  await h.flush();
});

test('point1c — clamp DYNAMIQUE : 6 bus publiés, indice de bus hors 0-3 conservé', async () => {
  const { h, snapshot } = await ready();
  snapshot.tracks[1].bus = 5;
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(snapshot);
  await h.flush();
  h.A.PARTS.length = 0;
  h.document.dispatchEvent({ type: 'change', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.ok(reps.length >= 1);
  const st = reps[reps.length - 1].data.state;
  assert.equal(st.tracks[1].bus, 5);   // l'ancien clamp 0-3 l'aurait ramené à 3
  assert.equal(st.buses.length, 6);
  h.native.completeNative(makeSnapshot());
  await h.flush();
});

test('point1d — commandes RÉELLES de canal : type, routage, mono, phase, départs', async () => {
  const { h } = await ready();
  assert.equal(typeof h.A.nativeSetType, 'function');
  assert.equal(typeof h.A.nativeRoute, 'function');
  assert.equal(typeof h.A.nativeSend, 'function');
  assert.equal(typeof h.A.nativeAddSend, 'function');
  assert.equal(typeof h.A.nativeRemoveSend, 'function');
  assert.equal(typeof h.A.nativeBusRouting, 'function');

  h.A.nativeSetType(4, 'group');
  h.A.nativeRoute(0, { outputDevice: 'Sous-mix Voix', midiChannel: 2, inputChannel: 6 });
  h.A.nativeSend(0, 0, { db: -3, preFader: true, enabled: true, targetTrack: 3 });
  h.A.nativeAddSend(1, { bus: 2, db: -9, targetTrack: 3 });
  h.A.nativeRemoveSend(1, 0);
  h.A.nativeBusRouting(5, { outputChannel: 2, outputDevice: 'Sortie 3-4' });
  const calls = h.native.calls.slice(1).map((c) => c.name);
  assert.deepEqual(calls,
    ['setChannelType', 'setTrackRouting', 'setSend', 'addSend', 'removeSend', 'setBusRouting']);
  const byName = (n) => h.native.calls.filter((c) => c.name === n).pop();
  assert.equal(byName('setChannelType').data.channelType, 'group');
  assert.equal(byName('setTrackRouting').data.inputChannel, 6);
  assert.equal(byName('setSend').data.targetTrack, 3);
  assert.equal(byName('setSend').data.sendIndex, 0);
  assert.equal(byName('addSend').data.db, -9);
  assert.equal(byName('removeSend').data.sendIndex, 0);
  assert.equal(byName('setBusRouting').data.outputChannel, 2);
  h.native.completeNative(makeSnapshot());
  await h.flush();
});

test('point1e — création de piste RÉELLE : le type choisi part au moteur (channelType)', async () => {
  const { h } = await ready();
  const before = h.native.calls.length;
  h.A.ACTIONS.addTrack('group');
  h.A.ACTIONS.addTrack('instrument');
  h.A.ACTIONS.addTrack('midi');
  const adds = h.native.calls.slice(before).filter((c) => c.name === 'addTrack');
  assert.equal(adds.length, 3);
  assert.deepEqual(adds.map((c) => c.data.channelType), ['group', 'instrument', 'midi']);
  // Aucune piste fantôme locale : la liste affichée vient de l'état moteur.
  assert.equal(h.A.TRACKS.slice(4).length, 6);
  h.native.completeNative(makeSnapshot());
  await h.flush();
});

test('point1f — architecture moteur : le graphe différencie réellement les canaux (statique Engine.h)', () => {
  const src = read('Engines/ALPHA-Studio/Source/Engine.h');
  // Rendu différencié par type (audio/instrument/MIDI/group-FX).
  assert.match(src, /renderModeForType/);
  assert.match(src, /if \(ct == "instrument"\) return 1;/);
  assert.match(src, /if \(ct == "midi"\) return 2;/);
  assert.match(src, /if \(ct == "group" \|\| ct == "fx"\) return 3;/);
  // MIDI réel : connexion MIDI du graphe vers les instruments qui l'acceptent.
  assert.match(src, /bool producesMidi\(\) const override \{ return true; \}/);
  assert.match(src, /AudioProcessorGraph::midiChannelIndex/);
  /* POINT 1 (finalisation) — §E : architecture MIDI temps réel horodatée.
     Le callback audio ne doit PLUS appeler sendMessageNow ni manipuler un
     MidiOutput brut : les notes passent par la FIFO sans verrou du
     répartiteur (AlphaMidiDispatch) pompée par un thread dédié. */
  assert.match(src, /class AlphaMidiDispatch/);
  assert.match(src, /d->push \(cs, stOn/);
  assert.match(src, /dispatch\.store \(t->channelType == "midi" \? &midiDispatch : nullptr\)/);
  const tsStart = src.indexOf('class TrackSource');
  const tsEnd = src.indexOf('class FaderProcessor');
  const trackSource = src.slice(tsStart, tsEnd);
  assert.ok(!/sendMessageNow\s*\(/.test(trackSource),
    'appel sendMessageNow interdit dans TrackSource (callback audio)');
  assert.ok(!/MidiOutput\*/.test(trackSource),
    'aucun pointeur brut MidiOutput dans TrackSource');
  // §M : publication RT sûre — plus d'abandon de bloc sur try-lock.
  assert.ok(!/SpinLock::ScopedTryLockType tl \(lock\);\s*\n\s*if \(! tl\.isLocked\(\)\) return;/.test(trackSource),
    'le try-lock ne doit plus abandonner le bloc audio');
  assert.match(trackSource, /dataRevision/);
  // Départs réels : nœud SendProcessor dédié, prise pré/post-fader, cible FX/Groupe.
  assert.match(src, /class SendProcessor/);
  assert.match(src, /syncSendNodes/);
  assert.match(src, /resolveSendTarget/);
  assert.match(src, /preFaderTap/);
  // Groupes réels : sommation par nom avec détection de cycle.
  assert.match(src, /findGroupTrack/);
  assert.match(src, /groupRouteCycles/);
  assert.match(src, /resolveTrackOutput/);
  // Propriétés de canal réelles appliquées (plus de setMono(false) forcé).
  assert.match(src, /t->fader->setMono \(t->mono\);/);
  assert.match(src, /b->fader->setMono \(b->mono\);/);
  assert.match(src, /invert\.store \(t->phaseInvert\);/);
  // Bus dynamiques (le projet n'est plus limité à 4 bus fixes).
  assert.match(src, /Bus\* createBus/);
  assert.match(src, /void removeBus/);
  // Inserts de bus réels + plafond cohérent avec le modèle (8).
  assert.match(src, /reconcileBusInsertsWithCore/);
  assert.match(src, /8 inserts maximum/);
  assert.ok(!/6 inserts maximum/.test(src), 'plafond d’inserts moteur incohérent avec le modèle');
  // Le faux départ « volume + sendDb » sur le fader a disparu.
  assert.ok(!/decibelsToGain \(t->volDb \+ t->sendDb/.test(src),
    'faux départ sendDb encore additionné au fader');
  assert.match(src, /decibelsToGain \(t->volDb, -60\.0f\)/);
  // MIDI CC 11/1 pilotent les départs RÉELS (setSend), plus le scalaire seul.
  assert.match(src, /cc == 11 \|\| cc == 1/);
  assert.match(src, /dispatchCore \("setSend", r, false\)/);
  // Identité publiée : id unique et type réel dans stateJson.
  assert.match(src, /t\["kind"\] = alpha::JsonValue/);
});

test('point1g — synchronisation non destructive : syncCoreFromEngine préserve l’identité (statique)', () => {
  const src = read('Engines/ALPHA-Studio/Source/Engine.h');
  // La base repart de l'entrée du modèle qui porte le MÊME IDENTIFIANT (et non
  // de l'entrée à la même position) puis recopie les champs réels du moteur.
  assert.match(src, /const int base = coreTrackIndexOf \(t->id\);/);
  assert.match(src, /if \(base >= 0\) ts = core\.state\.tracks\[\(size_t\) base\];/);
  assert.ok(!/if \(ti < core\.state\.tracks\.size\(\)\) ts = core\.state\.tracks\[ti\];/.test(src),
    'appariement positionnel moteur/modèle encore présent dans syncCoreFromEngine');
  // Les listes du moteur suivent le modèle PAR IDENTITÉ (plus au nombre).
  assert.match(src, /void reconcileTracksWithCore\(\)/);
  assert.match(src, /reconcileTracksWithCore\(\);/);
  assert.match(src, /int coreTrackIndexOf \(const String& trackId\) const/);
  assert.match(src, /int coreBusIndexOf \(const String& busId\) const/);
  // Supprimer un canal détache ses voies d'enregistrement (pas de pointeur libéré).
  assert.match(src, /void detachRecordingLanesOf \(Track\* t\)/);
  assert.match(src, /detachRecordingLanesOf \(t\);/);
  // Les inserts sont comparés par identité de greffon, pas seulement par nombre.
  // CORRECTIONS POINT 1 (inserts de bus) : la comparaison d'identité décide de
  // la CONSERVATION des instances (conserverInsertsDeclares appelle
  // sameInserts), et l'état réel (bypass, paramètres, état binaire) est ensuite
  // appliqué aux instances conservées — vérifié comportementalement par
  // T23→T28 du harnais natif.
  assert.match(src, /sameInserts \(loaded, wanted\)/);
  assert.match(src, /conserverInsertsDeclares \(t->inserts, wanted\)/);
  assert.match(src, /conserverInsertsDeclares \(b->inserts, wanted\)/);
  assert.match(src, /applyInsertStateToProcessor \(b->inserts\[k\], wanted\[k\]\)/);
  assert.match(src, /ts\.channelType = t->channelType\.toStdString\(\);/);
  assert.match(src, /ts\.sends = t->sends;/);
  assert.match(src, /ts\.syncChannelFlags\(\);/);
  // applyCoreState applique type, mono, phase, routage et départs au moteur.
  assert.match(src, /t->channelType = alphaString \(cs\.channelType\);/);
  assert.match(src, /t->sends = cs\.sends;/);
  assert.match(src, /syncSendNodes \(t->sendGains, t->sends\);/);
  assert.match(src, /void reconcileBusesWithCore\(\)/);
  assert.match(src, /reconcileBusesWithCore\(\);/);
  assert.ok(!/while \(buses\.size\(\) < core\.state\.buses\.size\(\)\) createBus\(\);/.test(src),
    'les bus du moteur ne doivent plus suivre le modèle au nombre');
  // setChannelType est structurel : retiré de la liste des commandes NON
  // structurelles (needsStructural renvoie false pour cette liste), il retombe
  // sur return true → clips réellement retirés des canaux sommants.
  const nsStart = src.indexOf('static bool needsStructural');
  const struct = src.slice(nsStart, nsStart + 2600);
  assert.ok(!struct.includes('"setChannelType"'),
    'setChannelType ne doit plus figurer dans la liste des commandes non structurelles');
  assert.match(struct, /return true;/);
  // Le format .alpha conserve identité et routage.
  assert.match(src, /te->setAttribute \("type", t->channelType\);/);
  assert.match(src, /t->channelType = te->getStringAttribute \("type", "audio"\);/);
  assert.match(src, /createNewChildElement \("SEND"\)/);
  // Le .alpha embarque l'état INTÉGRAL du modèle (notes MIDI, automation, FX,
  // instantanés, disposition) et le restaure en priorité au chargement.
  assert.match(src, /createNewChildElement \("STATE"\)/);
  assert.match(src, /alpha::stateToJson \(buildStateFromEngine\(\)\)\.dump\(\)/);
  assert.match(src, /xml->getChildByName \("STATE"\)/);
  // La commande mono du Control Room reste branchée (non-régression disponibilité).
  assert.match(src, /master->setMono \(core\.state\.controlRoom\.mono\)/);
});
