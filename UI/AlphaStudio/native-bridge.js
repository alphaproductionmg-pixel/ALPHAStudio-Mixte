/* ALPHA Studio — pont natif JUCE 8 / WebView2 (J2→J6).
   Le fichier est inséré après l'interface et avant le repli Web Audio J1.
   Il n'active ALPHA_NATIVE que si WebView2 a injecté window.__JUCE__.backend. */
(function () {
  'use strict';
  const A = window.ALPHA;
  const juce = window.__JUCE__;
  const backend = juce && juce.backend;
  if (!A || !A.ACTIONS || !backend ||
      typeof backend.emitEvent !== 'function' ||
      typeof backend.addEventListener !== 'function') return;

  /* Mode application native : une seule barre de titre (Windows), pas de menu
     contextuel navigateur ni de raccourcis Retour/Suivant/Imprimer/Enregistrer sous. */
  function installNativeShell() {
    document.documentElement.dataset.alphaNative = '1';
    document.addEventListener('contextmenu', function (event) {
      if (event && event.preventDefault) event.preventDefault();
    }, true);
    window.addEventListener('keydown', function (event) {
      if (!event) return;
      const key = String(event.key || '').toLowerCase();
      const editable = !!(event.target && event.target.closest &&
        event.target.closest('input,textarea,select,[contenteditable="true"]'));
      const browserNavigation = event.altKey && (key === 'arrowleft' || key === 'arrowright');
      const browserReload = (event.ctrlKey || event.metaKey) && key === 'r';
      const browserFind = (event.ctrlKey || event.metaKey) && key === 'f';
      const browserDevTools = key === 'f12';
      const browserBackspace = key === 'backspace' && !editable &&
        !event.altKey && !(event.ctrlKey || event.metaKey);
      if (browserNavigation || browserReload || browserFind || browserDevTools || browserBackspace) {
        if (event.preventDefault) event.preventDefault();
        if (!browserBackspace && event.stopImmediatePropagation) event.stopImmediatePropagation();
      }
    }, true);
  }
  installNativeShell();

  /* Protocole natif JUCE 8 : un événement __juce__invoke avec params=[commande, données],
     puis un événement __juce__complete { promiseId, result }. Le module JS JUCE n'est pas
     importé dans le HTML autonome : le pont implémente ici son petit gestionnaire de promesses. */
  const NATIVE_TIMEOUT_MS = 15000;
  const pending = new Map();
  let promiseId = 0;
  backend.addEventListener('__juce__complete', (event) => {
    if (!event) return;
    const id = Number(event.promiseId);
    const entry = pending.get(id);
    if (!entry) return; // réponse tardive, doublon ou identifiant inconnu.
    pending.delete(id);
    if (entry.timer !== null && typeof clearTimeout === 'function') clearTimeout(entry.timer);
    if (event.error) entry.reject(new Error(String(event.error)));
    else entry.resolve(event.result);
  });
  const nativeCall = (name, data) => new Promise((resolve, reject) => {
    const id = promiseId++;
    const entry = { resolve, reject, timer: null };
    if (typeof setTimeout === 'function') {
      entry.timer = setTimeout(() => {
        if (!pending.delete(id)) return;
        reject(new Error('Réponse native absente pour « ' + name + ' ».'));
      }, NATIVE_TIMEOUT_MS);
    }
    pending.set(id, entry);
    try {
      backend.emitEvent('__juce__invoke', {
        name: 'alphaCommand',
        params: [name, data || {}],
        resultId: id
      });
    } catch (error) {
      if (pending.delete(id) && entry.timer !== null && typeof clearTimeout === 'function') clearTimeout(entry.timer);
      reject(error);
    }
  });

  const num = (value, fallback) => {
    const n = Number(value);
    return Number.isFinite(n) ? n : (Number.isFinite(Number(fallback)) ? Number(fallback) : 0);
  };
  const clamp = (value, low, high, fallback) => Math.min(high, Math.max(low, num(value, fallback)));
  const clone = (value) => JSON.parse(JSON.stringify(value));
  const parseSnapshot = (value) => {
    if (!value) return null;
    if (typeof value === 'string') {
      try { return JSON.parse(value); } catch (e) { return null; }
    }
    return typeof value === 'object' ? value : null;
  };
  /* POINT 1 (finalisation) — alignement RÉEL 1:1 sur les canaux publiés par
     le moteur : les 12 types (audio, instrument, midi, group, fx, folder,
     marker, tempo, arrange, ruler, video, automation) sont des canaux à part
     entière du modèle ; applyState affiche exactement snapshot.tracks à
     partir de la ligne 4. Exclure un type ici décalerait l'association
     ligne ↔ piste (clips commités sur la mauvaise piste). Aucune exclusion. */
  const trackRows = () => (A.TRACKS || []).filter((t, i) => i >= 4 && !!t);
  /* POINT 1 — résolution par POSITION RÉELLE : l'id publié par le moteur est
     unique (« native_N » avec N quelconque après suppressions/duplications) ;
     le chiffre de l'id n'est plus jamais pris pour l'indice du canal — seule
     la position dans l'état publié fait foi. */
  const nativeIndex = (id) => {
    const key = String(id || '');
    const list = (lastSnapshot && lastSnapshot.tracks) || [];
    for (let i = 0; i < list.length; i++) if (String(list[i].id || '') === key) return i;
    const rows = trackRows();
    for (let i = 0; i < rows.length; i++) if (String(rows[i].id || '') === key) return i;
    /* CORRECTIONS POINT 1 — le chiffre d'un identifiant n'est JAMAIS pris
       pour un indice : un identifiant inconnu (piste supprimée, id périmé)
       vaut -1, pas « la piste qui se trouve à ce rang ». Résoudre un id
       disparu sur une autre piste faisait agir les commandes (suppression,
       duplication, routage, départ) sur le mauvais canal. */
    return -1;
  };
  const selectedIndex = () => Math.max(0, nativeIndex(A.state && A.state.selectedTrack));
  let lastSnapshot = null;
  let lastUiSignature = '';
  let lastHistorySignature = '';
  let lastProjectSignature = '';
  let lastMarkersSignature = '';
  let lastKeyCommandsSignature = '';
  let lastWorkspacesSignature = '';
  let applyingState = false;
  let commitTimer = null;
  let initialRequestDone = false;

  /* C1 — normalisation SANS PERTE : la piste est clonée intégralement
     (inserts VST3, sends, quickControls, channelType, routage, height,
     visible, frozen, locked, transpose, delay… survivent), seules les
     mesures publiées par le moteur (niveaux, startBars d'affichage) sont
     retirées et les champs connus renormalisés. */
  const TRACK_LIVE_KEYS = ['levelL', 'levelR', 'peak', 'lufs', 'startBars'];
  function normaliseTrack(t, i) {
    t = t || {};
    const out = clone(t);
    TRACK_LIVE_KEYS.forEach((k) => { delete out[k]; });
    out.clips = (t.clips || []).map((c, ci) => ({
      id: String((c && c.id) || ('nativeClip_' + i + '_' + ci)),
      name: String((c && c.name) || 'Audio'),
      media: String((c && c.media) || ''),
      startBars: clamp(c && c.startBars, 1, 100000, 1),
      lenBars: clamp(c && (c.lengthBars !== undefined ? c.lengthBars : c.lenBars), 0.001, 100000, 1),
      offsetBars: clamp(c && c.offsetBars, 0, 100000, 0),
      loop: !!(c && c.loop)
    })).sort((a, b) => a.startBars - b.startBars);
    /* POINT 1 — l'ID UNIQUE du modèle est conservé (l'ancien id d'index
       fabriqué entrait en collision après suppression/duplication). */
    out.id = String(t.id || ('native_' + i));
    out.name = String(t.name || ('Audio ' + (i + 1)));
    out.colour = String(t.colour || '#4f7fa8');
    out.volumeDb = clamp(t.volumeDb, -60, 12, -6);
    out.pan = clamp(t.pan, -1, 1, 0);
    out.mute = !!t.mute; out.solo = !!t.solo; out.arm = !!t.arm;
    out.instrument = !!t.instrument;
    /* POINT 1 — clamp DYNAMIQUE : le projet peut déclarer plus de 4 bus.
       CORRECTIONS COMPLÉMENTAIRES POINT 1 — l'identité stable du bus (busId)
       est conservée à l'aller-retour : c'est elle qui fait foi côté modèle,
       l'indice n'est qu'un cache (un bus supprimé/réordonné ne déplace plus
       une piste vers un autre bus en silence). */
    const busCount = Math.max(1, ((lastSnapshot && lastSnapshot.buses) || []).length);
    out.bus = Math.round(clamp(t.bus, 0, busCount - 1, 0));
    /* Le champ n'est ajouté QUE si le projet publie une identité de bus : un
       ancien projet sans busId reste strictement inchangé et replaceState
       conserve alors l'identité réelle déjà présente dans le modèle (un champ
       vide envoyé l'aurait écrasée). */
    if (String(t.busId || '')) out.busId = String(t.busId);
    out.sendDb = clamp(t.sendDb, -60, 12, 0);
    out.fx = clone(t.fx || {});
    out.midiNotes = clone(t.midiNotes || []);
    out.automation = clone(t.automation || []);
    /* POINT 1 — identité et routage RÉELS du canal normalisés sans perte :
       type exact, mono, inversion de phase, destination (Groupe/Bus),
       canaux MIDI et entrée physique, départs auxiliaires validés. */
    const NATIVE_CHANNEL_TYPES = ['audio', 'instrument', 'midi', 'group', 'fx', 'marker',
      'folder', 'video', 'tempo', 'arrange', 'ruler', 'automation'];
    out.channelType = NATIVE_CHANNEL_TYPES.indexOf(t.channelType) >= 0 ? t.channelType : 'audio';
    out.mono = !!t.mono;
    out.phaseInvert = !!t.phaseInvert;
    out.outputDevice = String(t.outputDevice || '');
    /* POINT 1 (finalisation) — identités de routage STABLES conservées :
       destination par id de piste et appartenance à un dossier survivent à
       l'aller-retour UI ↔ moteur (aucune propriété perdue, §P). */
    out.outputTrackId = String(t.outputTrackId || '');
    out.parent = String(t.parent || '');
    out.midiChannel = Math.round(clamp(t.midiChannel, 1, 16, 1));
    out.inputChannel = Math.round(clamp(t.inputChannel, 0, 64, 0));
    out.sends = (Array.isArray(t.sends) ? t.sends : []).map((sd) => {
      const os = {
        bus: Math.round(clamp(sd && sd.bus, 0, Math.max(0, busCount - 1), 0)),
        db: clamp(sd && sd.db, -60, 12, -60),
        preFader: !!(sd && sd.preFader),
        enabled: sd ? sd.enabled !== false : true,
        targetTrack: Math.round(num(sd && sd.targetTrack, -1)),
        /* POINT 1 (finalisation) — cible du départ par ID STABLE : conservée
           à l'aller-retour ; le moteur la résout en indice à chaque
           reconstruction (suppressions/duplications sans corruption). */
        targetId: String((sd && sd.targetId) || '')
      };
      /* CORRECTIONS COMPLÉMENTAIRES POINT 1 — bus de destination par ID STABLE,
         conservé lui aussi à l'aller-retour (l'indice seul glissait vers un
         autre bus après suppression/réordonnancement). Ajouté uniquement s'il
         existe : aucun champ vide inventé dans un ancien projet. */
      if (String((sd && sd.busId) || '')) os.busId = String(sd.busId);
      return os;
    });
    return out;
  }
  /* C1 — le projet renvoyé au moteur est un PASS-THROUGH du snapshot :
     keyCommands, tempoEvents, signatures, workspaces, snapshots, recents,
     logicalRules, midiModifiers, pluginFolders, info (auteur/timecode),
     layout… sont restitués tels que publiés. Seules les clés purement
     natives (historique, appareils, compteurs, affichage) sont retirées :
     elles n'appartiennent pas au modèle de projet. */
  const NON_PROJECT_KEYS = [
    'history', 'historyCount', 'historyIndex', 'canUndo', 'canRedo', 'dirty',
    'status', 'device', 'sampleRate', 'audioDeviceTypes', 'asioAvailable',
    'currentDeviceType', 'audioError', 'inputDeviceName', 'outputDeviceName',
    'deviceName', 'deviceTypeName', 'deviceSampleRate', 'bufferSizeSamples',
    'inputLatencySamples', 'outputLatencySamples', 'hasControlPanel',
    'projectPath', 'autosavePath', 'videoPolicy', 'commandResult',
    'masterLevelL', 'masterLevelR', 'masterPeak', 'masterLufs',
    'fontScale', 'uiScale', 'dpiScale', 'devicePixelRatio', 'appVersion',
    'safeArea', 'playing', 'recording',
    /* POINT 1 (finalisation) — mesures natives publiées pour l'affichage et
       la vérification (§J/§K/§E/§N) : elles ne font pas partie du projet. */
    'routingIssues', 'recordingLanes', 'midiDispatchSent', 'midiDispatchDropped',
    /* CORRECTIONS COMPLÉMENTAIRES POINT 1 — réparations structurelles
       réellement effectuées par le noyau (cycle de dossiers coupé, référence
       de bus disparue réaffectée, identifiant dupliqué régénéré…). Elles sont
       publiées pour l'affichage, pas renvoyées dans le projet. */
    'structureIssues'
  ];
  function normaliseProject(snapshot) {
    snapshot = snapshot || {};
    const base = clone(snapshot);
    NON_PROJECT_KEYS.forEach((k) => { delete base[k]; });
    const loopStart = clamp(snapshot.loopStartBars, 1, 100000, 1);
    const punchIn = clamp(snapshot.punchInBars, 1, 100000, 1);
    base.schema = 2;
    base.format = 'ALPHAPROJ';
    base.name = String(snapshot.name || 'Projet ALPHA Studio');
    base.createdUtc = String(snapshot.createdUtc || '');
    base.bpm = clamp(snapshot.bpm, 20, 300, 120);
    base.masterDb = clamp(snapshot.masterDb, -60, 12, 0);
    base.looping = !!snapshot.looping;
    base.metronome = !!snapshot.metronome;
    base.loopStartBars = loopStart;
    base.loopEndBars = Math.max(loopStart + 0.01, clamp(snapshot.loopEndBars, 1, 100000, 9));
    base.punchEnabled = !!snapshot.punchEnabled;
    /* cycle 2 (demande 6) — Punch In/Out réels : les deux interrupteurs
       indépendants du moteur sont restitués tels que publiés. */
    base.punchInEnabled = !!snapshot.punchInEnabled;
    base.punchOutEnabled = !!snapshot.punchOutEnabled;
    base.punchInBars = punchIn;
    base.punchOutBars = Math.max(punchIn, clamp(snapshot.punchOutBars, 1, 100000, 9));
    base.precountBars = clamp(snapshot.precountBars, 0, 8, 1);
    base.latencyMs = clamp(snapshot.latencyMs, 0, 500, 0);
    base.tracks = (snapshot.tracks || []).map(normaliseTrack);
    base.buses = clone(snapshot.buses || []);
    base.markers = clone(snapshot.markers || []);
    base.templates = clone(snapshot.templates || []);
    base.preferences = clone(snapshot.preferences || {});
    base.controlRoom = clone(snapshot.controlRoom || {});
    base.videoEnabled = false;
    return base;
  }
  function buildProjectState() {
    if (!lastSnapshot) return null;
    const base = normaliseProject(lastSnapshot);
    const rows = trackRows().filter((t) => t && typeof t === 'object');
    /* CORRECTIONS POINT 1 (défaut prioritaire, côté pont) — APPARIEMENT PAR
       IDENTITÉ, JAMAIS PAR INDICE. Chaque ligne de l'interface était associée
       au canal publié au MÊME INDICE (`lastSnapshot.tracks[i]`) et
       l'identifiant envoyé était celui de l'instantané (`src.id`) : dès que la
       liste affichée n'était plus exactement l'ordre publié (déplacement de
       piste, ligne d'affichage seule, projet vide avec sa ligne « Aucune
       piste »), le document remis au moteur donnait à un canal le nom, le
       type, le dossier, la destination, le bus et les départs d'UN AUTRE, et
       créait un canal fantôme pour une ligne qui n'en correspond à aucun.
       Règles appliquées ici :
         • une ligne retrouve SON canal par identifiant publié ;
         • les événements sont rattachés à la piste dont ils portent
           l'identifiant (plus à « la piste du même rang ») ;
         • une ligne sans canal publié (ligne d'affichage « Aucune piste »,
           voie locale du repli Web) n'est PAS envoyée : elle ne crée rien ;
         • un canal publié sans ligne affichée reste envoyé tel quel, sans
           édition inventée — aucune piste du projet ne disparaît du document ;
         • repli positionnel uniquement pour un instantané ancien qui ne
           publie aucun identifiant et une liste de même longueur. */
    const published = (lastSnapshot.tracks || []).map(normaliseTrack);
    const byId = Object.create(null);
    published.forEach((t) => {
      const k = String((t && t.id) || '');
      if (k && byId[k] === undefined) byId[k] = t;
    });
    const used = Object.create(null);
    const memeLongueur = published.length === rows.length;
    const projectParts = (A.PARTS || []).filter((p) => p && nativeIndex(p.track) >= 0);
    const clipsOf = (ownId, i) => projectParts.filter((p) => String(p.track) === ownId).map((p, ci) => {
      const c = p.nativeClip || {};
      return {
        id: String(p.nativeId || c.id || p.id || ('nativeClip_' + i + '_' + ci)),
        name: String(p.name || c.name || 'Audio'),
        media: String(p.media || c.media || ''),
        startBars: clamp(p.start, 1, 100000, 1),
        lenBars: clamp(p.len, 0.001, 100000, 1),
        offsetBars: clamp(p.offsetBars !== undefined ? p.offsetBars : c.offsetBars, 0, 100000, 0),
        loop: !!(p.loop !== undefined ? p.loop : c.loop)
      };
    }).sort((a, b) => a.startBars - b.startBars);
    const tracks = [];
    rows.forEach((t, i) => {
      const rowId = String((t && t.id) || '');
      let src = (rowId && byId[rowId] !== undefined && !used[rowId]) ? byId[rowId] : null;
      if (src) used[rowId] = true;
      else if (!rowId && memeLongueur && published[i] && !used[String(published[i].id || '')]) {
        src = published[i];                 // instantané ancien sans identifiant
        used[String(src.id || '')] = true;
      }
      if (!src) return;                     // ligne d'affichage : aucun canal
      const ownId = String(src.id || ('native_' + i));
      tracks.push(Object.assign({}, src, {
        /* POINT 1 — id unique conservé de bout en bout (UI → modèle) : c'est
           l'identité du canal APPARIÉ, jamais celle d'une autre ligne. */
        id: ownId,
        name: String(t.name || src.name),
        colour: String(t.color || t.colour || src.colour),
        volumeDb: clamp(t.db, -60, 12, src.volumeDb),
        pan: clamp(t.pan, -1, 1, src.pan),
        mute: !!t.mute, solo: !!t.solo, arm: !!t.rec,
        instrument: t.kind === 'midi' || t.kind === 'instrument' || src.instrument,
        clips: clipsOf(ownId, i)
      }));
    });
    published.forEach((t) => {
      const k = String((t && t.id) || '');
      if (!k || used[k]) return;
      tracks.push(t);                       // canal réel sans ligne affichée
    });
    base.tracks = tracks;
    if (A.state) {
      /* cycle 2 (C8) — A.state.tempo est une valeur d'AFFICHAGE synchronisée
         depuis le moteur (bpmAt à la position courante, carte de tempo
         intégrée) : elle n'est jamais renvoyée dans le projet. La source de
         vérité de bpm est le moteur (pass-through du snapshot) ; le renvoi
         systématique de l'ancienne version faisait dériver le BPM mémorisé
         dès qu'un événement de tempo existait après la mesure 1. */
      if (typeof A.state.cycle === 'boolean') base.looping = A.state.cycle;
      if (typeof A.state.click === 'boolean') base.metronome = A.state.click;
      if (A.state.cycleL !== undefined) base.loopStartBars = clamp(A.state.cycleL, 1, 100000, base.loopStartBars);
      if (A.state.cycleR !== undefined) base.loopEndBars = Math.max(base.loopStartBars + 0.01, clamp(A.state.cycleR, 1, 100000, base.loopEndBars));
      /* C2/C7 — les bascules locales Punch In/Out n'écrasent plus les
         positions réelles du moteur (setRecordingOptions) : elles restent
         un état d'affichage jusqu'à leur câblage moteur dédié. */
    }
    base.videoEnabled = false;
    return base;
  }
  function commitUiState() {
    commitTimer = null;
    if (applyingState || !lastSnapshot) return;
    const project = buildProjectState();
    if (!project) return;
    const signature = JSON.stringify(project);
    if (signature === lastProjectSignature) return;
    lastProjectSignature = signature;
    send('replaceState', { state: project });
  }
  function scheduleCommit() {
    if (applyingState || commitTimer !== null) return;
    if (typeof window.setTimeout === 'function') commitTimer = window.setTimeout(commitUiState, 60);
    else commitUiState();
  }

  /* cycle 2 (C10) — commandes qui atteignent Engine::command et modifient le
     projet ou le moteur : elles publient toutes un commandResult vérifiable.
     Les commandes traitées directement par Main.cpp (sélecteurs de fichiers,
     fenêtres natives, affichage, échelle UI) n'en publient pas : elles restent
     en envoi simple et leurs erreurs sont montrées par les fenêtres natives. */
  const ENGINE_CHECKED_COMMANDS = {
    play: 1, stop: 1, record: 1, cycle: 1, metronome: 1, tempo: 1, seek: 1,
    undo: 1, redo: 1, replaceState: 1, setStatus: 1,
    quantizeMidi: 1, removeEmptyTracks: 1, closeProject: 1, clearRecents: 1,
    applyTemplate: 1, newFromTemplate: 1, loadTemplate: 1,
    importMidiData: 1, importAudioData: 1, importProjectData: 1,
    setFixedTempo: 1, setTrackTempo: 1, setTempoMode: 1, setRecMode: 1,
    setAutoRead: 1, setAutoWrite: 1, setKeepVisible: 1, setAutoQuantize: 1,
    setRecordingOptions: 1, setKeyCommand: 1, removeKeyCommand: 1, resetKeyCommands: 1,
    storeWorkspace: 1, recallWorkspace: 1, deleteWorkspace: 1, setWorkspaceLock: 1,
    addMarker: 1, removeMarker: 1, renameMarker: 1, setMarkers: 1, markersFromSilences: 1,
    // mixage / pistes / événements / modèle étendu (toutes traitées par Engine::command)
    setFx: 1, setTrack: 1, setBus: 1, setSend: 1, addSend: 1, removeSend: 1,
    setMaster: 1, setControlRoom: 1, setPreferences: 1, setProjectInfo: 1,
    setMidiNotes: 1, setInsertBypass: 1, setInsertState: 1, resetMeters: 1,
    /* CORRECTIONS POINT 1 (inserts de bus) — TOUTES les commandes d'insert
       passent par le chemin vérifié : un succès affiché sans confirmation du
       moteur est interdit. setInsertParameter pilotait le modèle sans accusé
       vérifiable ; addInsert/removeInsert/moveInsert (pistes ET bus) sont
       réellement appliquées par le moteur (graphe audio) et leurs erreurs
       (greffon introuvable, indice invalide, bus inconnu) doivent remonter. */
    setInsertParameter: 1, addInsert: 1, removeInsert: 1, moveInsert: 1,
    addTrack: 1, removeTrack: 1, duplicateTrack: 1, setChannelType: 1,
    /* CORRECTIONS COMPLÉMENTAIRES POINT 1 — nouvelles commandes réelles du
       modèle : déplacement validé d'une piste (position + dossier) et
       création/suppression de bus à identité stable. Elles passent par le
       même chemin vérifié : aucun succès affiché sans confirmation du moteur. */
    moveTrack: 1, addBus: 1, removeBus: 1,
    setTrackRouting: 1, setTrackLayout: 1, setBusRouting: 1, setTrackColour: 1,
    addClip: 1, removeClip: 1, moveClip: 1, splitClip: 1, duplicateClip: 1,
    setClipStart: 1, setClipLength: 1, pasteClips: 1, stretchClip: 1,
    detectTransients: 1, importMedia: 1, removeMedia: 1, renameMedia: 1,
    addTempoEvent: 1, removeTempoEvent: 1, addSignature: 1, removeSignature: 1,
    storeSnapshot: 1, recallSnapshot: 1, deleteSnapshot: 1,
    storeLogicalRule: 1, deleteLogicalRule: 1, applyLogicalEdit: 1,
    storeMidiModifier: 1, deleteMidiModifier: 1,
    setQuickControl: 1, applyQuickControl: 1, clearMidiMonitor: 1,
    setUiLayout: 1, setTransportState: 1, addPluginFolder: 1, removePluginFolder: 1
  };
  /* Envoi rapporté : la réussite n'est jamais supposée — un échec réel
     (commandResult.ok === false ou pont en défaut) est affiché dans la barre
     d'état ET en infobulle avec le message réel du moteur. */
  function sendReported(name, data) {
    return sendChecked(name, data).then((r) => {
      if (!r.ok) {
        const message = 'Commande « ' + name + ' » en échec : ' + (r.error || 'raison inconnue');
        const status = document.getElementById('sbStatus');
        if (status) status.textContent = message;
        if (A.showToast) A.showToast(message + ' — rien n’a été modifié ni annoncé comme accompli.', 'ALPHA Studio');
      }
      return r.snapshot;
    });
  }

  function send(name, data) {
    if (ENGINE_CHECKED_COMMANDS[String(name)]) return sendReported(name, data);
    return nativeCall(name, data).then((result) => {
      const snapshot = parseSnapshot(result);
      if (snapshot && typeof snapshot === 'object') applyState(snapshot);
      return snapshot;
    }).catch((error) => {
      const message = 'Commande native « ' + name + ' » indisponible : ' +
                      ((error && error.message) || String(error));
      const status = document.getElementById('sbStatus');
      if (status) status.textContent = message;
      if (A.showToast) A.showToast(message, 'ALPHA Studio');
      return null;
    });
  }

  /* AUDIT v6 : envoi VÉRIFIÉ. Le moteur publie commandResult {seq, command, ok,
     error, detail} après chaque commande : la réussite n'est rapportée que si
     cette confirmation correspond à la commande envoyée. En cas d'échec, le
     snapshot reste disponible pour diagnostic mais ok vaut false. */
  function sendChecked(name, data) {
    /* R1 — purge du commit d'interface en attente AVANT la commande : sans
       cela, une commande projet pouvait partir avant le replaceState
       programmé (60 ms) et le moteur traitait la commande sur un état
       d'interface périmé, puis le commit écrasait le résultat de la commande. */
    if (commitTimer !== null) commitUiState();
    return nativeCall(name, data).then((result) => {
      const snapshot = parseSnapshot(result);
      if (snapshot && typeof snapshot === 'object') applyState(snapshot);
      const cr = (snapshot && snapshot.commandResult) || null;
      const confirmed = !!cr && String(cr.command) === String(name) && cr.ok === true;
      return {
        ok: confirmed,
        command: String(name),
        error: confirmed ? '' : String((cr && cr.error) || 'Commande non confirmée par le moteur'),
        detail: (cr && cr.detail) ? String(cr.detail) : '',
        status: (cr && cr.status) ? String(cr.status) : String((snapshot && snapshot.status) || ''),
        seq: cr ? Number(cr.seq) || 0 : 0,
        snapshot: snapshot
      };
    }).catch((error) => ({
      ok: false,
      command: String(name),
      error: 'Pont natif en échec : ' + ((error && error.message) || String(error)),
      detail: '', status: '', seq: 0, snapshot: null
    }));
  }

  /* POINT 1 — commandes natives publiques pour les propriétés de canal
     RÉELLES (utilisées par la table de mixage et l'inspecteur) : départ
     auxiliaire avec niveau, état, prise pré/post-fader et cible réelle
     (canal FX ou Groupe, sinon bus) ; conversion du type de canal
     (audio/instrument/midi/group/fx, structurelle côté moteur) ; routage
     réel (destination Groupe/Bus, canal MIDI, entrée physique). */
  A.nativeSend = function (idx, sendIdx, patch) {
    return send('setSend', Object.assign({ index: idx, sendIndex: sendIdx }, patch || {}));
  };
  A.nativeAddSend = function (idx, patch) {
    return send('addSend', Object.assign({ index: idx }, patch || {}));
  };
  A.nativeRemoveSend = function (idx, sendIdx) {
    return send('removeSend', { index: idx, sendIndex: sendIdx });
  };
  A.nativeSetType = function (idx, channelType) {
    /* POINT 1 (finalisation) — les deux clés sont transmises : « type »
       (clé historique du modèle) et « channelType » (clé du pont). Plus
       aucun risque de conversion silencieusement ignorée. */
    return send('setChannelType', { index: idx, type: channelType, channelType: channelType });
  };
  A.nativeRoute = function (idx, patch) {
    return send('setTrackRouting', Object.assign({ index: idx }, patch || {}));
  };
  A.nativeBusRouting = function (idx, patch) {
    return send('setBusRouting', Object.assign({ index: idx }, patch || {}));
  };
  /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volets 1 et 5) — déplacement RÉEL
     d'une piste validé par le moteur (position et/ou dossier). Un cycle de
     dossiers, un dossier inexistant ou une voie de timeline dans un dossier
     sont refusés par le noyau : l'erreur remonte à l'interface et rien n'est
     affiché comme accompli. */
  A.nativeMoveTrack = function (idx, patch) {
    return sendChecked('moveTrack', Object.assign({ index: idx }, patch || {}));
  };
  A.nativeAddBus = function (patch) { return sendChecked('addBus', patch || {}); };
  A.nativeRemoveBus = function (patch) { return sendChecked('removeBus', patch || {}); };

  function applyDisplayMetrics(snapshot) {
    const root = document.documentElement;
    if (!root || !root.style || typeof root.style.setProperty !== 'function') return;
    const fontScale = clamp(snapshot.fontScale, 0.8, 2.0, 1);
    const uiScale = clamp(snapshot.uiScale, 0.60, 1.25, 1);
    const dpiScale = clamp(snapshot.dpiScale, 0.75, 3.0, 1);
    root.style.setProperty('--alpha-font-scale', String(fontScale / uiScale));
    root.style.setProperty('--alpha-ui-scale', String(uiScale));
    root.style.setProperty('--alpha-dpi-scale', String(dpiScale));
    const safe = snapshot.safeArea || {};
    const viewportW = Math.max(1, Number(window.innerWidth || safe.width || 1600));
    const viewportH = Math.max(1, Number(window.innerHeight || safe.height || 900));
    root.style.setProperty('--alpha-viewport-w', Math.ceil(viewportW / uiScale) + 'px');
    root.style.setProperty('--alpha-viewport-h', Math.ceil(viewportH / uiScale) + 'px');
    root.dataset.alphaNative = '1';
    root.dataset.alphaAsio = snapshot.asioAvailable ? '1' : '0';
    root.dataset.alphaVersion = String(snapshot.appVersion || '0.5.2');
  }

  let lastRecentsSignature = '';
  let lastRoutingIssuesSignature = '';
  function applyState(snapshot) {
    snapshot = parseSnapshot(snapshot);
    if (!snapshot || !Array.isArray(snapshot.tracks)) return;
    applyingState = true;
    try {
      lastSnapshot = clone(snapshot);
      applyDisplayMetrics(snapshot);
      /* AUDIT v6 — titre de fenêtre et barre d'état suivent le projet RÉEL du
         moteur (nom, tempo, signature) au lieu de valeurs figées inventées. */
      const realName = (snapshot.name && String(snapshot.name).trim()) ? String(snapshot.name).trim() : '(sans titre)';
      const setTxt = (sel, txt) => { const el = document.querySelector(sel); if (el && el.textContent !== txt) el.textContent = txt; };
      setTxt('#sbProject', realName);
      setTxt('#winTitle b', realName);
      /* cycle 2 (C8) — tempo et signature RÉELS : le BPM affiché est celui que
         le moteur applique à la position courante (carte de tempo intégrée,
         comme bpmAt du noyau), et la signature est l'événement actif avec les
         vrais champs numerator/denominator publiés par le moteur (l'ancien
         code lisait beats/unit, jamais publiés : 4/4 s'affichait toujours).
         A.state.tempo suit la même valeur : arrangeur, barre de transport,
         barre d'état et fenêtres tempo affichent le même BPM. */
      const posBarsNow = Number(snapshot.positionBars || 1);
      let engineBpm = clamp(Number(snapshot.bpm), 20, 300, 120);
      (Array.isArray(snapshot.tempoEvents) ? snapshot.tempoEvents : []).forEach((e) => {
        if (e && posBarsNow >= Number(e.bars) && Number.isFinite(Number(e.bpm)))
          engineBpm = clamp(Number(e.bpm), 20, 300, engineBpm);
      });
      setTxt('#sbTempo', engineBpm.toFixed(3).replace('.', ','));
      const sigs = Array.isArray(snapshot.signatures) ? snapshot.signatures : [];
      let sg = null;
      sigs.forEach((e) => { if (e && posBarsNow >= Number(e.bars)) sg = e; });
      setTxt('#sbSig', (Number(sg && sg.numerator) || 4) + '/' + (Number(sg && sg.denominator) || 4));
      if (A.state) {
        A.state.tempo = engineBpm;
        A.state.tempoEvents = clone(snapshot.tempoEvents || []);
        A.state.signatures = clone(sigs);
      }
      lastProjectSignature = JSON.stringify(normaliseProject(snapshot));
      /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volet 5) — la signature d'état
         ignorait le type de canal, l'appartenance à un dossier, la destination
         de routage et les départs : un changement de hiérarchie ou de type
         confirmé par le moteur ne déclenchait AUCUN rafraîchissement de
         l'affichage (l'interface restait sur l'ancienne structure). */
      const signature = JSON.stringify(snapshot.tracks.map(t => ({
        /* CORRECTIONS POINT 1 — l'identité et la hauteur mémorisée font partie
           de la signature : sans elles, une suppression suivie d'une création
           (mêmes noms, mêmes valeurs) ou un changement de hauteur de piste ne
           déclenchait aucun rafraîchissement de la liste. */
        id: t.id, height: t.height,
        name: t.name, volumeDb: t.volumeDb, pan: t.pan, mute: t.mute,
        solo: t.solo, arm: t.arm, colour: t.colour,
        channelType: t.channelType, kind: t.kind, parent: t.parent,
        outputTrackId: t.outputTrackId, bus: t.bus, busId: t.busId,
        sends: (t.sends || []).map(sd => [sd.targetId, sd.busId, sd.bus, sd.db, sd.preFader, sd.enabled]),
        clips: (t.clips || []).map(c => [c.id, c.name, c.media, c.startBars, c.lengthBars || c.lenBars, c.offsetBars])
      })));
      /* POINT 1 — identité RÉELLE des canaux du projet : le type exact du
         modèle (audio/instrument/midi/group/fx/marker/folder/video/tempo/
         arrange/ruler) est conservé jusqu'à l'affichage ; plus aucune piste
         n'est réduite à un type générique. L'id UNIQUE du modèle remplace
         l'id d'index fabriqué. */
      const NATIVE_KINDS = ['audio', 'instrument', 'midi', 'group', 'fx', 'marker', 'folder',
        'video', 'tempo', 'arrange', 'ruler', 'automation'];
      /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volets 1 et 5) — la hiérarchie de
         dossiers du projet RÉEL est appliquée à l'affichage. Avant, seule la
         copie locale « parentId » était conservée et la propriété « parent »
         (celle que lit visibleTracks) restait vide : les dossiers du projet
         n'étaient jamais visibles à l'écran, et les pistes d'un dossier replié
         restaient affichées. L'état ouvert/replié est conservé par identifiant
         entre deux rafraîchissements. */
      /* Hauteurs de lignes par type (mêmes valeurs que les voies locales de
         l'interface : dossier 26, marqueurs 26, tempo 26, règle 22,
         arrangeur 30). */
      const LANE_HEIGHTS = { folder: 26, marker: 26, tempo: 26, ruler: 22, arrange: 30 };
      const openByFolder = {};
      (A.TRACKS || []).forEach((t) => { if (t && t.id && typeof t.open === 'boolean') openByFolder[t.id] = t.open; });
      const nativeTracks = snapshot.tracks.map((t, i) => {
        const kind = NATIVE_KINDS.indexOf(t.kind) >= 0 ? t.kind
          : (NATIVE_KINDS.indexOf(t.channelType) >= 0 ? t.channelType : (t.instrument ? 'instrument' : 'audio'));
        const parentId = String(t.parent || '');
        return {
          id: String(t.id || ('native_' + i)),
          kind: kind,
          channelType: NATIVE_KINDS.indexOf(t.kind) >= 0 ? t.kind : (t.channelType || 'audio'),
          num: String(i + 1).padStart(2, '0'),
          name: t.name || ('Audio ' + (i + 1)),
          /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volet 4) — représentation
             fidèle de chaque type : les voies d'organisation et de timeline
             (dossier, marqueurs, tempo, règle, arrangeur) sont des lignes
             fines qui ne contiennent aucun événement (convention déjà utilisée
             par l'interface), les autres canaux prennent la hauteur réelle
             mémorisée dans le projet (setTrackLayout), 64 px par défaut. */
          h: LANE_HEIGHTS[kind] !== undefined
            ? LANE_HEIGHTS[kind]
            : (Math.round(Number(t.height)) > 0 ? Math.round(Number(t.height)) : 64),
          color: t.colour || '#4f7fa8', partColor: t.colour || '#8fb6d6',
          db: Number(t.volumeDb || 0), pan: Number(t.pan || 0),
          mute: !!t.mute, solo: !!t.solo, rec: !!t.arm,
          mon: !!t.mono, phase: !!t.phaseInvert, out: String(t.outputDevice || ''),
          outTrackId: String(t.outputTrackId || ''), parentId: parentId,
          /* propriété lue par visibleTracks()/renderTracks() : l'appartenance
             réelle publiée par le moteur, jamais une copie locale inventée. */
          parent: parentId,
          busId: String(t.busId || ''), busIndex: Number(t.bus || 0),
          midich: Number(t.midiChannel || 1), inch: Number(t.inputChannel || 0),
          sends: Array.isArray(t.sends) ? clone(t.sends) : [], vol: 70,
          open: kind === 'folder' ? (openByFolder[String(t.id || ('native_' + i))] !== false) : undefined
        };
      });
      // enfants de chaque dossier, dans l'ordre réel du projet (puces affichées
      // sur un dossier replié)
      nativeTracks.forEach((row) => {
        if (row.kind === 'folder')
          row.kids = nativeTracks.filter((o) => o.parent === row.id).map((o) => o.id);
      });
      const nativeParts = [];
      snapshot.tracks.forEach((t, ti) => (t.clips || []).forEach((clip, ci) => {
        nativeParts.push({
          id: String(clip.id || ('nativeClip_' + ti + '_' + ci)),
          nativeId: String(clip.id || ('nativeClip_' + ti + '_' + ci)),
          nativeClip: clone(clip),
          /* POINT 1 — référence à l'ID UNIQUE du canal (modèle). */
          track: String(t.id || ('native_' + ti)),
          name: clip.name || 'Audio',
          start: Number(clip.startBars || 1),
          len: Math.max(0.001, Number(clip.lengthBars !== undefined ? clip.lengthBars : clip.lenBars) || 1),
          type: 'audio', wave: 'native'
        });
      }));
      if (signature !== lastUiSignature) {
        const displayTracks = nativeTracks.length ? nativeTracks : [{
          id: 'voix', kind: 'folder', name: 'Aucune piste', h: 26,
          color: '#4f7fa8', open: true, kids: []
        }];
        A.TRACKS.splice(4, A.TRACKS.length - 4, ...displayTracks);
        A.PARTS.splice(0, A.PARTS.length, ...nativeParts);
        /* CORRECTIONS POINT 1 — la sélection n'est plus écrasée à chaque
           publication : un fader déplacé (volumeDb publié → signature
           différente) remettait la sélection sur la PREMIÈRE piste, et toute
           commande suivante (suppression, duplication, routage, départ)
           agissait sur un canal que l'utilisateur n'avait pas choisi. La
           sélection en cours est conservée tant que ses canaux existent ;
           sinon la piste sélectionnée du projet est reprise, à défaut la
           première ligne. */
        const publies = Object.create(null);
        nativeTracks.forEach((r) => { publies[r.id] = true; });
        const avant = (Array.isArray(A.state.selTracks) && A.state.selTracks.length
          ? A.state.selTracks : [A.state.selectedTrack]).map(String).filter((id) => publies[id]);
        let garde = avant;
        if (!garde.length) {
          const idxPublie = Number(snapshot.selectedTrack);
          const idx = (Number.isFinite(idxPublie) && idxPublie >= 0 && idxPublie < nativeTracks.length)
            ? idxPublie : 0;
          garde = [nativeTracks.length ? nativeTracks[idx].id : 'voix'];
        }
        A.state.selectedTrack = garde[0];
        A.state.selTracks = garde;
        lastUiSignature = signature;
        A.refresh();
      }
      A.state.pos = Number(snapshot.positionBars || 1);
      /* J1 : position exacte, sans quantification de la grille (pas de dérive). */
      if (A.setPlayhead) A.setPlayhead(A.state.pos);
      else A.goto(A.state.pos);
      A.state.bars = Math.max(84, ...nativeParts.map(p => p.start + p.len + 8));
      A.state.playing = !!snapshot.playing;
      A.state.recording = !!snapshot.recording;
      A.state.cycle = !!snapshot.looping;
      A.state.click = !!snapshot.metronome;
      A.state.cycleL = Number(snapshot.loopStartBars || 1);
      A.state.cycleR = Number(snapshot.loopEndBars || 9);
      const playButton = document.getElementById('tpPlay');
      const recButton = document.getElementById('tpRec');
      const cycleButton = document.getElementById('tpCycleBtn');
      const clickButton = document.getElementById('tpClick');
      if (playButton) playButton.classList.toggle('active', A.state.playing && !A.state.recording);
      if (recButton) recButton.classList.toggle('active', A.state.recording);
      if (cycleButton) cycleButton.classList.toggle('active', A.state.cycle);
      if (clickButton) clickButton.classList.toggle('on', A.state.click);
      /* cycle 2 (demande 6) — bascules de transport suivies depuis l'état RÉEL
         du moteur : AutoR, AutoW, Punch In/Out, KeepVis, AutoQ, TempoMode et
         RecMode affichent les valeurs mémorisées dans le projet (chargement,
         Undo/Redo et commandes inclus) au lieu d'un état local qui diverge. */
      if (A.applyEngineTransport) A.applyEngineTransport(snapshot);
      /* cycle 2 (C4) — snapshot.markers appliqué à l'affichage : la liste du
         moteur (mesure, nom, cycle, id de session) devient la liste UI. */
      const markersSignature = JSON.stringify(snapshot.markers || []);
      if (markersSignature !== lastMarkersSignature) {
        lastMarkersSignature = markersSignature;
        if (A.syncMarkersFromEngine) {
          A.syncMarkersFromEngine(snapshot.markers || []);
          if (A.renderMarkersNow) A.renderMarkersNow();
        }
      }
      /* cycle 2 (C6) — keymap runtime reconstruit depuis snapshot.keyCommands :
         les raccourcis personnalisés du projet sont restaurés au chargement. */
      const keysSignature = JSON.stringify(snapshot.keyCommands || []);
      if (keysSignature !== lastKeyCommandsSignature) {
        lastKeyCommandsSignature = keysSignature;
        if (A.applyEngineKeyCommands) A.applyEngineKeyCommands(snapshot.keyCommands || []);
      }
      /* cycle 2 (C5) — espaces de travail : la liste du moteur (projet
         .alphaproj) est l'unique source de vérité ; le localStorage n'en est
         plus qu'un cache hors ligne réécrit après chaque synchronisation. */
      const workspacesSignature = JSON.stringify(snapshot.workspaces || []);
      if (workspacesSignature !== lastWorkspacesSignature) {
        lastWorkspacesSignature = workspacesSignature;
        if (window.ALPHAWIN && window.ALPHAWIN.syncFromEngine) window.ALPHAWIN.syncFromEngine(snapshot.workspaces || []);
      }
      const status = document.getElementById('sbStatus');
      if (status) status.textContent = snapshot.status || snapshot.device || 'Moteur JUCE/WebView2';
      /* POINT 1 (finalisation) — §N/§K : les problèmes de routage RÉELS
         remontés par le moteur (connexions refusées, sorties physiques
         indisponibles, boucles) sont affichés, jamais masqués. Le message
         apparaît une fois par changement de liste. */
      const issues = Array.isArray(snapshot.routingIssues) ? snapshot.routingIssues : [];
      /* CORRECTIONS COMPLÉMENTAIRES POINT 1 (volet 5) — les réparations
         structurelles du noyau (cycle de dossiers coupé au chargement, bus
         disparu réaffecté, identifiant dupliqué régénéré, départ orphelin
         retiré) sont présentées à l'utilisateur avec les problèmes de routage :
         aucune réparation ne reste silencieuse. */
      const structureIssues = Array.isArray(snapshot.structureIssues) ? snapshot.structureIssues : [];
      const allIssues = issues.concat(structureIssues.filter((n) => issues.indexOf(n) < 0));
      const issuesSignature = JSON.stringify(allIssues);
      if (issuesSignature !== lastRoutingIssuesSignature) {
        lastRoutingIssuesSignature = issuesSignature;
        if (allIssues.length && A.showToast)
          A.showToast('Architecture signalée par le moteur : ' + allIssues.join(' · '), 'Graphe audio');
        A.state.routingIssues = issues;
        A.state.structureIssues = structureIssues;
      }
      /* §J : voies d'enregistrement indépendantes réellement actives. */
      A.state.recordingLanes = Array.isArray(snapshot.recordingLanes) ? clone(snapshot.recordingLanes) : [];
      /* J1.d : les niveaux publiés par AlphaEngine animent les compteurs. */
      if (window.ALPHA_AUDIO_METERS && window.ALPHA_AUDIO_METERS.fromNative) {
        window.ALPHA_AUDIO_METERS.fromNative(snapshot);
      }
      /* AUDIT v6 — le menu « Ouvrir récemment » suit la liste RÉELLE du moteur. */
      const recentsSignature = JSON.stringify(snapshot.recents || []);
      if (recentsSignature !== lastRecentsSignature) {
        lastRecentsSignature = recentsSignature;
        if (A.renderMenusNow) A.renderMenusNow();
      }
      const historySignature = JSON.stringify(snapshot.history || []) + ':' + String(snapshot.historyIndex || 0);
      if (historySignature !== lastHistorySignature) {
        lastHistorySignature = historySignature;
        refreshHistoryWindow();
      }
      window.ALPHA_NATIVE.state = lastSnapshot;
    } finally {
      applyingState = false;
    }
  }

  function esc(text) {
    return String(text === undefined || text === null ? '' : text)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }
  function refreshHistoryWindow() {
    const W = window.ALPHAWIN;
    if (!W || !W.REG || !W.REG.alphaHistory || !W.close || !W.open) return;
    try { W.close('alphaHistory'); W.open('alphaHistory'); } catch (e) {}
  }
  function installHistoryWindow() {
    const W = window.ALPHAWIN;
    if (!W || typeof W.register !== 'function') return;
    W.register({
      alphaHistory: {
        label: 'Historique illimité ALPHA Studio', x: 330, y: 180, w: 712, h: 362,
        build: () => {
          const entries = (lastSnapshot && lastSnapshot.history) || [];
          const rows = entries.length ? entries.map((h) =>
            '<tr data-hindex="' + esc(h.index) + '" class="' + (h.current ? 'sel' : '') + '">' +
            '<td>' + esc(h.index) + '</td><td class="nm">' + esc(h.label) + '</td>' +
            '<td>' + (h.current ? 'État courant' : (h.undoable ? 'Déjà appliqué' : 'Rétablissable')) + '</td></tr>'
          ).join('') : '<tr><td colspan="3" class="empty-cell">État initial.</td></tr>';
          return {
            title: 'Historique illimité <em>· JUCE / .alphaproj</em>',
            ac: '#5c6b7a',
            html: '<div class="w-toolbar"><span class="w-lbl">Historique du projet</span>' +
                  '<span style="flex:1"></span><span class="w-lbl">' + esc(entries.length) + ' niveau(x)</span></div>' +
                  '<div class="w-scroll"><table class="mk-table hist-table"><thead><tr>' +
                  '<th style="width:10%">N°</th><th style="width:62%">Opération</th><th style="width:28%">État</th>' +
                  '</tr></thead><tbody>' + rows + '</tbody></table></div>' +
                  '<div class="aw-foot"><span>Cliquer sur une ligne appelle jumpHistory ; Ctrl+Z et Ctrl+Y appellent le noyau C++.</span></div>',
            after(body) {
              if (!body || !body.querySelectorAll) return;
              Array.prototype.slice.call(body.querySelectorAll('[data-hindex]')).forEach((row) => {
                row.addEventListener('click', () => {
                  send('jumpHistory', { index: Number(row.dataset.hindex) });
                  if (window.ALPHAWIN) window.ALPHAWIN.close('alphaHistory');
                });
              });
            }
          };
        }
      }
    });
  }

  function chooseTemplate() {
    const names = (lastSnapshot && lastSnapshot.templates) || ['Vide', 'Démo 4 pistes', 'Podcast', 'Mixage'];
    const name = typeof window.prompt === 'function'
      ? window.prompt('Modèle ALPHA Studio :\n' + names.join('\n'), names[1] || names[0])
      : (names[1] || names[0]);
    if (name) send('applyTemplate', { name });
  }
  function dropBars(event) {
    const ruler = document.getElementById('ruler-vp');
    const lanes = document.getElementById('lanes-vp');
    if (!ruler || !lanes || !ruler.getBoundingClientRect) return A.state.pos;
    const rect = ruler.getBoundingClientRect();
    const x = event.clientX - rect.left + (lanes.scrollLeft || 0);
    return Math.max(1, x / (A.state.barW || 64) + 1);
  }
  function importFile(file, startBars, trackIndex) {
    if (!file || typeof FileReader === 'undefined') return;
    const reader = new FileReader();
    reader.onload = () => {
      const result = String(reader.result || '');
      const comma = result.indexOf(',');
      const base64 = comma >= 0 ? result.slice(comma + 1) : result;
      const lower = String(file.name || '').toLowerCase();
      if (/\.mid(i)?$/.test(lower)) send('importMidiData', { name: file.name, base64, startBars, trackIndex });
      else if (/\.(alphaproj|json)$/.test(lower)) send('importProjectData', { name: file.name, base64 });
      else if (/\.(wav|mp3|flac|ogg|aif|aiff)$/.test(lower)) send('importAudioData', { name: file.name, base64, startBars, trackIndex });
      else send('setStatus', { status: 'Format non pris en charge par le moteur : ' + file.name });
    };
    reader.readAsDataURL(file);
  }
  function installDropTarget() {
    if (!document.addEventListener) return;
    document.addEventListener('dragover', (event) => {
      if (event && event.dataTransfer) { event.preventDefault(); event.dataTransfer.dropEffect = 'copy'; }
    });
    document.addEventListener('drop', (event) => {
      if (!event || !event.dataTransfer || !event.dataTransfer.files) return;
      event.preventDefault();
      const bars = dropBars(event);
      const index = selectedIndex();
      Array.prototype.slice.call(event.dataTransfer.files).forEach((file) => importFile(file, bars, index));
      send('setStatus', { status: 'Import par glisser-déposer transmis au moteur JUCE.' });
    });
  }

  window.ALPHA_NATIVE = Object.assign(window.ALPHA_NATIVE || {}, {
    send,
    sendChecked,
    requestState: () => send('getState'),
    applyState,
    getState: () => lastSnapshot,
    getHistory: () => (lastSnapshot && lastSnapshot.history) || [],
    commitUiState,
    pendingCount: () => pending.size,
    videoEnabled: false,
    state: null
  });

  const actions = A.ACTIONS;
  const direct = {
    play: 'play', stop: 'stop', record: 'record', rtz: 'rtz', end: 'end',
    newProject: 'newProject', loadDemo: 'loadDemo', openProject: 'openProject',
    saveProject: 'saveProject', saveAs: 'saveAs', saveNewVersion: 'saveNewVersion',
    saveTemplate: 'saveTemplate', loadTemplateFile: 'loadTemplateFile', revert: 'revert', restoreAutosave: 'restoreAutosave',
    backupProject: 'backupProject', autosave: 'autosave', quit: 'quit',
    importAudio: 'importAudio', importMidi: 'importMidi', exportMidi: 'exportMidi',
    importTrack: 'importTrack', importTrackArchive: 'importTrackArchive',
    importOmf: 'importOmf', importAaf: 'importAaf', importXml: 'importXml', importCd: 'importCd',
    exportmix: 'exportWav', exportTrack: 'exportTrack', exportStems: 'exportStems',
    addAudioTrack: 'addTrack', addTrack: 'addTrack', dupTracks: 'duplicateTrack',
    delTracks: 'removeTrack', snapshots: 'saveSnapshot', offline: 'exportWav',
    projectHistory: 'getHistory', exportVideo: 'setVideoEnabled', importVideo: 'setVideoEnabled',
    videoOut: 'setVideoEnabled', replaceAudioVideo: 'setVideoEnabled', extractAudio: 'setVideoEnabled'
  };
  Object.keys(direct).forEach((key) => {
    const command = direct[key];
    if (command === 'addTrack') actions[key] = (arg) => {
      /* AUDIT v6 (A96) : le type choisi dans l'interface (audio, MIDI,
         instrument, groupe, FX…) est transmis au moteur comme channelType. */
      const kind = typeof arg === 'string' ? arg : 'audio';
      /* POINT 1 (finalisation) — défaut corrigé : les voies
         marker/tempo/video/arrange/ruler/automation étaient DÉGRADÉES en
         pistes audio (et folder en groupe) avant l'envoi au moteur. Les 12
         types réels du modèle sont désormais transmis tels quels ; chaque
         type conserve son comportement propre côté moteur. */
      const NAMES = { audio: 'Piste audio', midi: 'Piste MIDI', instrument: 'Piste instrument',
        group: 'Piste groupe', fx: 'Canal FX', folder: 'Dossier', sampler: 'Piste d’échantillonnage',
        marker: 'Piste marqueur', tempo: 'Piste tempo', video: 'Piste vidéo',
        arranger: 'Piste arrangeur', arrange: 'Piste arrangeur', ruler: 'Piste règle',
        automation: 'Piste automation' };
      const CT = { audio: 'audio', midi: 'midi', instrument: 'instrument', group: 'group', fx: 'fx',
        folder: 'folder', sampler: 'instrument', automation: 'automation', markers: 'marker',
        marker: 'marker', tempo: 'tempo', video: 'video', arranger: 'arrange', arrange: 'arrange',
        ruler: 'ruler' };
      const n = trackRows().length + 1;
      send('addTrack', { name: (NAMES[kind] || 'Piste audio') + ' ' + n, channelType: CT[kind] || 'audio' });
    };
    else if (command === 'duplicateTrack') actions[key] = () => send('duplicateTrack', { index: selectedIndex() });
    else if (command === 'removeTrack') actions[key] = () => send('removeTrack', { index: selectedIndex() });
    else if (command === 'saveSnapshot') actions[key] = () => send('saveSnapshot');
    else if (command === 'getHistory') actions[key] = () => {
      if (window.ALPHAWIN && window.ALPHAWIN.open) window.ALPHAWIN.open('alphaHistory');
      else send('getHistory');
    };
    else if (command === 'setVideoEnabled') actions[key] = () => send('setVideoEnabled', { enabled: true });
    else if (key === 'rtz') actions[key] = () => send('seek', { bars: 1 });
    else if (key === 'end') actions[key] = () => send('seek', { bars: A.state.bars });
    else if (key === 'loadDemo') actions[key] = () => send('loadDemo');
    else if (command === 'importAudio' || command === 'importMidi' || command === 'importTrack' ||
             command === 'importTrackArchive' || command === 'importOmf' || command === 'importAaf' ||
             command === 'importXml' || command === 'importCd' || command === 'exportMidi') {
      actions[key] = () => send(command, { startBars: A.state.pos, trackIndex: selectedIndex() });
    } else {
      actions[key] = () => send(command);
    }
  });
  actions.play = () => send('play');
  actions.stop = () => send('stop');
  actions.record = () => send('record');
  actions.cycle = () => send('cycle', { enabled: !A.state.cycle });
  actions.click = () => send('metronome', { enabled: !A.state.click });
  actions.newFromTemplate = chooseTemplate;
  actions.applyTemplate = chooseTemplate;
  actions.loadTemplate = chooseTemplate;
  actions.undo = () => send('undo');
  actions.redo = () => send('redo');
  actions.saveProject = () => send('saveProject');
  actions.projectInfo = () => send('setStatus', {
    status: 'Projet ' + ((lastSnapshot && lastSnapshot.name) || 'ALPHA Studio') + ' · ' +
            ((lastSnapshot && lastSnapshot.tracks && lastSnapshot.tracks.length) || 0) + ' pistes · ' +
            ((lastSnapshot && lastSnapshot.bpm) || 120) + ' BPM · vidéo verrouillée.'
  });
  /* cycle 2 (demande 6) — « Tempo fixe… » utilise la valeur CHOISIE par
     l'utilisateur (avant : 120 BPM envoyé en dur, quelle que soit la saisie).
     L'envoi est vérifié : un échec réel est affiché, jamais présenté comme
     accompli. */
  actions.fixedTempo = () => {
    const current = Number(A.state && A.state.tempo) || 120;
    const raw = window.prompt('Tempo fixe (BPM, 20 à 300) :', String(current));
    if (raw === null) return;
    const bpm = Number(String(raw).replace(',', '.'));
    if (!Number.isFinite(bpm) || bpm < 20 || bpm > 300) {
      if (A.showToast) A.showToast('Tempo invalide : « ' + raw + ' » — la valeur doit être un nombre entre 20 et 300 BPM. Rien n’a été modifié.', 'Tempo fixe');
      return;
    }
    sendChecked('setFixedTempo', { tempo: bpm }).then((r) => {
      if (r.ok) {
        if (A.state) { A.state.tempo = bpm; A.state.tempoMode = 'fixed'; }
        if (A.showToast) A.showToast('Tempo fixe réglé sur ' + String(bpm).replace('.', ',') + ' BPM (confirmé par le moteur).', 'Tempo fixe');
      } else if (A.showToast) {
        A.showToast('Échec réel du tempo fixe : ' + (r.error || 'raison inconnue') + ' — le tempo n’a pas été modifié.', 'Tempo fixe');
      }
    });
  };
  actions.quantize = () => send('quantizeMidi', { trackIndex: selectedIndex(), grid: '1/16' });
  actions.saveAs = () => send('saveAs');
  actions.saveNewVersion = () => send('saveNewVersion');
  /* closeProject, addFX et midiLogical sont reliés au moteur réel (voir plus bas). */

  /* Fenêtre native, affichage Full HD/DPI et vrais réglages audio/ASIO. */
  actions.audioSettings = () => send('audioSettings');
  actions.asioPanel = () => send('asioPanel');
  actions.devices = () => send('audioSettings');
  actions.windowMinimize = () => send('windowMinimize');
  actions.windowMaximize = () => send('windowMaximize');
  actions.windowRestore = () => send('windowRestore');
  actions.windowFitToScreen = () => send('windowFitToScreen');
  actions.getDisplayMetrics = () => send('getDisplayMetrics');
  actions.uiZoomIn = () => send('uiScale', { delta: 0.05 });
  actions.uiZoomOut = () => send('uiScale', { delta: -0.05 });
  actions.textZoomIn = () => send('fontScale', { delta: 0.10 });
  actions.textZoomOut = () => send('fontScale', { delta: -0.10 });
  actions.resetLayout = () => send('resetLayout');

  /* =====================================================================
     AUDIT v6 — couche interdite supprimée.
     Les commandes d'échange de fichiers, de bibliothèque, d'impression et
     de greffons sont désormais reliées au moteur natif : chacune ouvre un
     véritable sélecteur/fenêtre Windows (Main.cpp handleCommand) ou appelle
     le traitement réel du noyau C++ (Engine.h command()).
     Plus aucune commande n'est désactivée ni signalée comme absente.
     ===================================================================== */

  /* Fichier ▸ échanges réels (dialogues natifs ouverts par Main.cpp). */
  actions.newFolder = () => send('newFolder');
  actions.closeProject = () => send('closeProject');
  actions.clearRecent = () => send('clearRecents');
  actions.newLibrary = () => send('newLibrary');
  actions.projectLibrary = () => send('newLibrary');
  actions.print = () => send('print');
  actions.pageSetup = () => send('pageSetup');
  actions.exportScore = () => send('exportScore', { trackIndex: selectedIndex() });
  actions.exportOmf = () => send('exportOmf');
  actions.omf = () => send('exportOmf');
  actions.exportXml = () => send('exportXml');
  actions.exportCd = () => send('exportCd');
  actions.exportPerf = () => send('exportPerf');
  actions.importOmf = () => send('importOmf', { startBars: A.state.pos, trackIndex: selectedIndex() });
  actions.importAaf = () => send('importAaf', { startBars: A.state.pos, trackIndex: selectedIndex() });
  actions.importXml = () => send('importXml', { startBars: A.state.pos, trackIndex: selectedIndex() });
  actions.importCd = () => send('importCd', { startBars: A.state.pos, trackIndex: selectedIndex() });
  actions.exportTrack = () => send('exportTrack', { trackIndex: selectedIndex() });

  /* Édition ▸ pistes vides : suppression réelle par le noyau. */
  actions.removeEmpty = () => send('removeEmptyTracks');

  /* Projets ▸ canal FX / navigateur de greffons réel (fenêtre JUCE native). */
  actions.addFX = () => send('addFX', { trackIndex: selectedIndex() });
  actions.pluginBrowser = () => send('pluginBrowser', { trackIndex: selectedIndex() });
  actions.addPluginFolderDialog = () => send('addPluginFolderDialog');

  /* MIDI ▸ éditeur logique : la fenêtre windows3.js appelle applyLogicalEdit
     avec les règles réellement stockées dans le noyau (voir plus bas). */
  actions.midiLogical = () => {
    if (window.ALPHAWIN && window.ALPHAWIN.open) window.ALPHAWIN.open('logical');
    else send('setStatus', { status: 'Éditeur logique MIDI : fenêtre native indisponible.' });
  };

  /* Entrées documentaires restantes (manuel, support Steinberg) : elles
     renvoient leur texte de référence réel, sans fausse promesse d'action. */
  const stubs = A.MENU_STUBS || {};
  Object.keys(stubs).forEach((key) => {
    if (actions[key]) return;
    const label = (stubs[key] && stubs[key][0]) || key;
    const detail = (stubs[key] && stubs[key][1]) || '';
    actions[key] = () => send('setStatus', { status: label + ' — ' + detail });
  });

  /* Contrôles de pistes : mute / solo / arm, faders, et édition locale. */
  document.addEventListener('click', (event) => {
    const button = event.target && event.target.closest && event.target.closest('[data-act][data-track]');
    if (!button) return;
    const index = nativeIndex(button.dataset.track);
    if (index < 0) return;
    const field = ({ mute: 'mute', solo: 'solo', rec: 'arm' })[button.dataset.act];
    if (!field) return;
    const track = A.trackById(button.dataset.track);
    if (!track) return;
    setTimeout(() => send('setTrack', {
      index, field, value: field === 'arm' ? !!track.rec : !!track[field]
    }), 0);
  });
  document.addEventListener('pointerup', (event) => {
    const fader = event.target && event.target.closest && event.target.closest('.tl-fader');
    const row = fader && fader.closest && fader.closest('.tl-row[data-track]');
    if (!row) return;
    const index = nativeIndex(row.dataset.track);
    const track = A.trackById(row.dataset.track);
    if (index >= 0 && track) send('setTrack', { index, field: 'volumeDb', value: Number(track.db || 0) });
  }, true);
  document.addEventListener('keydown', (event) => {
    if (!event || !(event.ctrlKey || event.metaKey)) return;
    const key = String(event.key || '').toLowerCase();
    if (key === 'z' || key === 'y') {
      event.preventDefault();
      if (event.stopImmediatePropagation) event.stopImmediatePropagation();
      send(key === 'z' ? 'undo' : 'redo');
    }
  }, true);
  ['click', 'pointerup', 'keyup', 'change'].forEach((type) => {
    document.addEventListener(type, () => scheduleCommit(), true);
  });
  const ruler = document.getElementById('ruler-vp');
  if (ruler) ruler.addEventListener('pointerup', () => send('seek', { bars: A.state.pos }), true);
  installHistoryWindow();
  installDropTarget();
  function requestInitialState() {
    if (initialRequestDone) return;
    initialRequestDone = true;
    send('getState');
  }
  /* audio.js est chargé juste après ce pont : attendre la fin de la tâche courante
     garantit que ALPHA_AUDIO_METERS existe avant le premier snapshot. */
  if (typeof window.setTimeout === 'function') window.setTimeout(requestInitialState, 0);
  else requestInitialState();
})();
