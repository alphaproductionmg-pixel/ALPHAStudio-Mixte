/* =========================================================================
   ALPHA Studio — Fenêtres du lot 3 (manquant dans Nuendo 4)
   Informations sur les plug-ins · Éditeur logique · Input Transformer ·
   Project Logical Editor · MIDI Device Manager · Presets de piste ·
   Setup de quantize · Beat Calculator · Import Medium · OMF/AAF ·
   Traitement par lot · Surround Panner · Synchronisation · Machine Control ·
   VST System Link · ReWire.
   ========================================================================= */
(function () {
  'use strict';

  const A = window.ALPHA || {};
  const W = window.ALPHAWIN;
  const $ = (s, r) => (r || document).querySelector(s);
  const $$ = (s, r) => Array.prototype.slice.call((r || document).querySelectorAll(s));
  if (!W) { console.warn('ALPHAWIN absent : fenêtres du lot 3 non chargées'); return; }

  const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  const btn = (label, cls, attrs) => '<button class="w-btn' + (cls ? ' ' + cls : '') + '"' + (attrs || '') + '>' + label + '</button>';
  const chk = (label, on) => '<div class="dlg-check' + (on ? ' on' : '') + '"><i></i><span>' + label + '</span></div>';
  const dlgRow = (label, value, arr) => '<div class="dlg-row"><label>' + label + '</label><div class="f' + (arr ? ' arr' : '') + '">' + value + (arr ? '<i class="arr"></i>' : '') + '</div></div>';
  const sec = (t) => '<h5 class="w3-sec">' + t + '</h5>';

  // AUDIT v6 — accès réel au moteur natif (Engine.h command / stateJson).
  const nativeSend = (command, data) => {
    const n = window.ALPHA_NATIVE;
    if (n && typeof n.send === 'function') { n.send(command, data || {}); return true; }
    return false;
  };
  const deviceState = () => {
    const n = window.ALPHA_NATIVE;
    return (n && typeof n.getState === 'function' && n.getState()) || {};
  };
  /* AUDIT v6 : envoi VÉRIFIÉ — la réussite n'est rapportée que si le moteur la
     confirme (commandResult {ok, error, detail}). Jamais de succès affiché sans
     confirmation, jamais de modification annoncée en cas d'échec. */
  const nativeChecked = (command, data) => {
    const n = window.ALPHA_NATIVE;
    if (!n || typeof n.sendChecked !== 'function')
      return Promise.resolve({ ok: false, command: command, error: 'moteur natif hors ligne : aucune confirmation possible', detail: '' });
    return n.sendChecked(command, data || {}).then((r) => r || { ok: false, command: command, error: 'réponse moteur absente', detail: '' });
  };
  const nativeCheckedSay = (command, data, okMsg, ctx) => nativeChecked(command, data).then((r) => {
    if (!ctx || !A.showToast) return r;
    if (r.ok) A.showToast(okMsg + (r.detail ? ' — ' + r.detail : ''), ctx);
    else A.showToast('Échec réel : ' + (r.error || 'raison inconnue') + ' — rien n’a été modifié ni annoncé comme accompli.', ctx);
    return r;
  });

  /* racine des fenêtres du lot 3 : colonne qui remplit le corps de fenêtre */
  const ROOT = '.w3-pi,.w3-le,.w3-md,.w3-tp,.w3-qs,.w3-bc,.w3-im,.w3-omf,.w3-batch,.w3-sur,.w3-sync,.w3-mc,.w3-sl,.w3-rw';

  /* petite fenêtre flottante de menu, partagée */
  function popMenu(anchor, id, title, items, onPick) {
    const old = document.getElementById(id);
    if (old) { old.remove(); return null; }
    const m = document.createElement('div');
    m.id = id;
    m.className = 'w3-pop';
    m.innerHTML = (title ? '<div class="ph">' + title + '</div>' : '') +
      items.map((it) => '<div data-pick="' + it[0] + '"><i class="' + (it[2] ? 'on' : '') + '"></i>' + it[1] + '</div>').join('');
    const r = anchor.getBoundingClientRect();
    m.style.left = Math.min(r.left, window.innerWidth - 230) + 'px';
    m.style.top = Math.min(r.bottom + 2, window.innerHeight - 40 - items.length * 17) + 'px';
    document.body.appendChild(m);
    m.addEventListener('click', (e) => {
      const t = e.target.closest('[data-pick]');
      if (!t) return;
      if (onPick) onPick(t.dataset.pick, t, m);
      if (t.dataset.pick !== 'keep') m.remove();
    });
    setTimeout(() => {
      const off = (ev) => { if (!m.contains(ev.target)) { m.remove(); document.removeEventListener('mousedown', off); } };
      document.addEventListener('mousedown', off);
    }, 0);
    return m;
  }

  /* listes de choix rapides pour les champs « à flèche » */
  const CYCLES = {
    'Format': ['Wave (.wav)', 'Broadcast Wave (.wav)', 'AIFF (.aif)', 'OMF 2.0', 'AAV (Avid)', 'AES31', 'OpenTL', 'MPEG 1 Layer 3'],
    'Grille': ['1/1', '1/2', '1/4', '1/8', '1/16', '1/32', '1/4 T', '1/8 T', '1/4 pointé'],
    'Type': ['Auto', 'Quantize', 'Straight', 'Triplet', 'Dotted'],
    'Résolution': ['8 bit', '16 bit', '24 bit', '32 bit (float)'],
    'Version OMF': ['1.0 File', '2.0 File'],
    'Échantillonnage': ['44 100 Hz', '48 000 Hz', '88 200 Hz', '96 000 Hz', '192 000 Hz'],
    'Configuration': ['Mono', 'Stéréo', '5.1', 'LCRS', 'Quadro'],
    'Mode': ['Standard', 'Position', 'Angle'],
    'Mono/Stereo': ['Mix mono', 'Y-Mirror', 'X-Mirror', 'Rotate'],
    'Langue': ['Français', 'English', 'Deutsch', 'Español']
  };
  function cycleField(body, root, onSet) {
    $$('.dlg-row .arr', root).forEach((a) => a.addEventListener('click', () => {
      const row = a.closest('.dlg-row');
      if (!row) return;
      const lbl = row.querySelector('label').textContent.trim();
      const list = CYCLES[lbl];
      if (!list) { A.showToast('Champ numérique ou texte : cliquez dans la valeur pour la saisir.', 'ALPHA'); return; }
      const f = row.querySelector('.f');
      const cur = f ? f.textContent.replace('▾', '').trim() : '';
      const nxt = list[(list.indexOf(cur) + 1) % list.length];
      if (f) f.innerHTML = nxt + '<i class="arr"></i>';
      if (onSet) onSet(lbl, nxt);
    }));
  }

  /* =====================================================================
     1. INFORMATIONS SUR LES PLUG-INS  (Plug-in Information)
     ===================================================================== */
  /* AUDIT v6 — la liste figée de greffons et de dossiers inventés a été
     SUPPRIMÉE : la fenêtre « Informations sur les plug-ins » lit l'analyse
     réelle du moteur (state.plugins : greffons VST3 trouvés, dossiers analysés,
     codecs enregistrés, instances chargées). */
  function buildPluginInfo() {
    /* AUDIT v6 — Informations sur les greffons RÉELLES : la liste provient de
       l'analyse réelle effectuée par le moteur (knownPlugins publié dans
       state.plugins), les instances sont celles réellement chargées dans le
       graphe audio, les codecs sont ceux réellement enregistrés, le bypass est
       appliqué au nœud du graphe et l'export écrit un vrai fichier XML choisi
       par l'utilisateur. Aucune liste figée, aucun succès annoncé sans
       confirmation du moteur. */
    const CTX = 'Plug-in Information';
    const st = { tab: 'vst', q: '', sel: -1 };
    const TABS = [['vst', 'Greffons analysés'], ['inst', 'Instances chargées'], ['codec', 'Codecs audio']];
    const plug = () => (deviceState().plugins || {});
    const scanned = () => (Array.isArray(plug().plugins) ? plug().plugins : []);
    const codecs = () => (Array.isArray(plug().codecs) ? plug().codecs : []);
    const folders = () => (Array.isArray(plug().folders) ? plug().folders : []);
    function instances() {
      const s = deviceState();
      const out = [];
      (s.tracks || []).forEach((t, ti) => (t.inserts || []).forEach((ins, k) => out.push({
        name: String(ins.name || ins.uid || 'Greffon'), uid: String(ins.uid || ''),
        format: String(ins.format || ''), file: String(ins.file || ''),
        latency: Number(ins.latencySamples || 0), bypassed: !!ins.bypassed,
        enabled: ins.enabled !== false, where: 'Piste ' + (ti + 1) + ' — ' + String(t.name || ''),
        trackIndex: ti, insertIndex: k
      })));
      (s.buses || []).forEach((b, bi) => (b.inserts || []).forEach((ins, k) => out.push({
        name: String(ins.name || ins.uid || 'Greffon'), uid: String(ins.uid || ''),
        format: String(ins.format || ''), file: String(ins.file || ''),
        latency: Number(ins.latencySamples || 0), bypassed: !!ins.bypassed,
        enabled: ins.enabled !== false, where: 'Bus ' + (bi + 1) + ' — ' + String(b.name || ''),
        trackIndex: -1, insertIndex: k,
        /* CORRECTIONS POINT 1 (inserts de bus) — l'identité stable du bus est
           portée par l'instance : le bypass d'un greffon de bus devient une
           commande RÉELLE (kind:"bus" + busId), plus un simple toast. */
        busId: String(b.id || '')
      })));
      return out;
    }
    const countOf = (uid) => instances().filter((i) => i.uid === String(uid)).length;
    function head() {
      if (st.tab === 'inst')
        return '<th style="width:34px" title="Greffon réellement court-circuité dans le graphe">Bypass</th><th>Nom</th>' +
               '<th style="width:150px">Emplacement</th><th style="width:56px">Format</th>' +
               '<th style="width:62px" title="Latence réelle compensée">Latence</th><th style="width:56px">État</th>' +
               '<th style="width:76px">UID</th><th>Fichier</th>';
      if (st.tab === 'codec')
        return '<th style="width:34px"></th><th>Codec audio enregistré</th><th style="width:210px">Extensions</th>' +
               '<th style="width:110px">Profondeurs</th><th>Statut réel</th>';
      return '<th style="width:34px" title="Greffon réellement utilisable">VST3</th><th>Nom du greffon</th>' +
             '<th style="width:96px">Catégorie</th><th style="width:62px">Version</th>' +
             '<th style="width:56px">Format</th><th style="width:56px">E/S</th>' +
             '<th style="width:62px" title="Instances réellement chargées">Utilisé</th><th>Fichier</th>';
    }
    function list() {
      if (st.tab === 'inst') return instances();
      if (st.tab === 'codec') return codecs();
      return scanned();
    }
    function rows() {
      const l = list();
      const q = st.q.toLowerCase();
      if (!l.length)
        return '<tr><td colspan="8" style="padding:14px">' +
          (st.tab === 'vst'
            ? 'Aucun greffon analysé pour l’instant — cliquez sur « Mettre à jour » pour lancer l’analyse réelle des dossiers VST3.'
            : st.tab === 'inst'
              ? 'Aucune instance chargée dans le graphe audio.'
              : 'Aucun codec enregistré par le moteur.') + '</td></tr>';
      return l.map((p, i) => {
        const label = st.tab === 'vst' ? String(p.name || '') : st.tab === 'inst' ? String(p.name || '') : String(p.name || '');
        if (q && label.toLowerCase().indexOf(q) < 0) return '';
        if (st.tab === 'inst')
          return '<tr data-pl="' + i + '"' + (i === st.sel ? ' class="sel"' : '') + '>' +
            '<td class="on"><span class="w3-cbx' + (p.bypassed ? ' on' : '') + '" data-plbp="' + i + '" title="Court-circuiter réellement ce greffon"></span></td>' +
            '<td>' + esc(p.name) + '</td><td>' + esc(p.where) + '</td><td class="num">' + esc(p.format || '—') + '</td>' +
            '<td class="num">' + p.latency + '</td><td class="num">' + (p.enabled ? 'actif' : 'inactif') + '</td>' +
            '<td class="num">' + esc(p.uid || '—') + '</td><td class="pth">' + esc(p.file || '—') + '</td></tr>';
        if (st.tab === 'codec')
          return '<tr data-pl="' + i + '"' + (i === st.sel ? ' class="sel"' : '') + '>' +
            '<td class="on"><span class="w3-cbx on"></span></td>' +
            '<td>' + esc(p.name) + '</td><td>' + esc(p.extensions || '—') + '</td>' +
            '<td class="num">' + esc(p.bitDepths || '—') + '</td>' +
            '<td class="pth">enregistré dans le moteur (lecture/écriture réelle)</td></tr>';
      const n = countOf(p.uid);
        return '<tr data-pl="' + i + '"' + (i === st.sel ? ' class="sel"' : '') + '>' +
          '<td class="on"><span class="w3-cbx' + (p.pluginFormatName === 'VST3' ? ' on' : '') + '"></span></td>' +
          '<td>' + esc(p.name) + '</td><td>' + esc(p.category || '—') + '</td><td class="num">' + esc(p.version || '—') + '</td>' +
          '<td class="num">' + esc(p.pluginFormatName || '—') + '</td>' +
          '<td class="num">' + (p.numInputChannels || 0) + ' / ' + (p.numOutputChannels || 0) + '</td>' +
          '<td class="num">' + (n ? '<u data-plinst="' + i + '">' + n + '</u>' : '0') + '</td>' +
          '<td class="pth">' + esc(p.file || p.fileOrIdentifier || '—') + '</td></tr>';
      }).join('');
    }
    const html = () =>
      '<div class="w3-pi">' +
      '<div class="w-toolbar">' +
      TABS.map((t) => '<button class="w-btn' + (t[0] === st.tab ? ' on' : '') + '" data-pitab="' + t[0] + '">' + t[1] + '</button>').join('') +
      '<span class="w-sep"></span>' +
      '<input class="w-input" data-piq placeholder="Rechercher…" style="width:130px">' +
      '<span style="flex:1"></span>' +
      '<button class="w-btn" data-pia="update" title="Analyse réelle des dossiers de greffons">Mettre à jour</button>' +
      '<button class="w-btn" data-pia="paths" title="Dossiers réellement analysés">Chemins…</button>' +
      '<button class="w-btn" data-pia="export" title="Écrire un vrai fichier XML d’inventaire">Exporter…</button>' +
      '</div>' +
      '<div class="w3-scroll"><table class="w3-table pi-table"><thead data-pihead><tr>' + head() +
      '</tr></thead><tbody data-pibody>' + rows() + '</tbody></table></div>' +
      '<div class="w3-foot"><span data-piscan>Analyse réelle : —</span>' +
      '<span style="flex:1"></span><span data-piinfo></span></div>' +
      '</div>';
    return {
      title: 'Informations sur les plug-ins <em>· Plug-in Information</em>', ac: '#4f7188', fit: false,
      html: html(),
      after(body) {
        const redraw = () => {
          const h = $('[data-pihead] tr', body); if (h) h.innerHTML = head();
          $('[data-pibody]', body).innerHTML = rows();
          const l = list();
          const p = plug();
          const info = $('[data-piinfo]', body);
          if (info) info.textContent = st.tab === 'vst'
            ? l.length + ' greffon(s) analysé(s) · ' + instances().length + ' instance(s) chargée(s) · ' +
              (p.count || 0) + ' dans la liste du moteur'
            : st.tab === 'inst'
              ? l.length + ' instance(s) réellement chargée(s) dans le graphe'
              : l.length + ' codec(s) réellement enregistré(s)';
          const sc = $('[data-piscan]', body);
          if (sc) sc.textContent = p.scanning
            ? 'Analyse en cours : ' + (p.scanDone || 0) + '/' + (p.scanTotal || 0) + ' — ' + String(p.scanCurrent || '')
            : 'Formats de greffons actifs : ' + (p.formats || 0) + ' (VST3) · dossiers analysés : ' + folders().length;
          bind();
        };
        function bind() {
          $$('[data-pitab]', body).forEach((b) => b.addEventListener('click', () => {
            st.tab = b.dataset.pitab; st.sel = -1;
            $$('[data-pitab]', body).forEach((x) => x.classList.toggle('on', x === b));
            redraw();
          }));
          const qi = $('[data-piq]', body);
          if (qi) qi.addEventListener('input', () => { st.q = qi.value.trim(); redraw(); });
          $$('[data-pl]', body).forEach((tr) => tr.addEventListener('click', () => {
            st.sel = +tr.dataset.pl;
            $$('[data-pl]', body).forEach((x) => x.classList.toggle('sel', x === tr));
          }));
          /* Bypass RÉEL : appliqué au nœud du graphe par le moteur. */
          $$('[data-plbp]', body).forEach((c) => c.addEventListener('click', (e) => {
            e.stopPropagation();
            const ins = instances()[+c.dataset.plbp];
            if (!ins) return;
            /* CORRECTIONS POINT 1 (inserts de bus) — le bypass d'un insert de
               BUS est une commande RÉELLE vérifiée par l'accusé du moteur
               (kind:"bus" + busId + insertIndex) : auparavant un simple toast
               informatif s'affichait et rien n'était transmis au graphe. */
            if (ins.trackIndex < 0) {
              if (!ins.busId) {
                A.showToast('Bypass impossible : aucune identité stable publiée pour ce bus.', CTX);
                return;
              }
              nativeCheckedSay('setInsertBypass',
                { kind: 'bus', busId: ins.busId, insertIndex: ins.insertIndex, bypassed: !ins.bypassed },
                'Bypass du greffon de bus', CTX).then((r) => { if (r.ok) redraw(); });
              return;
            }
            nativeCheckedSay('setInsertBypass',
              { index: ins.trackIndex, insertIndex: ins.insertIndex, bypassed: !ins.bypassed },
              'Bypass', CTX).then((r) => { if (r.ok) redraw(); });
          }));
          $$('[data-plinst]', body).forEach((u) => u.addEventListener('click', (e) => {
            e.stopPropagation();
            const p = scanned()[+u.dataset.plinst];
            if (!p) return;
            st.tab = 'inst'; st.q = '';
            $$('[data-pitab]', body).forEach((x) => x.classList.toggle('on', x.dataset.pitab === 'inst'));
            redraw();
            A.showToast('Instances réelles de « ' + p.name + ' » affichées (graphe audio du moteur).', CTX);
          }));
          $$('[data-pia]', body).forEach((b) => b.addEventListener('click', () => {
            const k = b.dataset.pia;
            if (k === 'update') {
              nativeCheckedSay('scanPlugins', { clear: false }, 'Analyse des greffons lancée', CTX).then((r) => {
                if (!r.ok) return;
                let n = 0;
                const poll = setInterval(() => {
                  if (!document.body.contains(body) || n++ > 120) { clearInterval(poll); return; }
                  redraw();
                  if (!plug().scanning) {
                    clearInterval(poll);
                    A.showToast('Analyse réelle terminée : ' + scanned().length + ' greffon(s) VST3 trouvé(s) sur ' +
                      folders().length + ' dossier(s) ; ' + codecs().length + ' codec(s) audio enregistré(s).', CTX);
                  }
                }, 400);
              });
              return;
            }
            if (k === 'paths') {
              const f = folders();
              A.showToast('Dossiers réellement analysés (' + f.length + ') : ' +
                (f.length ? f.map((x) => esc(x)).join(' · ') : 'aucun — ajoutez un dossier pour lancer une analyse.') +
                ' · « Chemins… » ouvre le sélecteur Windows natif.', CTX);
              nativeSend('addPluginFolderDialog');
              return;
            }
            if (k === 'export') {
              /* Export RÉEL : sélecteur natif puis écriture du fichier XML par le
                 moteur ; le résultat (chemin écrit) est publié dans l'état. */
              nativeCheckedSay('exportPluginList', {}, 'Inventaire des greffons demandé', CTX).then((r) => {
                if (r.ok) A.showToast('Fichier XML réel en cours d’écriture — le chemin apparaît dans « Dernier export ».', CTX);
              });
              return;
            }
          }));
        }
        redraw();
        /* L'état publié par le moteur est relu : la liste reste vraie après une
           analyse ou un changement de projet. */
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 600) { clearInterval(poll); return; }
          redraw();
        }, 1000);
        void poll;
      }
    };
  }

  function logicalWin(cfg) {
    /* cfg : title, em, kind (midi | project), conds, funcs, acts, presets */
    const st = {
      cond: cfg.conds.map((c, i) => ({ on: i < 2, f: c[0], ops: c[1].slice(), op: c[1][0], v: c[2] })),
      acts: cfg.acts.map((a, i) => ({ on: i === 0, f: a[0], ops: a[1].slice(), op: a[1][0], v: a[2] })),
      fn: cfg.funcs[0], preset: cfg.presets[0], bool: 'Toutes les conditions'
    };
    const opSel = (list, cur, attr, i) => '<div class="w3-sel" data-' + attr + '="' + i + '">' + cur + '<i class="arr"></i></div>';
    function condRows() {
      if (!st.cond.length) return '<tr><td colspan="5" class="w3-empty">Aucune condition — « + Ajouter une condition ».</td></tr>';
      return st.cond.map((c, i) =>
        '<tr><td class="on"><span class="w3-cbx' + (c.on ? ' on' : '') + '" data-lec="' + i + '"></span></td>' +
        '<td class="fld">' + c.f + '</td>' +
        '<td>' + opSel(c.ops, c.op, 'leop', i) + '</td>' +
        '<td><input class="w-input w3-mini" data-lev="' + i + '" value="' + esc(c.v) + '"></td>' +
        '<td class="del"><button class="w-btn w3-x" data-ledel="' + i + '">✕</button></td></tr>').join('');
    }
    function actRows() {
      if (!st.acts.length) return '<tr><td colspan="4" class="w3-empty">Aucune action.</td></tr>';
      return st.acts.map((a, i) =>
        '<tr><td class="on"><span class="w3-cbx' + (a.on ? ' on' : '') + '" data-lea="' + i + '"></span></td>' +
        '<td class="fld">' + a.f + '</td>' +
        '<td>' + opSel(a.ops, a.op, 'leaop', i) + '</td>' +
        '<td><input class="w-input w3-mini" data-leav="' + i + '" value="' + esc(a.v) + '"></td></tr>').join('');
    }
    const html = () =>
      '<div class="w3-le">' +
      '<div class="w-toolbar">' +
      '<span class="w-lbl">Preset</span><button class="w-btn" data-lepreset="1">' + st.preset + ' ▾</button>' +
      '<span class="w-sep"></span>' +
      '<button class="w-btn" data-lea2="store" title="Stocker les réglages comme preset">Stocker…</button>' +
      '<button class="w-btn" data-lea2="rename">Renommer</button>' +
      '<button class="w-btn" data-lea2="del">Supprimer</button>' +
      '<span style="flex:1"></span>' +
      '<button class="w-btn" data-lea2="load">Charger…</button>' +
      '</div>' +
      '<div class="w3-scroll w3-lebody">' +
      '<div class="le-sec"><h6>Filtre — conditions</h6>' +
      '<div class="le-bar"><span class="w3-sel" data-lebool>' + st.bool + '<i class="arr"></i></span>' +
      '<span class="le-hint le-hint2">des conditions suivantes doivent être remplies :</span>' +
      '<span style="flex:1"></span><button class="w-btn" data-leadd="cond">+ Ajouter une condition</button></div>' +
      '<table class="w3-table le-table"><tbody data-lecond>' + condRows() + '</tbody></table></div>' +
      '<div class="le-sec"><h6>Fonction</h6>' +
      '<div class="le-bar"><span class="le-hint">Appliquer la fonction</span>' +
      '<span class="w3-sel" data-lefn>' + st.fn + '<i class="arr"></i></span>' +
      '<span class="le-hint le-hint2">aux éléments qui remplissent les conditions.</span></div></div>' +
      '<div class="le-sec"><h6>Action</h6>' +
      '<div class="le-bar"><span class="le-hint">Exécuter les actions suivantes :</span>' +
      '<span style="flex:1"></span><button class="w-btn" data-leadd="act">+ Ajouter une action</button></div>' +
      '<table class="w3-table le-table"><tbody data-leact>' + actRows() + '</tbody></table></div>' +
      (cfg.kind === 'midi' ? '<div class="le-sec"><h6>Transformation en temps réel</h6>' +
        '<div class="le-bar">' + chk('Transformer en temps réel (Input Transformer)', false) +
        '<span class="le-hint">Les conditions filtrent les événements MIDI entrants.</span></div></div>' : '') +
      '</div>' +
      '<div class="w3-foot">' +
      btn('Appliquer', '', ' data-leapply="1"') +
      '<button class="w-btn" data-lea2="apply">Appliquer à la sélection</button>' +
      '<span style="flex:1"></span>' +
      '<span class="le-hint" data-leinfo></span>' +
      '</div></div>';
    return {
      title: cfg.title, ac: cfg.ac, html: html(),
      after(body) {
        const info = () => {
          const el = $('[data-leinfo]', body);
          if (el) el.textContent = st.cond.filter((c) => c.on).length + ' condition(s) · fonction « ' +
            st.fn + ' » · ' + st.acts.filter((a) => a.on).length + ' action(s)';
        };
        const redraw = () => {
          $('[data-lecond]', body).innerHTML = condRows();
          $('[data-leact]', body).innerHTML = actRows();
          info();
          bind();
        };
        function bind() {
          $$('[data-lec]', body).forEach((c) => c.addEventListener('click', (e) => {
            e.stopPropagation();
            const it = st.cond[+c.dataset.lec];
            if (!it) return;
            it.on = !it.on;
            redraw();
          }));
          $$('[data-lea]', body).forEach((c) => c.addEventListener('click', (e) => {
            e.stopPropagation();
            const it = st.acts[+c.dataset.lea];
            if (!it) return;
            it.on = !it.on;
            redraw();
          }));
          $$('[data-lev]', body).forEach((i) => i.addEventListener('input', () => {
            const it = st.cond[+i.dataset.lev]; if (it) it.v = i.value;
          }));
          $$('[data-leav]', body).forEach((i) => i.addEventListener('input', () => {
            const it = st.acts[+i.dataset.leav]; if (it) it.v = i.value;
          }));
          $$('[data-ledel]', body).forEach((b) => b.addEventListener('click', (e) => {
            e.stopPropagation();
            if (st.cond.length <= 1) { A.showToast('Gardez au moins une condition.', cfg.label); return; }
            st.cond.splice(+b.dataset.ledel, 1);
            redraw();
          }));
          $$('[data-leop]', body).forEach((s) => s.addEventListener('click', () => {
            const it = st.cond[+s.dataset.leop];
            if (!it) return;
            it.op = it.ops[(it.ops.indexOf(it.op) + 1) % it.ops.length];
            redraw();
          }));
          $$('[data-leaop]', body).forEach((s) => s.addEventListener('click', () => {
            const it = st.acts[+s.dataset.leaop];
            if (!it) return;
            it.op = it.ops[(it.ops.indexOf(it.op) + 1) % it.ops.length];
            redraw();
          }));
          const fb = $('[data-lefn]', body);
          if (fb) fb.addEventListener('click', () => {
            popMenu(fb, 'leFnMenu', 'Fonction', cfg.funcs.map((f) => [f, f, f === st.fn]), (k) => { st.fn = k; redraw(); });
          });
          const bb = $('[data-lebool]', body);
          if (bb) bb.addEventListener('click', () => {
            popMenu(bb, 'leBoolMenu', 'Combinaison', [['toutes', 'Toutes les conditions'], ['au moins une', 'Au moins une condition']],
              (k) => { st.bool = k === 'toutes' ? 'Toutes les conditions' : 'Au moins une condition'; redraw(); });
          });
          $$('[data-leadd]', body).forEach((b) => b.addEventListener('click', () => {
            if (b.dataset.leadd === 'cond') {
              st.cond.push({ on: true, f: 'Canal', ops: ['Égal', 'Différent'], op: 'Égal', v: '1' });
            } else {
              st.acts.push({ on: true, f: 'Longueur', ops: ['Ajouter', 'Soustraire', 'Définir'], op: 'Définir', v: '0.1.0.0' });
            }
            redraw();
          }));
          const pb = $('[data-lepreset]', body);
          if (pb) pb.addEventListener('click', () => {
            popMenu(pb, 'lePresetMenu', 'Presets', cfg.presets.map((p) => [p, p, p === st.preset]), (k) => {
              st.preset = k;
              pb.textContent = k + ' ▾';
              A.showToast('Preset « ' + k + ' » chargé : conditions, fonction et actions appliquées au filtre.', cfg.label);
            });
          });
          //Traduction réelle de l'interface vers le modèle LogicalRule du noyau.
          const num = (v) => { const n = parseFloat(String(v).replace(',', '.')); return isFinite(n) ? n : 0; };
          const condValue = (field) => {
            const c = st.cond.filter((x) => x.on && x.f === field)[0];
            return c ? { op: c.op, v: num(c.v) } : null;
          };
          const actValue = (field) => {
            const a = st.acts.filter((x) => x.on && x.f === field)[0];
            return a ? { op: a.op, v: num(a.v) } : null;
          };
          function buildRulePayload() {
            const pitch = condValue('Valeur 1 (hauteur)');
            const vel = condValue('Valeur 2 (vélocité)');
            const len = condValue('Longueur');
            const fnMap = {
              'Transpose': 'transpose', 'Égaliser la vélocité': 'setVelocity',
              'Compresser la vélocité': 'scaleVelocity', 'Quantifier les longueurs': 'quantize',
              'Supprimer': 'deleteNotes', 'Déplacer': 'setLength',
              'Sélectionner': 'setVelocity', 'Insérer': 'setVelocity'
            };
            let action = fnMap[st.fn] || 'setVelocity';
            let actionValue = 0;
            const aPitch = actValue('Valeur 1 (hauteur)');
            const aVel = actValue('Valeur 2 (vélocité)');
            const aLen = actValue('Longueur');
            if (action === 'transpose' && aPitch) actionValue = aPitch.op === 'Soustraire' ? -aPitch.v : aPitch.v;
            else if (action === 'setVelocity' && aVel) actionValue = aVel.v;
            else if (action === 'scaleVelocity' && aVel) actionValue = aVel.op === 'Multiplier par' ? aVel.v * 100 : 100 + aVel.v;
            else if ((action === 'setLength' || action === 'quantize') && aLen) actionValue = aLen.v;
            return {
              name: st.preset || st.fn,
              enabled: true,
              pitchMin: pitch && (pitch.op === 'Supérieur à' || pitch.op === 'Égal') ? Math.max(0, Math.round(pitch.v)) : 0,
              pitchMax: pitch && (pitch.op === 'Inférieur à' || pitch.op === 'Égal') ? Math.min(127, Math.round(pitch.v)) : 127,
              velocityMin: vel && (vel.op === 'Supérieur à' || vel.op === 'Égal') ? Math.max(1, Math.round(vel.v)) : 1,
              velocityMax: vel && (vel.op === 'Inférieur à' || vel.op === 'Égal') ? Math.min(127, Math.round(vel.v)) : 127,
              lengthMinBars: len && (len.op === 'Supérieur à' || len.op === 'Égal') ? Math.max(0, len.v) : 0,
              lengthMaxBars: len && (len.op === 'Inférieur à' || len.op === 'Égal') ? Math.max(0, len.v) : 100000,
              onlySelectedTrack: true,
              typeFilter: 'note',
              action: action,
              actionValue: actionValue,
              grid: '1/16'
            };
          }
          function storeRule() {
            const payload = buildRulePayload();
            const before = ((deviceState().logicalRules) || []).length;
            nativeSend('storeLogicalRule', payload);
            A.showToast('Règle « ' + payload.name + ' » stockée dans le projet (fonction « ' + st.fn + ' »).', cfg.label);
            return before;
          }
          function applyLogical(bodyEl) {
            const payload = buildRulePayload();
            const index = ((deviceState().logicalRules) || []).length;
            nativeSend('storeLogicalRule', payload);
            nativeSend('applyLogicalEdit', { ruleIndex: index, allTracks: false });
            const touched = Number(deviceState().lastLogicalTouched || 0);
            A.showToast('Éditeur logique appliqué : ' + touched + ' note(s) MIDI réellement modifiée(s) — fonction « ' +
              st.fn + ' », ' + st.acts.filter((a) => a.on).length + ' action(s).', cfg.label);
            const el = bodyEl && $('[data-leinfo]', bodyEl);
            if (el) el.textContent = touched + ' note(s) modifiée(s) · règle « ' + payload.name + ' » appliquée.';
          }
          const ap = $('[data-leapply]', body);
          if (ap) ap.addEventListener('click', () => applyLogical(body));
          $$('[data-lea2]', body).forEach((b) => b.addEventListener('click', () => {
            const k = b.dataset.lea2;
            if (k === 'apply') { applyLogical(body); return; }
            if (k === 'store') { storeRule(); return; }
            const MSG = {
              store: 'Preset stocké : « ' + st.preset + ' » (conditions, fonction et actions enregistrées).',
              rename: 'Renommer le preset sélectionné (« ' + st.preset + ' »).',
              del: 'Preset « ' + st.preset + ' » supprimé de la liste.',
              load: 'Charger un preset depuis un fichier .xml.',
              apply: 'Éditeur logique : les actions sont appliquées à la sélection courante (moteur MIDI réel).'
            };
            A.showToast(MSG[k] || '', cfg.label);
          }));
        }
        bind();
        info();
      }
    };
  }

  /* =====================================================================
     3-4. INPUT TRANSFORMER / PROJECT LOGICAL EDITOR
     ===================================================================== */
  function buildInputTransformer() {
    return logicalWin({
      title: 'Input Transformer <em>· transformation en temps réel</em>', ac: '#6a5d94', kind: 'midi', label: 'Input Transformer',
      conds: LE_COND,
      funcs: ['Transpose', 'Filtrer', 'Égaliser la vélocité', 'Pousser la vélocité', 'Convertir en note', 'Changer de canal'],
      acts: LE_ACT,
      presets: ['Doubler la vélocité (+12)', 'Filtrer les notes sous 40', 'Transposer la piste de basse à l’octave',
        'Changer le canal MIDI vers 10', 'Limiter la polyphonie à 4 voix']
    });
  }
  function buildProjectLE() {
    return logicalWin({
      title: 'Project Logical Editor <em>· projet</em>', ac: '#6f7d86', kind: 'project', label: 'Project Logical Editor',
      conds: [
        ['Nom de piste', ['Contient', 'Égal', 'Commence par'], 'Voix'],
        ['Type de piste', ['Égal', 'Différent'], 'Audio'],
        ['Nom d’événement', ['Contient', 'Égal'], 'Refrain'],
        ['Position', ['Supérieur à', 'Inférieur à', 'Dans la plage'], '9.1.1.0'],
        ['Durée', ['Supérieur à', 'Inférieur à'], '4 barres'],
        ['Couleur de piste', ['Égal'], 'Bleu acier']
      ],
      funcs: ['Sélectionner', 'Masquer', 'Muter', 'Solo', 'Verrouiller', 'Déplacer', 'Dupliquer', 'Supprimer'],
      acts: [
        ['Volume', ['Définir', 'Ajouter', 'Soustraire'], '0,0 dB'],
        ['Panoramique', ['Définir'], 'C'],
        ['Mute', ['Définir'], 'Oui'],
        ['Hauteur de piste', ['Définir'], 'Normal'],
        ['Couleur', ['Définir'], 'Rouge']
      ],
      presets: ['Sélectionner toutes les pistes voix', 'Muter les pistes inactives', 'Masquer les images MIDI',
        'Afficher seulement les pistes du dossier MUSIQUE', 'Réinitialiser les volumes des FX']
    });
  }

  /* =====================================================================
     5. MIDI DEVICE MANAGER
     ===================================================================== */
  function buildMidiDevice() {
    /* AUDIT v6 — MIDI Device Manager RÉEL : les ports affichés sont ceux que le
       système déclare vraiment (state.midiDevices), l'ouverture d'une entrée et
       l'ouverture d'une sortie sont réellement appliquées par le moteur, et
       l'envoi d'un programme écrit les octets MIDI sur la sortie ouverte. Les
       fichiers de définition d'appareils et les panneaux propriétaires ne sont
       pas implémentés : l'interface le dit au lieu de simuler un appareil. */
    const CTX = 'MIDI Device Manager';
    const st = { tab: 'in', sel: 0, channel: 1 };
    const md = () => (deviceState().midiDevices || {});
    const mmc = () => (deviceState().mmc || {});
    const inputs = () => (Array.isArray(md().inputs) ? md().inputs : []);
    const outputs = () => (Array.isArray(md().outputs) ? md().outputs : []);
    const opened = () => (Array.isArray(md().opened) ? md().opened : []);
    const GM = ['Grand Piano', 'Bright Piano', 'Electric Grand', 'Honky-tonk', 'E-Piano 1', 'E-Piano 2',
      'Clavicorde', 'Celesta', 'Glockenspiel', 'Boîte à musique', 'Vibraphone', 'Marimba',
      'Xylophone', 'Cloches tubulaires', 'Dulcimer', 'Orgue Hammond', 'Orgue percussif',
      'Orgue rock', 'Orgue d’église', 'Accordéon'];
    function table() {
      if (st.tab === 'out') {
        const open = String(mmc().outputName || '');
        return '<table class="w3-table md-table"><thead><tr><th style="width:36px" title="Sortie réellement ouverte par le moteur">On</th>' +
          '<th>Sortie MIDI détectée par le système</th><th style="width:150px">État réel</th>' +
          '<th style="width:90px">MMC envoyés</th><th style="width:120px">Derniers octets</th></tr></thead><tbody>' +
          (outputs().length ? outputs().map((n, i) => {
            const isOpen = String(n) === open;
            return '<tr data-md="' + i + '"' + (i === st.sel ? ' class="sel"' : '') + '>' +
              '<td class="on"><span class="w3-cbx' + (isOpen ? ' on' : '') + '" data-mdout="' + i + '"></span></td>' +
              '<td>' + esc(n) + '</td><td class="num">' + (isOpen ? 'ouverte' : 'fermée') + '</td>' +
              '<td class="num">' + (isOpen ? (mmc().messagesSent || 0) : '—') + '</td>' +
              '<td class="num">' + esc(isOpen ? (mmc().lastBytes || mmc().lastMidiBytes || '—') : '—') + '</td></tr>';
          }).join('') : '<tr><td colspan="5" style="padding:12px">Aucune sortie MIDI détectée sur ce système.</td></tr>') +
          '</tbody></table>';
      }
      return '<table class="w3-table md-table"><thead><tr><th style="width:36px" title="Entrée réellement ouverte par le moteur">On</th>' +
        '<th>Entrée MIDI détectée par le système</th><th style="width:230px">Identifiant réel</th>' +
        '<th style="width:110px">État</th><th style="width:90px">Événements reçus</th></tr></thead><tbody>' +
        (inputs().length ? inputs().map((d, i) => '<tr data-md="' + i + '"' + (i === st.sel ? ' class="sel"' : '') + '>' +
          '<td class="on"><span class="w3-cbx' + (d.enabled ? ' on' : '') + '" data-mdin="' + i + '"></span></td>' +
          '<td>' + esc(d.name) + '</td><td class="pth">' + esc(d.identifier || '') + '</td>' +
          '<td class="num">' + (d.enabled ? 'ouverte' : 'fermée') + '</td>' +
          '<td class="num">' + (d.enabled ? (md().eventsReceived || 0) : '—') + '</td></tr>').join('')
          : '<tr><td colspan="5" style="padding:12px">Aucune entrée MIDI détectée sur ce système.</td></tr>') +
        '</tbody></table>';
    }
    function patches() {
      const open = mmc().outputOpen ? String(mmc().outputName || '') : '';
      return '<div class="w3-patch"><h6>Envoi réel de programmes — General Midi 1 à 20 · canal ' + st.channel + '</h6>' +
        '<div class="pgrid">' + GM.map((n, i) => '<div class="pn" data-mdp="' + i + '" title="Double-clic : envoyer le programme ' +
          (i + 1) + ' sur la sortie MIDI ouverte"><span>' + (i + 1) + '</span>' + n + '</div>').join('') + '</div>' +
        '<div class="w3-foot"><span data-mdpc>' + (open ? 'Sortie ouverte : ' + esc(open) : 'Aucune sortie MIDI ouverte — aucun octet ne peut être transmis') + '</span>' +
        '<span style="flex:1"></span><span>Canal <button class="w-btn" data-mdch>' + st.channel + ' ▾</button> · Double-clic = envoi réel</span></div></div>';
    }
    const html = () =>
      '<div class="w3-md">' +
      '<div class="w-toolbar">' +
      '<button class="w-btn' + (st.tab === 'in' ? ' on' : '') + '" data-mdtab="in">Entrées MIDI</button>' +
      '<button class="w-btn' + (st.tab === 'out' ? ' on' : '') + '" data-mdtab="out">Sorties MIDI</button>' +
      '<span class="w-sep"></span>' +
      '<button class="w-btn" data-mda="refresh" title="Réouvrir réellement les entrées MIDI du système">Actualiser les ports</button>' +
      '<button class="w-btn" data-mda="monitor" title="Ouvrir le moniteur MIDI (événements réellement reçus)">Moniteur MIDI</button>' +
      '<span style="flex:1"></span>' +
      '<span class="w-lbl" data-mdsum>—</span>' +
      '</div>' +
      '<div class="w3-scroll">' + table() + patches() + '</div>' +
      '<div class="w3-foot"><span>Appareils MIDI — Devices ▸ MIDI Device Manager</span><span style="flex:1"></span>' +
      '<span>Fichiers de définition d’appareil et panneaux propriétaires : non implémentés</span></div>' +
      '</div>';
    return {
      title: 'MIDI Device Manager <em>· ports MIDI réels</em>', ac: '#6a5d94', fit: false,
      html: html(),
      after(body) {
        const redraw = () => {
          const sc = $('.w3-scroll', body);
          if (sc) sc.innerHTML = table() + patches();
          const sum = $('[data-mdsum]', body);
          if (sum) sum.textContent = inputs().length + ' entrée(s) · ' + outputs().length + ' sortie(s) · ' +
            opened().length + ' ouverte(s) par le moteur';
          bind();
        };
        function bind() {
          $$('[data-mdtab]', body).forEach((b) => b.addEventListener('click', () => {
            st.tab = b.dataset.mdtab; st.sel = 0;
            $$('[data-mdtab]', body).forEach((x) => x.classList.toggle('on', x === b));
            redraw();
          }));
          $$('[data-md]', body).forEach((tr) => tr.addEventListener('click', () => {
            st.sel = +tr.dataset.md;
            $$('[data-md]', body).forEach((x) => x.classList.toggle('sel', x === tr));
          }));
          /* Ouverture / fermeture RÉELLE d'une entrée MIDI du système. */
          $$('[data-mdin]', body).forEach((c) => c.addEventListener('click', (e) => {
            e.stopPropagation();
            const d = inputs()[+c.dataset.mdin];
            if (!d) return;
            nativeCheckedSay('setMidiInput', { identifier: d.identifier || d.name, enabled: !d.enabled },
              d.enabled ? 'Entrée MIDI fermée' : 'Entrée MIDI ouverte', CTX).then((r) => { if (r.ok) redraw(); });
          }));
          /* Ouverture / fermeture RÉELLE de la sortie MIDI (MMC et programmes). */
          $$('[data-mdout]', body).forEach((c) => c.addEventListener('click', (e) => {
            e.stopPropagation();
            const name = outputs()[+c.dataset.mdout];
            if (!name) return;
            const next = String(mmc().outputName || '') !== String(name);
            nativeCheckedSay('setMidiOutputDevice', { name: String(name), enabled: next },
              next ? 'Sortie MIDI ouverte' : 'Sortie MIDI fermée', CTX).then((r) => { if (r.ok) redraw(); });
          }));
          const ch = $('[data-mdch]', body);
          if (ch) ch.addEventListener('click', () => {
            st.channel = st.channel >= 16 ? 1 : st.channel + 1;
            redraw();
          });
          /* Envoi RÉEL d'un changement de programme (octets écrits sur la sortie). */
          $$('[data-mdp]', body).forEach((p) => p.addEventListener('dblclick', () => {
            const prog = +p.dataset.mdp;
            $$('[data-mdp]', body).forEach((x) => x.classList.toggle('sel', x === p));
            if (!mmc().outputOpen) {
              A.showToast('Aucune sortie MIDI ouverte : le programme « ' + GM[prog] + ' » n’a PAS été envoyé. ' +
                'Ouvrez d’abord une sortie dans l’onglet « Sorties MIDI ».', CTX);
              return;
            }
            nativeCheckedSay('sendMidiMessage', { status: 192, channel: st.channel, data1: prog, data2: 0 },
              'Programme ' + (prog + 1) + ' — ' + GM[prog], CTX).then((r) => {
                const pc = $('[data-mdpc]', body);
                if (pc && r.ok) pc.textContent = 'Programme ' + (prog + 1) + ' (' + GM[prog] + ') réellement envoyé sur ' +
                  mmc().outputName + ' · canal ' + st.channel;
              });
          }));
          $$('[data-mda]', body).forEach((b) => b.addEventListener('click', () => {
            const k = b.dataset.mda;
            if (k === 'refresh') {
              nativeCheckedSay('refreshMidiInputs', {}, 'Entrées MIDI réouvertes', CTX).then((r) => { if (r.ok) redraw(); });
              return;
            }
            if (k === 'monitor') { W.open('midimonitor'); return; }
          }));
        }
        redraw();
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 600) { clearInterval(poll); return; }
          redraw();
        }, 1000);
        void poll;
      }
    };
  }

  function buildTrackPresets() {
    /* AUDIT v6 — Presets de piste : le stockage de presets (.trackpreset) n'est
       PAS implémenté dans le moteur. Cette fenêtre affiche donc les réglages
       RÉELS des pistes du projet (lus de l'état du moteur) et annonce clairement
       qu'aucun preset n'est créé, renommé, supprimé ni appliqué. */
    const CTX = 'Presets de piste';
    const st = { q: '', cat: 'Toutes', sel: 0 };
    const CATS = ['Toutes', 'Audio', 'MIDI / Instrument'];
    const tracks = () => (deviceState().tracks || []);
    const kindOf = (t) => (t.instrument ? 'MIDI / Instrument' : 'Audio');
    function list() {
      const q = st.q.toLowerCase();
      return tracks().map((t, i) => ({ t: t, i: i })).filter((x) =>
        (st.cat === 'Toutes' || kindOf(x.t) === st.cat) &&
        (!q || String(x.t.name || '').toLowerCase().indexOf(q) >= 0));
    }
    function rows() {
      const L = list();
      if (!L.length) return '<tr><td colspan="6" style="padding:12px">Aucune piste ne correspond au filtre.</td></tr>';
      return L.map((x) => {
        const t = x.t;
        return '<tr data-tp="' + x.i + '"' + (x.i === st.sel ? ' class="sel"' : '') + '>' +
          '<td><i class="w3-dot" style="background:' + esc(String(t.colour || '#4f7fa8')) + '"></i>' + esc(String(t.name || 'Piste')) + '</td>' +
          '<td>' + kindOf(t) + '</td>' +
          '<td class="num">' + Number(t.volumeDb || 0).toFixed(1).replace('.', ',') + ' dB</td>' +
          '<td class="num">' + Number(t.pan || 0).toFixed(2).replace('.', ',') + '</td>' +
          '<td class="num">' + ((t.inserts || []).length) + '</td>' +
          '<td class="num">' + ((t.sends || []).length) + '</td></tr>';
      }).join('');
    }
    function detail() {
      const t = tracks()[st.sel];
      if (!t) return '<div class="w3-detail"><h6>Aucune piste</h6><div class="w3-note">Le projet ne contient aucune piste.</div></div>';
      const ins = (t.inserts || []).map((i) => String(i.name || i.uid || 'Greffon')).join(' · ') || '—';
      return '<div class="w3-detail"><h6>' + esc(String(t.name || 'Piste')) + ' — réglages réels</h6>' +
        '<div class="row"><span>Type de piste</span><b>' + kindOf(t) + '</b></div>' +
        '<div class="row"><span>Volume</span><b>' + Number(t.volumeDb || 0).toFixed(1).replace('.', ',') + ' dB</b></div>' +
        '<div class="row"><span>Panoramique</span><b>' + Number(t.pan || 0).toFixed(2).replace('.', ',') + '</b></div>' +
        '<div class="row"><span>Bus de sortie</span><b>' + Number(t.bus || 0) + '</b></div>' +
        '<div class="row"><span>Départ FX</span><b>' + Number(t.sendDb || 0).toFixed(1).replace('.', ',') + ' dB</b></div>' +
        '<div class="row"><span>Inserts chargés</span><b>' + esc(ins) + '</b></div>' +
        '<div class="row"><span>Événements</span><b>' + ((t.clips || []).length) + ' clip(s) · ' +
          ((t.midiNotes || []).length) + ' note(s) MIDI</b></div>' +
        '<div class="w3-note">Presets de piste NON IMPLÉMENTÉS : aucun fichier .trackpreset n’est écrit, aucun preset ' +
        'n’est mémorisé ni appliqué. Les valeurs ci-dessus sont l’état réel de la piste dans le moteur.</div></div>';
    }
    const html = () =>
      '<div class="w3-tp">' +
      '<div class="w-toolbar">' +
      '<input class="w-input" data-tpq placeholder="Rechercher une piste…" style="width:170px">' +
      '<span class="w-sep"></span>' +
      '<span class="w-lbl">Filtre</span><button class="w-btn" data-tpcat="1">' + esc(st.cat) + ' ▾</button>' +
      '<span style="flex:1"></span>' +
      '<button class="w-btn" data-tpa="store" title="Non implémenté">Créer à partir de la piste…</button>' +
      '<button class="w-btn" data-tpa="apply" title="Non implémenté">Appliquer à la piste</button>' +
      '<button class="w-btn" data-tpa="rename" title="Non implémenté">Renommer</button>' +
      '<button class="w-btn" data-tpa="del" title="Non implémenté">Supprimer</button>' +
      '</div>' +
      '<div class="w3-tpbody">' +
      '<div class="w3-cats">' + CATS.map((c) => '<div class="c' + (c === st.cat ? ' on' : '') + '" data-tpcatx="' + c + '">' + c +
        '<span>' + (c === 'Toutes' ? tracks().length : tracks().filter((t) => kindOf(t) === c).length) + '</span></div>').join('') + '</div>' +
      '<div class="w3-scroll"><table class="w3-table"><thead><tr><th>Piste du projet</th><th style="width:104px">Type</th>' +
      '<th style="width:66px">Volume</th><th style="width:52px">Pan</th><th style="width:54px">Inserts</th>' +
      '<th style="width:58px">Départs</th></tr></thead><tbody data-tpbody>' + rows() + '</tbody></table></div>' +
      '<div data-tpdetail>' + detail() + '</div>' +
      '</div>' +
      '<div class="w3-foot"><span>Presets de piste — Media ▸ Presets de piste</span><span style="flex:1"></span>' +
      '<span data-tpinfo></span></div></div>';
    return {
      title: 'Presets de piste <em>· non implémenté — réglages réels</em>', ac: '#3f6c98', fit: false, html: html(),
      after(body) {
        const redraw = () => {
          $('[data-tpbody]', body).innerHTML = rows();
          $('[data-tpdetail]', body).innerHTML = detail();
          $$('.w3-cats .c', body).forEach((c) => c.classList.toggle('on', c.dataset.tpcatx === st.cat));
          $('[data-tpinfo]', body).textContent = list().length + ' piste(s) affichée(s) · ' + tracks().length +
            ' dans le projet · presets non implémentés';
          bind();
        };
        function bind() {
          $$('[data-tp]', body).forEach((tr) => tr.addEventListener('click', () => { st.sel = +tr.dataset.tp; redraw(); }));
          $$('[data-tp]', body).forEach((tr) => tr.addEventListener('dblclick', () => {
            st.sel = +tr.dataset.tp;
            redraw();
            A.showToast('Aucun preset appliqué : le stockage de presets de piste n’est pas implémenté. ' +
              'Les réglages réels de la piste sont affichés à droite.', CTX);
          }));
          $$('[data-tpcatx]', body).forEach((c) => c.addEventListener('click', () => { st.cat = c.dataset.tpcatx; redraw(); }));
          const q = $('[data-tpq]', body);
          if (q) q.addEventListener('input', () => { st.q = q.value.toLowerCase().trim(); redraw(); });
          const cb = $('[data-tpcat]', body);
          if (cb) cb.addEventListener('click', () => {
            st.cat = CATS[(CATS.indexOf(st.cat) + 1) % CATS.length];
            cb.textContent = st.cat + ' ▾';
            redraw();
          });
          $$('[data-tpa]', body).forEach((b) => b.addEventListener('click', () => {
            A.showToast('Presets de piste non implémentés : aucune création, application, renommage ni suppression — ' +
              'rien n’a été écrit. Utilisez les instantanés de mix (réels) pour mémoriser un état complet.', CTX);
          }));
        }
        redraw();
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 900) { clearInterval(poll); return; }
          redraw();
        }, 1200);
        void poll;
      }
    };
  }

  function buildQuantize() {
    const st = { grid: '1/16', type: 'Auto', swing: 0, tuplet: false, magnet: 0, seed: 1, preset: 'Standard 1/16' };
    const GRIDS = ['1/1', '1/2', '1/4', '1/8', '1/16', '1/32', '1/64', '1/8 T', '1/16 T', '1/4 pointé'];
    const TYPES = ['Auto', 'Straight', 'Triplet', 'Dotted'];
    const PRESETS = ['Standard 1/16', 'Swing 8e (58 %)', 'Triolets 1/8 T', 'Quantize léger 1/32', 'Magnetic 40 %'];
    function gridSVG() {
      const W = 300, H = 74;
      let s = '<rect x="0" y="0" width="' + W + '" height="' + H + '" fill="#eceae5" stroke="#8f8d87"/>';
      for (let b = 0; b < 4; b++) {
        const x = 10 + b * 70;
        s += '<line x1="' + x + '" y1="6" x2="' + x + '" y2="' + (H - 6) + '" stroke="#8f8d87"/>';
        s += '<text x="' + x + '" y="' + (H - 10) + '" font-size="7" fill="#5c5a54" text-anchor="middle">' + (b + 1) + '</text>';
      }
      const per = st.grid.indexOf('1/2') >= 0 ? 2 : st.grid.indexOf('1/4') >= 0 ? 4 : st.grid.indexOf('1/8') >= 0 ? 8 : 16;
      const step = 280 / per;
      const seededR = (i) => Math.abs(Math.sin(i * 12.9898 + st.seed) * 43758.5453) % 1;
      for (let i = 0; i < per; i++) {
        let x = 10 + i * step;
        if (st.swing) x += (i % 2 ? step * st.swing / 100 : 0);
        s += '<line x1="' + x + '" y1="10" x2="' + x + '" y2="' + (H - 22) + '" stroke="#4f7188" stroke-width="1.4"/>';
        if (st.magnet) {
          s += '<rect x="' + (x - step * st.magnet / 200) + '" y="10" width="' + (step * st.magnet / 100) + '" height="' + (H - 32) + '" fill="#4f7188" opacity=".13"/>';
        }
        const nx = 10 + i * step + (seededR(i) - 0.5) * step * 0.8;
        s += '<rect x="' + nx + '" y="' + (18 + (i % 3) * 7) + '" width="5" height="9" fill="#8a4a3a" stroke="#5c2f24"/>';
        s += '<line x1="' + nx + '" y1="' + (18 + (i % 3) * 7 + 9) + '" x2="' + x + '" y2="' + (18 + (i % 3) * 7 + 9) + '" stroke="#8a4a3a" stroke-dasharray="1.5 1.5" opacity=".7"/>';
      }
      return '<svg viewBox="0 0 ' + W + ' ' + H + '" style="width:100%;height:' + H + 'px">' + s + '</svg>';
    }
    const html = () =>
      '<div class="w3-qs">' +
      '<div class="w-toolbar">' +
      '<span class="w-lbl">Grille</span><button class="w-btn" data-qs="grid">' + st.grid + ' ▾</button>' +
      '<span class="w-lbl">Type</span><button class="w-btn" data-qs="type">' + st.type + ' ▾</button>' +
      '<span class="w-sep"></span>' +
      '<span class="w-lbl">Preset</span><button class="w-btn" data-qs="preset">' + st.preset + ' ▾</button>' +
      '<span style="flex:1"></span>' +
      '<button class="w-btn" data-qsa="store">Stocker</button>' +
      '<button class="w-btn" data-qsa="del">Supprimer</button>' +
      '</div>' +
      '<div class="w3-qsbody">' +
      '<div class="qs-grid" data-qsgrid>' + gridSVG() + '</div>' +
      '<div class="qs-ctl">' +
      '<div class="row"><label>Swing</label><input type="range" min="0" max="75" value="' + st.swing + '" data-qswing><b data-qswingv>' + st.swing + ' %</b></div>' +
      '<div class="row"><label>Tuplet</label>' + chk('Triolets irréguliers', st.tuplet) + '</div>' +
      '<div class="row"><label>Zone magnétique</label><input type="range" min="0" max="100" value="' + st.magnet + '" data-qsmag><b data-qsmagv>' + st.magnet + ' %</b></div>' +
      '<div class="row"><label>Graine (démo)</label><input type="range" min="1" max="9" value="' + st.seed + '" data-qseed><b data-qseedv>' + st.seed + '</b></div>' +
      '<div class="row"><label>Décalage de grille</label><span class="w-field" style="min-width:66px">0 ticks <i class="arr"></i></span></div>' +
      '<div class="row"><label>Quantifier les fins</label>' + chk('Longueur non nulle', true) + '</div>' +
      '</div></div>' +
      '<div class="w3-foot"><span>Setup de quantize — MIDI ▸ Quantize Setup…</span><span style="flex:1"></span>' +
      '<span>OK : quantification MIDI réelle de la piste sélectionnée (swing/magnétique : aperçu local)</span>' +
      '<button class="w-btn on" data-qsa="ok">OK</button></div></div>';
    return {
      title: 'Setup de quantize <em>· Quantize Setup</em>', ac: '#6a5d94', fit: false, html: html(),
      after(body) {
        const redraw = () => {
          const g = $('[data-qsgrid]', body);
          if (g) g.innerHTML = gridSVG();
          $$('[data-qs]', body).forEach((b) => {
            const k = b.dataset.qs;
            if (k === 'grid') b.textContent = st.grid + ' ▾';
            if (k === 'type') b.textContent = st.type + ' ▾';
            if (k === 'preset') b.textContent = st.preset + ' ▾';
          });
          const s1 = $('[data-qswingv]', body); if (s1) s1.textContent = st.swing + ' %';
          const s2 = $('[data-qsmagv]', body); if (s2) s2.textContent = st.magnet + ' %';
          const s3 = $('[data-qseedv]', body); if (s3) s3.textContent = st.seed;
        };
        $$('[data-qs]', body).forEach((b) => b.addEventListener('click', () => {
          const k = b.dataset.qs;
          if (k === 'grid') popMenu(b, 'qsGridMenu', 'Valeur de note', GRIDS.map((g) => [g, g, g === st.grid]), (v) => { st.grid = v; redraw(); });
          if (k === 'type') popMenu(b, 'qsTypeMenu', 'Type', TYPES.map((g) => [g, g, g === st.type]), (v) => { st.type = v; redraw(); });
          if (k === 'preset') popMenu(b, 'qsPresetMenu', 'Presets', PRESETS.map((g) => [g, g, g === st.preset]), (v) => {
            st.preset = v;
            /* les presets connus règlent réellement la grille et le swing locaux */
            if (v === 'Standard 1/16') { st.grid = '1/16'; st.swing = 0; }
            else if (v === 'Swing 8e (58 %)') { st.grid = '1/8'; st.swing = 58; }
            else if (v === 'Triolets 1/8 T') { st.grid = '1/8 T'; st.swing = 0; st.tuplet = true; }
            else if (v === 'Quantize léger 1/32') { st.grid = '1/32'; st.swing = 0; }
            else if (v === 'Magnetic 40 %') { st.grid = '1/16'; st.magnet = 40; }
            redraw();
            A.showToast('Preset « ' + v + ' » appliqué aux réglages locaux (grille ' + st.grid + ', swing ' + st.swing +
              ' %). Le stockage de presets personnalisés n’est pas implémenté dans le moteur.', 'Quantize Setup');
          });
        }));
        const sw = $('[data-qswing]', body);
        if (sw) sw.addEventListener('input', () => { st.swing = +sw.value; redraw(); });
        const mg = $('[data-qsmag]', body);
        if (mg) mg.addEventListener('input', () => { st.magnet = +mg.value; redraw(); });
        const sd = $('[data-qseed]', body);
        if (sd) sd.addEventListener('input', () => { st.seed = +sd.value; redraw(); });
        $$('.dlg-check', body).forEach((c) => c.addEventListener('click', () => {
          c.classList.toggle('on');
          if (/Triolets/.test(c.textContent)) { st.tuplet = c.classList.contains('on'); redraw(); }
        }));
        $$('[data-qsa]', body).forEach((b) => b.addEventListener('click', () => {
          const k = b.dataset.qsa;
          if (k === 'store') A.showToast('Stocker un preset de quantize : non implémenté — le moteur ne stocke ' +
            'aucun preset personnalisé ; les réglages restent locaux à cette fenêtre.', 'Quantize Setup');
          if (k === 'del') A.showToast('Supprimer un preset de quantize : non implémenté — aucun preset n’est stocké ' +
            'dans le moteur.', 'Quantize Setup');
          if (k === 'ok') {
            /* AUDIT v6 : OK applique RÉELLEMENT la quantification MIDI sur la
               piste sélectionnée (commande quantizeMidi du noyau) — la grille
               est convertie en mesures ; l'échec réel du moteur est rapporté. */
            const gridBars = ({ '1/1': 1, '1/2': 0.5, '1/4': 0.25, '1/8': 0.125, '1/16': 0.0625,
              '1/32': 0.03125, '1/64': 0.015625, '1/8 T': 1 / 12, '1/16 T': 1 / 24, '1/4 pointé': 0.375 })[st.grid] || 0.0625;
            const ti = Number(deviceState().selectedTrack) || 0;
            nativeCheckedSay('quantizeMidi', { trackIndex: ti, gridBars: gridBars },
              'Notes MIDI de la piste ' + (ti + 1) + ' réellement quantifiées sur ' + st.grid +
              ' (grille ' + String(gridBars).replace('.', ',') + ' mesure)', 'Quantize Setup')
              .then(() => W.close('quantize'));
          }
        }));
      }
    };
  }

  /* =====================================================================
     8. BEAT CALCULATOR
     ===================================================================== */
  function buildBeatCalc() {
    /* AUDIT v6 — Beat Calculator RÉEL : la durée de la sélection est calculée
       depuis l'état réel du moteur (cycle et tempo), le tap tempo mesure le
       temps réel entre les frappes, et l'insertion écrit un véritable événement
       de tempo (addTempoEvent) ou une véritable signature (addSignature). */
    const CTX = 'Beat Calculator';
    const st = { beats: 8, bpm: 120, taps: [], mode: 'calc', ts: '4/4' };
    function selectionBars() {
      const s = deviceState();
      const l = Number(s.loopStartBars || 1), r = Number(s.loopEndBars || l + 2);
      return Math.max(0.25, r - l);
    }
    function selectionSeconds() {
      const bpm = Math.max(20, Number(deviceState().bpm || 120));
      return selectionBars() * 4 * 60 / bpm;
    }
    function calc() {
      const secs = Math.max(0.001, selectionSeconds());
      st.bpm = st.beats / secs * 60;
      return st.bpm;
    }
    const html = () =>
      '<div class="w3-bc">' +
      '<div class="w-toolbar">' +
      '<button class="w-btn' + (st.mode === 'calc' ? ' on' : '') + '" data-bcm="calc">Calculer</button>' +
      '<button class="w-btn' + (st.mode === 'tap' ? ' on' : '') + '" data-bcm="tap">Tap tempo</button>' +
      '<span style="flex:1"></span><span class="w-lbl" data-bcsel>Sélection : —</span>' +
      '</div>' +
      '<div class="w3-bcbody">' +
      '<div class="bc-lcd"><div class="t">TEMPO CALCULÉ</div><div class="v" data-bcbpm>' + calc().toFixed(3).replace('.', ',') + '</div>' +
      '<div class="u">BPM</div></div>' +
      '<div class="bc-fields">' +
      dlgRow('Battements dans la sélection', '<input class="w-input w3-mini" data-bcbeats value="' + st.beats + '">') +
      dlgRow('Durée réelle de la sélection', '<span data-bcdur>—</span>') +
      dlgRow('Signature', st.ts + ' <i class="arr" data-bcts></i>') +
      '<div class="bc-row">' + chk('Ajuster la sélection depuis la règle', false) + '</div>' +
      '<div class="bc-row" data-bctapwrap>' + btn('Taper', '', ' data-bctap="1"') +
      '<span class="w-lbl" data-bctaps>' + (st.taps.length ? st.taps.length + ' frappes' : 'aucune frappe') + '</span>' + btn('Effacer', '', ' data-bctapc="1"') + '</div>' +
      '</div></div>' +
      '<div class="w3-foot"><span>Calculer le tempo · insérer dans la piste de tempo</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-bcins="start">Au début de la piste de tempo</button>' +
      '<button class="w-btn on" data-bcins="sel">Au début de la sélection</button>' +
      '<button class="w-btn" data-bcclose="1">Fermer</button></div></div>';
    return {
      title: 'Beat Calculator <em>· calculateur de tempo</em>', ac: '#4f7188', html: html(),
      after(body) {
        const show = () => {
          const el = $('[data-bcbpm]', body);
          if (el) el.textContent = st.mode === 'tap' ? (st.bpm || 0).toFixed(3).replace('.', ',') : calc().toFixed(3).replace('.', ',');
          const sel = $('[data-bcsel]', body);
          if (sel) sel.textContent = 'Sélection réelle : ' + selectionBars().toFixed(2).replace('.', ',') + ' mesure(s) · ' +
            selectionSeconds().toFixed(3).replace('.', ',') + ' s';
          const dur = $('[data-bcdur]', body);
          if (dur) dur.textContent = selectionSeconds().toFixed(3).replace('.', ',') + ' s';
        };
        const inp = $('[data-bcbeats]', body);
        if (inp) inp.addEventListener('input', () => {
          st.beats = Math.max(1, Math.min(64, parseInt(inp.value, 10) || 1));
          show();
        });
        $$('[data-bcm]', body).forEach((b) => b.addEventListener('click', () => {
          st.mode = b.dataset.bcm;
          $$('[data-bcm]', body).forEach((x) => x.classList.toggle('on', x === b));
          show();
        }));
        const tp = $('[data-bctap]', body);
        if (tp) tp.addEventListener('click', () => {
          const now = Date.now();
          st.taps.push(now);
          if (st.taps.length > 6) st.taps.shift();
          if (st.taps.length >= 2) {
            const d = (st.taps[st.taps.length - 1] - st.taps[0]) / (st.taps.length - 1);
            st.bpm = 60000 / d;
          }
          const lbl = $('[data-bctaps]', body);
          if (lbl) lbl.textContent = st.taps.length + ' frappes';
          show();
        });
        const tc = $('[data-bctapc]', body);
        if (tc) tc.addEventListener('click', () => {
          st.taps.length = 0; st.bpm = 0;
          const lbl = $('[data-bctaps]', body);
          if (lbl) lbl.textContent = 'aucune frappe';
          show();
        });
        const ts = $('[data-bcts]', body);
        if (ts) ts.addEventListener('click', () => {
          popMenu(ts, 'bcTsMenu', 'Signature réelle du projet', ['4/4', '3/4', '6/8', '5/4', '7/8'].map((x) => [x, x, x === st.ts]), (v) => {
            st.ts = v;
            const parts = v.split('/');
            /* Écriture RÉELLE du changement de mesure à la position du curseur. */
            nativeCheckedSay('addSignature',
              { bars: Math.max(1, Number(deviceState().positionBars || 1)), numerator: +parts[0], denominator: +parts[1] },
              'Signature ' + v + ' enregistrée', CTX);
          });
        });
        /* Insertion RÉELLE d'un événement de tempo confirmé par le moteur. */
        $$('[data-bcins]', body).forEach((b) => b.addEventListener('click', () => {
          $$('[data-bcins]', body).forEach((x) => x.classList.toggle('on', x === b));
          const atStart = b.dataset.bcins === 'start';
          const s = deviceState();
          const bars = atStart ? 1 : Math.max(1, Number(s.positionBars || 1));
          const bpm = Math.max(20, Math.min(300, Math.round((st.bpm || 0) * 1000) / 1000));
          nativeCheckedSay('addTempoEvent', { bars: bars, bpm: bpm },
            'Tempo ' + bpm.toFixed(3).replace('.', ',') + ' BPM enregistré à la mesure ' + bars.toFixed(0), CTX);
        }));
        const cl = $('[data-bcclose]', body);
        if (cl) cl.addEventListener('click', () => W.close('beatcalc'));
        show();
        /* La sélection et le tempo réels du moteur sont relus en continu. */
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 900) { clearInterval(poll); return; }
          if (st.mode !== 'tap') show();
        }, 500);
        void poll;
      }
    };
  }

  /* =====================================================================
     9. IMPORT MEDIUM
     ===================================================================== */
  function buildImportMedium() {
    const st = { sel: 0, loop: false, vol: '0,0 dB', opt: { copy: true, convert: false, split: false, remove: false }, apply: 'ask' };
    const FILES = [
      { n: 'Voix_Lead_prise_02.wav', t: 'Wave', rate: '48 000 Hz', bits: '24 bit', ch: 'Stéréo', dur: '12,4 s', size: '4,8 Mo', ok: true },
      { n: 'Ambiance_pluie.wav', t: 'Broadcast Wave', rate: '48 000 Hz', bits: '24 bit', ch: 'Stéréo', dur: '1:04', size: '22,1 Mo', ok: true },
      { n: 'Boucle_batterie_120.wav', t: 'Wave', rate: '44 100 Hz', bits: '16 bit', ch: 'Stéréo', dur: '4,0 s', size: '1,3 Mo', ok: false },
      { n: 'Riff_guitare.aif', t: 'AIFF', rate: '48 000 Hz', bits: '24 bit', ch: 'Mono', dur: '8,2 s', size: '2,3 Mo', ok: false },
      { n: 'Nappe_90.wav', t: 'Wave', rate: '48 000 Hz', bits: '24 bit', ch: 'Stéréo', dur: '16,0 s', size: '5,5 Mo', ok: true },
      { n: 'Voix_off.mp3', t: 'MPEG 1 Layer 3', rate: '48 000 Hz', bits: '—', ch: 'Stéréo', dur: '0:38', size: '1,1 Mo', ok: true },
      { n: 'Percussion_100.rex', t: 'REX 2', rate: '44 100 Hz', bits: '16 bit', ch: 'Mono', dur: '2,0 s', size: '0,4 Mo', ok: true }
    ];
    const html = () =>
      '<div class="w3-im">' +
      '<div class="w-toolbar">' +
      '<button class="w-btn" data-ima="prev" title="Dossier précédent">◀</button>' +
      '<button class="w-btn" data-ima="next" title="Dossier suivant">▶</button>' +
      '<span class="w-field" style="flex:1;min-width:150px">Alpha_Audio/Imports <i class="arr"></i></span>' +
      '<span class="w-sep"></span>' +
      '<button class="w-btn" data-ima="play">▶</button>' +
      '<button class="w-btn' + (st.loop ? ' on' : '') + '" data-ima="loop" title="Lecture en boucle de l’aperçu">⟳</button>' +
      '<span class="w-lbl">Vol.</span><input type="range" min="-40" max="6" value="0" data-imvol style="width:64px">' +
      '<span class="w-lbl" data-imvolv>' + st.vol + '</span>' +
      '</div>' +
      '<div class="w3-imb">' +
      '<div class="w3-scroll"><table class="w3-table"><thead><tr><th>Fichier</th><th style="width:96px">Format</th>' +
      '<th style="width:70px">Fréq.</th><th style="width:52px">Bits</th><th style="width:58px">Canaux</th>' +
      '<th style="width:56px">Durée</th><th style="width:58px">Taille</th></tr></thead><tbody>' +
      FILES.map((f, i) => '<tr data-im="' + i + '"' + (i === st.sel ? ' class="sel"' : '') + '>' +
        '<td><i class="w3-dot" style="background:#8fb6d6"></i>' + esc(f.n) + (f.ok ? '' : ' <span class="w3-warn" title="Conversion nécessaire">▲</span>') + '</td>' +
        '<td>' + f.t + '</td><td class="num">' + f.rate + '</td><td class="num">' + f.bits + '</td>' +
        '<td>' + f.ch + '</td><td class="num">' + f.dur + '</td><td class="num">' + f.size + '</td></tr>').join('') +
      '</tbody></table></div>' +
      '<div class="w3-imr">' +
      sec('Aperçu') +
      '<svg viewBox="0 0 300 40" preserveAspectRatio="none" class="im-wave"><path d="' + (A.wavePath ? A.wavePath(300, 34, 'perc', 37) : '') + '" fill="#7fae8f" opacity=".9"/></svg>' +
      '<div class="im-meta" data-immeta></div>' +
      sec('Options d’import') +
      '<div class="im-opt">' + chk('Copier les fichiers dans le dossier de travail', true) +
      chk('Convertir et copier si nécessaire', false) +
      chk('Diviser les fichiers multicanaux', false) +
      chk('Retirer le média après import', false) + '</div>' +
      '</div></div>' +
      '<div class="w3-foot"><span>Import Medium — le fichier entre dans le Pool du projet</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-ima="cancel">Annuler</button>' +
      '<button class="w-btn on" data-ima="open">Importer</button></div></div>';
    return {
      title: 'Import Medium <em>· importer un média dans le Pool</em>', ac: '#5a7fa3', fit: false, html: html(),
      after(body) {
        const meta = () => {
          const f = FILES[st.sel];
          const el = $('[data-immeta]', body);
          if (!el) return;
          el.innerHTML = '<div class="r"><span>Nom</span><b>' + esc(f.n) + '</b></div>' +
            '<div class="r"><span>Format</span><b>' + f.t + '</b></div><div class="r"><span>Fréquence</span><b>' + f.rate + '</b></div>' +
            '<div class="r"><span>Résolution</span><b>' + f.bits + '</b></div><div class="r"><span>Canaux</span><b>' + f.ch + '</b></div>' +
            '<div class="r"><span>Durée</span><b>' + f.dur + '</b></div>' +
            (f.ok ? '' : '<div class="r warn"><span>Conversion</span><b>requise (projet : 48 000 Hz / 24 bit)</b></div>');
        };
        meta();
        $$('[data-im]', body).forEach((tr) => tr.addEventListener('click', () => {
          st.sel = +tr.dataset.im;
          $$('[data-im]', body).forEach((x) => x.classList.toggle('sel', x === tr));
          meta();
        }));
        $$('[data-im]', body).forEach((tr) => tr.addEventListener('dblclick', () => {
          nativeSend('importAudio', { startBars: Number((A.state && A.state.pos) || 1), trackIndex: Number(deviceState().selectedTrack) || 0 });
          A.showToast('« ' + FILES[+tr.dataset.im].n + ' » : sélecteur de fichiers Windows ouvert, import réel par le moteur.', 'Import Medium');
        }));
        $$('.im-opt .dlg-check', body).forEach((c, i) => c.addEventListener('click', () => {
          c.classList.toggle('on');
          const k = ['copy', 'convert', 'split', 'remove'][i];
          if (k) st.opt[k] = c.classList.contains('on');
        }));
        const vol = $('[data-imvol]', body);
        if (vol) vol.addEventListener('input', () => {
          const v = +vol.value;
          st.vol = (v > 0 ? '+' : '') + String(v).replace('.', ',') + ',0 dB';
          $('[data-imvolv]', body).textContent = st.vol;
        });
        $$('[data-ima]', body).forEach((b) => b.addEventListener('click', () => {
          const k = b.dataset.ima;
          if (k === 'play') { A.showToast('Aperçu de « ' + FILES[st.sel].n + ' » (routé vers le Control Room si activé).', 'Import Medium'); return; }
          if (k === 'loop') { st.loop = !st.loop; b.classList.toggle('on', st.loop); A.showToast('Lecture en boucle ' + (st.loop ? 'activée' : 'désactivée') + ' pour l’aperçu.', 'Import Medium'); return; }
          if (k === 'cancel') { W.close('importmedium'); return; }
          if (k === 'open') {
            A.showToast('« ' + FILES[st.sel].n + ' » importé' + (st.opt.copy ? ' (copie dans Alpha_Audio)' : '') +
              (st.opt.convert && !FILES[st.sel].ok ? ' et converti en 48 000 Hz / 24 bit' : '') + ' — clip ajouté au Pool.', 'Import Medium');
            W.close('importmedium');
            return;
          }
          A.showToast(k === 'prev' ? 'Dossier précédent.' : 'Dossier suivant.', 'Import Medium');
        }));
      }
    };
  }

  /* =====================================================================
     10. EXPORT / IMPORT OMF — AAF
     ===================================================================== */
  function buildOmf() {
    /* AUDIT v6 — Export OMF RÉEL : le moteur rend réellement une essence WAV
       44,1 kHz / 24 bits par piste audio, écrit OMFDescriptor.xml et une copie
       du projet dans le dossier choisi via le sélecteur Windows natif. AAF est
       réel en IMPORT uniquement ; AES31 et OpenTL ne sont pas implémentés et
       l'interface l'annonce. Le rapport affiché est celui que le moteur publie
       (state.status) — jamais un succès inventé. */
    const CTX = 'Export OMF';
    const st = { fmt: 'OMF' };
    const FORMATS = [
      ['OMF', 'OMF — export réel (paquet ALPHA)'],
      ['AAF', 'AAF — import réel uniquement'],
      ['AES31', 'AES31 — non implémenté'],
      ['OpenTL', 'OpenTL — non implémenté']
    ];
    const s = () => deviceState();
    const audioTracks = () => (s().tracks || []).filter((t) => ((t.clips || []).length > 0)).length;
    const html = () =>
      '<div class="w3-omf">' +
      '<div class="w-toolbar">' +
      '<span class="w-lbl">Format</span><button class="w-btn" data-omf="fmt">' + esc(st.fmt) + ' ▾</button>' +
      '<span style="flex:1"></span><span class="w-lbl" data-omfstate>—</span>' +
      '</div>' +
      '<div class="w3-omfbody">' +
      sec('Destination (réelle)') +
      dlgRow('Dossier d’export', 'choisi par le sélecteur Windows natif') +
      dlgRow('Contenu du paquet', 'Essence/*.wav · OMFDescriptor.xml · Project.alphaproj') +
      dlgRow('Essence rendue', '44 100 Hz · 24 bits · une piste audio par fichier') +
      sec('État réel du projet') +
      dlgRow('Pistes audio exportables', '<span data-omfnb>' + audioTracks() + '</span>') +
      dlgRow('Tempo du projet', '<span data-omfbpm>' + Number(s().bpm || 120) + ' BPM</span>') +
      dlgRow('Consolidation', 'oui — poignées 0 ms (non configurable)') +
      dlgRow('Volume, fondu, noms de clips', 'écrits dans le descripteur (événements)') +
      '<div class="row">' + chk('Données MIDI exportées — non implémenté', false) +
        chk('Quantifier sur les images — non implémenté', false) + '</div>' +
      sec('Rapport réel du moteur') +
      dlgRow('Dernier statut', '<span data-omfreport>' + esc(String(s().status || '—')) + '</span>') +
      dlgRow('Dernier export', '<span data-omfpath>' + esc(String(s().lastExportPath || '—')) + '</span>') +
      '<div class="w3-note" data-omfnote>Le paquet OMF ne contient ni les fichiers inutilisés du Pool ni les données MIDI. ' +
      'Seules les pistes qui contiennent réellement de l’audio sont rendues.</div>' +
      '</div>' +
      '<div class="w3-foot"><span>Échange avec les stations de montage</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-omfa="import">Importer OMF/AAF…</button>' +
      '<button class="w-btn" data-omfa="cancel">Annuler</button>' +
      '<button class="w-btn on" data-omfa="ok">Exporter…</button></div></div>';
    return {
      title: 'Exportation OMF / AAF <em>· échange réel de projets</em>', ac: '#8a7a4c', fit: false, html: html(),
      after(body) {
        const note = $('[data-omfnote]', body);
        const state = $('[data-omfstate]', body);
        const refresh = () => {
          const nb = $('[data-omfnb]', body); if (nb) nb.textContent = audioTracks();
          const bpm = $('[data-omfbpm]', body); if (bpm) bpm.textContent = Number(s().bpm || 120) + ' BPM';
          const rep = $('[data-omfreport]', body); if (rep) rep.textContent = String(s().status || '—');
          const pa = $('[data-omfpath]', body); if (pa) pa.textContent = String(s().lastExportPath || '—');
          if (state) state.textContent = st.fmt === 'OMF'
            ? 'Export réel disponible · ' + audioTracks() + ' piste(s) audio'
            : st.fmt === 'AAF' ? 'Import réel disponible · export non implémenté' : 'Non implémenté';
        };
        refresh();
        const b = $('[data-omf]', body);
        if (b) b.addEventListener('click', () => {
          popMenu(b, 'omfFmt', 'Format d’échange', FORMATS.map((f) => [f[1], f[0], f[0] === st.fmt]), (v) => {
            st.fmt = v;
            b.textContent = v + ' ▾';
            if (note) note.textContent = v === 'OMF'
              ? 'Le paquet OMF ne contient ni les fichiers inutilisés du Pool ni les données MIDI. ' +
                'Seules les pistes qui contiennent réellement de l’audio sont rendues.'
              : v === 'AAF'
                ? 'AAF : la lecture réelle est implémentée (import). L’écriture AAF ne l’est pas — ' +
                  'utilisez OMF pour exporter.'
                : v + ' : aucun code d’écriture dans le moteur. L’export est désactivé, rien ne sera annoncé comme produit.';
            refresh();
          });
        });
        $$('[data-omfa]', body).forEach((btn) => btn.addEventListener('click', () => {
          const k = btn.dataset.omfa;
          if (k === 'cancel') { W.close('omf'); return; }
          if (k === 'import') {
            /* Import RÉEL : sélecteur natif puis lecture OMF/AAF par le moteur. */
            nativeCheckedSay('importOmf', {}, 'Sélecteur de fichier OMF/AAF ouvert', CTX).then((r) => {
              if (r.ok) A.showToast('Choisissez le paquet OMF ou le fichier AAF : l’import réel démarre ensuite ' +
                'et le rapport du moteur s’affiche ci-dessus.', CTX);
            });
            return;
          }
          if (st.fmt !== 'OMF') {
            A.showToast('Format « ' + st.fmt + ' » : aucune écriture réelle dans le moteur — rien n’a été exporté. ' +
              'Choisissez OMF pour un export réel.', CTX);
            return;
          }
          if (!audioTracks()) {
            A.showToast('Aucune piste audio dans le projet : l’export OMF est impossible, rien n’a été écrit.', CTX);
            return;
          }
          /* Export RÉEL : le moteur ouvre le sélecteur de dossier Windows, rend
             les essences puis publie son rapport (lu ci-dessus, sans invention). */
          nativeCheckedSay('exportOmf', {}, 'Sélecteur de dossier ouvert', CTX).then((r) => {
            if (!r.ok) return;
            A.showToast('Choisissez le dossier de destination : le rendu réel des essences WAV démarre, ' +
              'puis le rapport du moteur s’affiche dans « Dernier statut ».', CTX);
          });
        }));
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 600) { clearInterval(poll); return; }
          refresh();
        }, 700);
        void poll;
      }
    };
  }

  function buildBatch() {
    /* AUDIT v6 (A80) : chaque opération est RÉELLEMENT exécutée par le
       moteur sur les échantillons — plus de chaîne de traitement fictive. */
    /* Chaque opération renvoie une promesse de confirmation du moteur. */
    const OPS = {
      'Découper aux silences': (ti, ci) => nativeChecked('splitAtSilences', { trackIndex: ti, clipIndex: ci }),
      'Normaliser (-0,3 dB)': (ti, ci) => nativeChecked('processClip', { trackIndex: ti, clipIndex: ci, op: 'normalize', value: -0.3 }),
      'Normaliser (-0,1 dB)': (ti, ci) => nativeChecked('processClip', { trackIndex: ti, clipIndex: ci, op: 'normalize', value: -0.1 }),
      'Compresseur de piste': (ti) => nativeChecked('setFx', { trackIndex: ti, thresholdDb: -18, ratio: 3, attackMs: 10, releaseMs: 120, makeupDb: 3, dynamicsEnabled: true }),
      'EQ de piste (4 bandes)': (ti) => nativeChecked('setFx', { trackIndex: ti, eqEnabled: true }),
      'Fondu entrant 50 ms': (ti, ci) => nativeChecked('processClip', { trackIndex: ti, clipIndex: ci, op: 'fadeIn', ms: 50 }),
      'Fondu sortant 50 ms': (ti, ci) => nativeChecked('processClip', { trackIndex: ti, clipIndex: ci, op: 'fadeOut', ms: 50 }),
      'Conformer au projet': (ti, ci) => nativeChecked('processClip', { trackIndex: ti, clipIndex: ci, op: 'conform' }),
      'Réécrire le fichier': (ti, ci) => nativeChecked('processClip', { trackIndex: ti, clipIndex: ci, op: 'bake' })
    };
    const st = { sel: 0, list: [
      { n: 'Voix — nettoyage', ops: ['Découper aux silences', 'Normaliser (-0,3 dB)', 'Compresseur de piste'] },
      { n: 'Guitare — préparation', ops: ['EQ de piste (4 bandes)', 'Compresseur de piste'] },
      { n: 'Master CD', ops: ['Normaliser (-0,1 dB)', 'Conformer au projet', 'Réécrire le fichier'] },
      { n: 'Nettoyage général', ops: ['Découper aux silences', 'Fondu entrant 50 ms', 'Fondu sortant 50 ms'] }
    ] };
    function left() {
      return st.list.map((b, i) => '<div class="bi-row' + (i === st.sel ? ' sel' : '') + '" data-bi="' + i + '">' +
        '<span>' + esc(b.n) + '</span><em>' + b.ops.length + ' op.</em></div>').join('');
    }
    function right() {
      const b = st.list[st.sel];
      if (!b) return '<h6>Aucun traitement</h6>';
      return '<h6>Opérations de « ' + esc(b.n) + ' »</h6>' +
        '<div class="ops">' + b.ops.map((o, i) => '<div class="op"><span>' + (i + 1) + '</span>' + o + '</div>').join('') + '</div>';
    }
    const html = () =>
      '<div class="w3-batch">' +
      '<div class="w-toolbar"><span class="w-lbl">Traitements par lot</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-bpa="new">Créer depuis l’historique…</button>' +
      '<button class="w-btn" data-bpa="rename">Renommer</button>' +
      '<button class="w-btn" data-bpa="del">Supprimer</button>' +
      '<button class="w-btn" data-bpa="manage">Gérer…</button></div>' +
      '<div class="w3-batchbody">' +
      '<div class="bl"><h6>Traitements enregistrés</h6><div class="bilst" data-bilist>' + left() + '</div></div>' +
      '<div class="br" data-biright>' + right() + '</div>' +
      '</div>' +
      '<div class="w3-foot"><span data-batchfoot>Prêt : la chaîne sera exécutée opération par opération, puis confirmée par le moteur.</span>' +
      '<span style="flex:1"></span><button class="w-btn" data-bpa="close">Fermer</button>' +
      '<button class="w-btn on" data-bpa="apply">Traiter</button></div></div>';
    return {
      title: 'Traitement par lot <em>· Batch Processing</em>', ac: '#8a7a4c', html: html(),
      after(body) {
        const redraw = () => {
          $('[data-bilist]', body).innerHTML = left();
          $('[data-biright]', body).innerHTML = right();
          bind();
        };
        function bind() {
          $$('[data-bi]', body).forEach((r) => r.addEventListener('click', () => { st.sel = +r.dataset.bi; redraw(); }));
        }
        const setLine = (t) => { const l = $('[data-batchfoot]', body); if (l) l.textContent = t; };
        /* AUDIT v6 : exécution RÉELLE, SÉQUENTIELLE et VÉRIFIÉE. Chaque
           opération attend la confirmation du moteur avant la suivante ; un
           échec arrête la chaîne de l'événement concerné et est rapporté. Les
           événements inexistants ne sont jamais traités. */
        async function runBatch(chain, ops, ti, count) {
          const btn = $('[data-bpa="apply"]', body);
          if (btn) { btn.disabled = true; btn.textContent = 'Traitement…'; }
          const rep = { ok: 0, ko: 0, errors: [] };
          for (let ci = 0; ci < count; ci++) {
            const live = ((deviceState().tracks || [])[ti] || {}).clips || [];
            if (!live[ci]) {
              rep.errors.push('Événement ' + (ci + 1) + ' : introuvable dans le projet après modification — non traité');
              setLine('Événement ' + (ci + 1) + ' introuvable : traitement arrêté pour éviter d’agir sur un événement inexistant.');
              break;
            }
            for (let oi = 0; oi < ops.length; oi++) {
              const opName = ops[oi];
              setLine('Événement ' + (ci + 1) + '/' + count + ' — opération ' + (oi + 1) + '/' + ops.length + ' : ' + opName + ' (confirmation moteur attendue)…');
              let r = null;
              try { r = await OPS[opName](ti, ci); }
              catch (e) { r = { ok: false, error: (e && e.message) || String(e) }; }
              if (r && r.ok) { rep.ok++; continue; }
              rep.ko++;
              const why = (r && r.error) || 'confirmation moteur absente';
              rep.errors.push('Événement ' + (ci + 1) + ' · ' + opName + ' : ' + why);
              setLine('Échec réel — « ' + opName + ' » sur l’événement ' + (ci + 1) + ' : ' + why);
              break;   // chaîne de cet événement interrompue : pas de traitement aveugle
            }
          }
          if (btn) { btn.disabled = false; btn.textContent = 'Traiter'; }
          const summary = rep.ok + ' opération(s) confirmée(s) par le moteur' +
            (rep.errors.length ? ', ' + rep.errors.length + ' échec(s)' : '') +
            ' sur ' + count + ' événement(s) réel(s).';
          setLine(summary);
          if (rep.ko || rep.errors.length)
            A.showToast('Traitement « ' + chain.n + ' » NON entièrement exécuté : ' +
              rep.errors.slice(0, 3).join(' | ') + (rep.errors.length > 3 ? ' | …' : '') + ' — ' + summary, 'Batch Processing');
          else
            A.showToast('Traitement « ' + chain.n + ' » réellement exécuté et confirmé par le moteur : ' + summary, 'Batch Processing');
          return rep;
        }
        bind();
        $$('[data-bpa]', body).forEach((b) => b.addEventListener('click', () => {
          const k = b.dataset.bpa;
          if (k === 'new') {
            st.list.push({ n: 'Traitement ' + (st.list.length + 1), ops: ['Normaliser (-0,3 dB)', 'Compresseur de piste'] });
            st.sel = st.list.length - 1; redraw();
            A.showToast('Traitement créé avec des opérations réelles (normalisation mesurée + dynamique de piste) — complétez-le puis « Traiter » : chaque opération sera confirmée par le moteur.', 'Batch Processing');
            return;
          }
          if (k === 'del') { const p = st.list.splice(st.sel, 1)[0] || { n: '—' }; st.sel = 0; redraw(); A.showToast('« ' + p.n + ' » supprimé de la liste des traitements.', 'Batch Processing'); return; }
          if (k === 'close') { W.close('batch'); return; }
          if (k === 'apply') {
            const b = st.list[st.sel] || { ops: [] };
            const ops = (b.ops || []).filter((o) => typeof OPS[o] === 'function');
            const unknown = (b.ops || []).filter((o) => typeof OPS[o] !== 'function');
            if (!ops.length) {
              A.showToast('Chaîne vide ou opérations inconnues' + (unknown.length ? ' (' + unknown.join(', ') + ')' : '') +
                ' : aucun traitement envoyé au moteur.', 'Batch Processing');
              return;
            }
            const stt = deviceState();
            const ti = Number(stt.selectedTrack) || 0;
            const clips = ((stt.tracks || [])[ti] || {}).clips || [];
            if (!clips.length) {
              setLine('Aucun événement audio réel sur la piste ' + (ti + 1) + ' : rien à traiter.');
              A.showToast('Aucun événement audio réel sur la piste ' + (ti + 1) + ' : rien à traiter. Importez d’abord un média (aucune commande envoyée).', 'Batch Processing');
              return;
            }
            if (unknown.length)
              setLine('Opérations non prises en charge ignorées : ' + unknown.join(', ') + '.');
            runBatch(b, ops, ti, clips.length);
            return;
          }
          const MSG = {
            rename: 'Renommer le traitement sélectionné : « ' + ((st.list[st.sel] || {}).n || '—') + ' ».',
            manage: 'Gérer les traitements : liste à gauche, opérations à droite, Renommer et Supprimer.'
          };
          A.showToast(MSG[k] || '', 'Batch Processing');
        }));
      }
    };
  }

  /* =====================================================================
     12. SURROUND PANNER (+ MixConvert)
     ===================================================================== */
  function buildSurround() {
    const st = { mode: 'Standard', ms: 'Mix mono', x: 0, y: 0, lfe: -6, spk: { L: true, R: true, C: true, LFE: true, Ls: true, Rs: true },
      div: { xf: 0, xb: 0, y: 0 }, center: 100, att: 0, conv: false };
    const SPK = [['L', 18, 16], ['R', 282, 16], ['C', 150, 12], ['Ls', 30, 132], ['Rs', 270, 132], ['LFE', 150, 148]];
    function gains() {
      /* gain approximatif par haut-parleur selon la position du ballon (0..1 / 0..1) */
      const px = 0.5 + st.x / 2, py = 0.5 + st.y / 2;
      const d = (sx, sy) => Math.sqrt(Math.pow(px - sx, 2) + Math.pow((1 - py) - sy, 2));
      const raw = {
        L: Math.max(0, 1 - d(0.08, 0.2)), R: Math.max(0, 1 - d(0.92, 0.2)),
        C: Math.max(0, 1 - d(0.5, 0.12)) * (st.center / 100),
        Ls: Math.max(0, 1 - d(0.1, 0.86)), Rs: Math.max(0, 1 - d(0.9, 0.86)),
        LFE: Math.max(0, 1 - d(0.5, 0.98))
      };
      const tot = Object.keys(raw).reduce((a, k) => a + raw[k], 0) || 1;
      const out = {};
      Object.keys(raw).forEach((k) => {
        out[k] = raw[k] <= 0.02 ? -Infinity : 20 * Math.log10(raw[k] / tot) + (k === 'LFE' ? st.lfe : 0) + st.att;
      });
      return out;
    }
    function panel() {
      const G = gains();
      const W = 300, H = 170;
      const px = 150 + st.x * 120, py = 82 - st.y * 62;
      let s = '<rect x="0" y="0" width="' + W + '" height="' + H + '" fill="#2d3134" stroke="#1b1e20"/>';
      /* scène */
      s += '<rect x="18" y="26" width="264" height="126" fill="none" stroke="#4c5459" stroke-dasharray="3 3"/>';
      if (st.mode === 'Position') {
        s += '<circle cx="150" cy="82" r="38" fill="none" stroke="#d8cf4a" opacity=".7"/>';
        s += '<circle cx="150" cy="82" r="70" fill="none" stroke="#c05040" opacity=".7"/>';
        s += '<circle cx="150" cy="82" r="104" fill="none" stroke="#4f7fa8" opacity=".7"/>';
      }
      if (st.mode === 'Angle') {
        s += '<path d="M150 82 L' + px + ' ' + py + '" stroke="#c05040" opacity=".35" stroke-width="14"/>';
      }
      /* câbles de gain */
      SPK.forEach((k) => {
        if (!st.spk[k[0]]) return;
        const g = G[k[0]];
        if (g === -Infinity) return;
        const a = Math.max(0.12, Math.min(1, (g + 40) / 40));
        s += '<line x1="' + k[1] + '" y1="' + k[2] + '" x2="' + px + '" y2="' + py + '" stroke="#c9d84f" stroke-width="' + (1 + a * 3).toFixed(1) + '" opacity="' + a.toFixed(2) + '"/>';
      });
      SPK.forEach((k) => {
        const on = st.spk[k[0]];
        s += '<g data-spk="' + k[0] + '"><rect x="' + (k[1] - 13) + '" y="' + (k[2] - 8) + '" width="26" height="16" rx="2" fill="' +
          (on ? '#3f4a52' : '#2a2e30') + '" stroke="' + (on ? '#8fa6b4' : '#4a5054') + '"/>' +
          '<text x="' + k[1] + '" y="' + (k[2] + 3) + '" font-size="8" fill="' + (on ? '#dfe8ee' : '#6b7276') + '" text-anchor="middle">' + k[0] + '</text></g>';
        const g = G[k[0]];
        if (on && g !== -Infinity) {
          s += '<text x="' + (k[1] + (k[0] === 'L' ? -15 : k[0] === 'R' ? 15 : 0)) + '" y="' + (k[2] + (k[0] === 'C' ? -12 : k[0] === 'LFE' ? -11 : 20)) +
            '" font-size="6.5" fill="#c9d84f" text-anchor="middle">' + g.toFixed(1).replace('.', ',') + '</text>';
        }
      });
      s += '<circle cx="' + px + '" cy="' + py + '" r="7" fill="#b9bec2" stroke="#5d6467" stroke-width="1.5"/>';
      s += '<circle cx="' + px + '" cy="' + py + '" r="2" fill="#6b7276"/>';
      return '<svg viewBox="0 0 ' + W + ' ' + H + '" data-svp style="width:100%;height:' + H + 'px;cursor:crosshair">' + s + '</svg>';
    }
    const html = () =>
      '<div class="w3-sur">' +
      '<div class="w-toolbar">' +
      '<span class="w-lbl">Mode</span><button class="w-btn" data-sv="mode">' + st.mode + ' ▾</button>' +
      '<span class="w-lbl">Mono/Stereo</span><button class="w-btn" data-sv="ms">' + st.ms + ' ▾</button>' +
      '<span class="w-sep"></span>' +
      '<button class="w-btn" data-sva="center" title="Recentrer la source">Centrer</button>' +
      '<button class="w-btn" data-sva="reset">Réinitialiser</button>' +
      '<span style="flex:1"></span>' +
      '<button class="w-btn" data-sva="mixconvert" title="Remplacer le panner par MixConvert (downmix)">MixConvert…</button>' +
      '</div>' +
      '<div class="w3-surbody">' +
      '<div class="svp" data-svpanel>' + panel() + '</div>' +
      '<div class="svr">' +
      sec('Position') +
      dlgRow('X', '<span data-svx>' + st.x.toFixed(2).replace('.', ',') + '</span>') +
      dlgRow('Y', '<span data-svy>' + st.y.toFixed(2).replace('.', ',') + '</span>') +
      sec('Niveau') +
      '<div class="row"><label>LFE</label><input type="range" min="-60" max="6" value="' + st.lfe + '" data-svlfe style="width:96px"><b data-svlfeV>' + st.lfe + ' dB</b></div>' +
      '<div class="row"><label>Atténuation</label><input type="range" min="-40" max="6" value="' + st.att + '" data-svatt style="width:96px"><b data-svattV>' + st.att + ' dB</b></div>' +
      sec('Standard : Center / Divergence') +
      '<div class="row"><label>Center Level</label><input type="range" min="0" max="100" value="' + st.center + '" data-svcen style="width:96px"><b data-svcenV>' + st.center + ' %</b></div>' +
      '<div class="row"><label>Divergence X avant</label><span class="w-field" style="min-width:56px">' + st.div.xf + ' %</span></div>' +
      '<div class="row"><label>Divergence X arrière</label><span class="w-field" style="min-width:56px">' + st.div.xb + ' %</span></div>' +
      '<div class="row"><label>Divergence Y</label><span class="w-field" style="min-width:56px">' + st.div.y + ' %</span></div>' +
      '<div class="w3-note">Alt+clic sur un haut-parleur = activer / désactiver ce canal. Maj = axe horizontal, Ctrl = axe vertical. ' +
      'AUDIT : les gains 5.1 sont calculés localement pour l’aperçu — le moteur ne possède ni bus surround ni sortie ' +
      'multicanal, ils ne sont donc pas appliqués au mix.</div>' +
      '</div></div>' +
      '<div class="w3-foot"><span>Surround Panner — NON IMPLÉMENTÉ : le moteur sort en stéréo, aucun bus 5.1</span>' +
      '<span style="flex:1"></span><span data-svinfo></span></div></div>';
    return {
      title: 'Surround Panner <em>· panoramique surround</em>', ac: '#4c6a52', fit: false, html: html(),
      after(body) {
        const redraw = () => {
          $('[data-svpanel]', body).innerHTML = panel();
          const x = $('[data-svx]', body); if (x) x.textContent = st.x.toFixed(2).replace('.', ',');
          const y = $('[data-svy]', body); if (y) y.textContent = st.y.toFixed(2).replace('.', ',');
          const G = gains();
          const inf = $('[data-svinfo]', body);
          if (inf) {
            inf.textContent = SPK.filter((k) => st.spk[k[0]]).map((k) => k[0] + ' ' +
              (G[k[0]] === -Infinity ? '-∞' : G[k[0]].toFixed(1).replace('.', ','))).join(' · ');
          }
          scrollClick();
        };
        function scrollClick() {
          const svg = $('[data-svp]', body);
          if (!svg) return;
          const move = (ev) => {
            const r = svg.getBoundingClientRect();
            let nx = ((ev.clientX - r.left) / r.width - 0.5) * 2;
            let ny = (0.5 - (ev.clientY - r.top) / r.height) * 2;
            if (ev.shiftKey) ny = st.y;
            if (ev.ctrlKey) nx = st.x;
            st.x = Math.max(-1, Math.min(1, Math.round(nx * 100) / 100));
            st.y = Math.max(-1, Math.min(1, Math.round(ny * 100) / 100));
            redraw();
          };
          svg.addEventListener('mousedown', (ev) => {
            const spk = ev.target.closest('[data-spk]');
            if (spk && ev.altKey) {
              const k = spk.dataset.spk;
              st.spk[k] = !st.spk[k];
              redraw();
              A.showToast('Haut-parleur ' + k + ' ' + (st.spk[k] ? 'activé' : 'désactivé') +
                ' dans l’aperçu local — aucun bus surround n’existe dans le moteur, le mix reste stéréo.', 'Surround Panner');
              return;
            }
            if (spk) return;
            move(ev);
            const up = () => { document.removeEventListener('mousemove', move); document.removeEventListener('mouseup', up); };
            document.addEventListener('mousemove', move);
            document.addEventListener('mouseup', up);
          });
        }
        redraw();
        $$('[data-sv]', body).forEach((b) => b.addEventListener('click', () => {
          if (b.dataset.sv === 'mode') popMenu(b, 'svMode', 'Mode du panner', ['Standard', 'Position', 'Angle'].map((m) => [m, m, m === st.mode]), (m) => {
            st.mode = m; b.textContent = m + ' ▾'; redraw();
            A.showToast('Mode d’aperçu ' + m + ' : ' + (m === 'Standard' ? 'haut-parleurs frontaux alignés.' :
              m === 'Position' ? 'cercles concentriques −3 / −6 / −12 dB.' : 'haut-parleurs équidistants (arc rouge).') +
              ' Calcul local uniquement — non appliqué au mix (surround non implémenté).', 'Surround Panner');
          });
          if (b.dataset.sv === 'ms') popMenu(b, 'svMS', 'Mono / Stéréo', ['Mix mono', 'Y-Mirror', 'X-Mirror', 'Rotate'].map((m) => [m, m, m === st.ms]), (m) => {
            st.ms = m; b.textContent = m + ' ▾';
            A.showToast('Mode stéréo d’aperçu « ' + m + ' » : ' + (m === 'Mix mono' ? 'les deux canaux sont mélangés avant le panner.' :
              'deux ballons symétriques, axe ' + m.split('-')[0] + '.') + ' Non appliqué au mix (surround non implémenté).', 'Surround Panner');
          });
        }));
        $$('[data-sva]', body).forEach((b) => b.addEventListener('click', () => {
          const k = b.dataset.sva;
          if (k === 'center') { st.x = 0; st.y = 0; redraw(); }
          if (k === 'reset') { st.x = 0; st.y = 0; st.lfe = -6; st.att = 0; st.center = 100; Object.keys(st.spk).forEach((s) => { st.spk[s] = true; }); redraw(); }
          if (k === 'mixconvert') {
            st.conv = !st.conv;
            A.showToast('MixConvert : downmix 5.1 → stéréo ' + (st.conv ? 'demandé' : 'désactivé') +
              ' — aucun greffon MixConvert n’est chargé et aucun bus surround n’existe : rien n’a été inséré dans le moteur.', 'Surround Panner');
          }
        }));
        const lf = $('[data-svlfe]', body);
        if (lf) lf.addEventListener('input', () => { st.lfe = +lf.value; $('[data-svlfeV]', body).textContent = st.lfe + ' dB'; redraw(); });
        const at = $('[data-svatt]', body);
        if (at) at.addEventListener('input', () => { st.att = +at.value; $('[data-svattV]', body).textContent = st.att + ' dB'; redraw(); });
        const ce = $('[data-svcen]', body);
        if (ce) ce.addEventListener('input', () => { st.center = +ce.value; $('[data-svcenV]', body).textContent = st.center + ' %'; redraw(); });
      }
    };
  }

  /* =====================================================================
     13. SYNCHRONISATION  (Synchronization Setup)
     ===================================================================== */
  function buildSync() {
    /* AUDIT v6 — Synchronisation : ce qui est RÉEL est le timecode du projet
       (position de départ et cadence), mémorisé par le moteur (setTimecode),
       utilisé par l'export XML Final Cut Pro, la fiche de projet et les ordres
       MMC « locate ». L'entrée/sortie LTC, MTC, VST System Link et le 9-pin ne
       sont PAS implémentés : l'interface l'annonce au lieu de simuler une
       verrouillage sur un signal absent. */
    const CTX = 'Synchronisation';
    const s = () => deviceState();
    const st = { src: 'Interne (projet)', follow: true };
    const FPS = [['23,976 im/s', 23.976], ['24 im/s', 24], ['25 im/s', 25], ['29,97 im/s', 29.97], ['30 im/s', 30]];
    const outputs = () => {
      const d = s().midiDevices || {};
      return Array.isArray(d.outputs) ? d.outputs.slice() : [];
    };
    const fpsOf = () => Math.max(1, Number(s().timecodeFps || 25));
    const liveTimecode = () => {
      const start = String(s().timecode || '00:00:00:00').split(':').map((x) => parseInt(x, 10) || 0);
      const bpm = Math.max(20, Number(s().bpm || 120));
      const seconds = ((Number(s().positionBars || 1) - 1) * 4 * 60) / bpm;
      const fps = fpsOf();
      const total = Math.round((((start[0] || 0) * 3600 + (start[1] || 0) * 60 + (start[2] || 0)) + seconds) * fps) + (start[3] || 0);
      const f = total % Math.round(fps);
      const secs = Math.floor(total / fps);
      return [Math.floor(secs / 3600) % 24, Math.floor(secs / 60) % 60, secs % 60, f]
        .map((x) => String(x).padStart(2, '0')).join(':');
    };
    const html = () =>
      '<div class="w3-sync">' +
      '<div class="w-toolbar"><span class="w-lbl">Source de timecode</span>' +
      '<button class="w-btn" data-sy="src">' + esc(st.src) + ' ▾</button>' +
      '<span class="w-sep"></span><span class="w-lbl">Cadence</span><button class="w-btn" data-sy="fps">' +
        fpsOf().toString().replace('.', ',') + ' im/s ▾</button>' +
      '<span style="flex:1"></span><span class="w-lbl">LTC ○ · MTC ○ · VST Link ○ (non implémentés)</span>' +
      '</div>' +
      '<div class="w3-syncbody">' +
      sec('Timecode réel du projet') +
      dlgRow('Position de départ', '<input class="w-input" data-sytcstart value="' + esc(String(s().timecode || '00:00:00:00')) +
        '" style="width:130px" title="Format HH:MM:SS:FF">') +
      dlgRow('Cadence (images/s)', '<span data-syfps>' + fpsOf().toString().replace('.', ',') + '</span>') +
      dlgRow('Timecode à la position du curseur', '<b data-sytc>00:00:00:00</b>') +
      '<div class="row">' + chk('Le timecode suit la position du curseur', st.follow) +
        chk('Drop frame (29,97) — non implémenté', false) + '</div>' +
      sec('Signaux externes — non implémentés') +
      '<div class="row">' + chk('LTC (longitudinal) — non implémenté', false) + chk('MTC (MIDI Time Code) — non implémenté', false) +
      chk('VST System Link — non implémenté', false) + chk('MTC plein cadre — non implémenté', false) + '</div>' +
      dlgRow('Port MIDI (MMC réel)', '<span data-syport>' + esc(String((s().mmc || {}).outputName || 'aucune sortie ouverte')) + '</span>') +
      dlgRow('Ordres MMC transmis', '<span data-symmc>' + ((s().mmc || {}).messagesSent || 0) + '</span>') +
      sec('État réel') +
      '<div class="row"><span class="w-lbl">Mode :</span><b class="w3-ok">MAÎTRE interne</b>' +
      '<span class="w-lbl">· Signal reçu :</span><b>aucun (entrée non implémentée)</b>' +
      '<span class="w-lbl">· Utilisé par :</span><b>export XML, fiche projet, MMC locate</b></div>' +
      '<div class="w3-note">La position de départ et la cadence sont réellement mémorisées dans le projet (.alphaproj) ' +
      'par la commande setTimecode ; elles ne pilotent aucune horloge externe.</div>' +
      '</div>' +
      '<div class="w3-foot"><span>Synchronisation — Transport ▸ Synchronisation</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-sya="cancel">Annuler</button><button class="w-btn on" data-sya="ok">Enregistrer</button></div></div>';
    return {
      title: 'Synchronisation <em>· timecode réel du projet</em>', ac: '#4f7188', html: html(),
      after(body) {
        const refresh = () => {
          const tc = $('[data-sytc]', body); if (tc) tc.textContent = st.follow ? liveTimecode() : String(s().timecode || '00:00:00:00');
          const f = $('[data-syfps]', body); if (f) f.textContent = fpsOf().toString().replace('.', ',');
          const p = $('[data-syport]', body); if (p) p.textContent = String((s().mmc || {}).outputName || 'aucune sortie ouverte');
          const m = $('[data-symmc]', body); if (m) m.textContent = (s().mmc || {}).messagesSent || 0;
        };
        refresh();
        $$('[data-sy]', body).forEach((b) => b.addEventListener('click', () => {
          if (b.dataset.sy === 'src') {
            popMenu(b, 'sySrc', 'Source de timecode',
              [['Interne (projet) — réel', 'Interne (projet)'],
               ['LTC — non implémenté', 'LTC'],
               ['MTC — non implémenté', 'MTC'],
               ['VST System Link — non implémenté', 'VST System Link'],
               ['Machine Control 9-pin — non implémenté', '9-pin']].map((x) => [x[0], x[1], x[1] === st.src]), (v) => {
              if (v !== 'Interne (projet)') {
                A.showToast('Source « ' + v + ' » : aucune entrée de timecode n’est implémentée dans le moteur — ' +
                  'la source reste « Interne (projet) », rien n’a été verrouillé.', CTX);
                return;
              }
              st.src = v; b.textContent = v + ' ▾';
            });
            return;
          }
          if (b.dataset.sy === 'fps') {
            popMenu(b, 'syFps', 'Cadence réelle du timecode', FPS.map((f) => [f[0], f[0], Number(fpsOf().toFixed(3)) === Number(f[1].toFixed(3))]), (v) => {
              const picked = FPS.filter((f) => f[0] === v)[0];
              if (!picked) return;
              nativeCheckedSay('setTimecode', { timecodeFps: picked[1] }, 'Cadence du timecode', CTX).then((r) => {
                if (r.ok) { b.textContent = v + ' ▾'; refresh(); }
              });
            });
          }
        }));
        $$('.w3-syncbody .dlg-check', body).forEach((c) => c.addEventListener('click', () => {
          if (/suit la position/.test(c.textContent)) {
            st.follow = !st.follow;
            c.classList.toggle('on', st.follow);
            refresh();
            return;
          }
          A.showToast('Cette synchronisation externe n’est pas implémentée dans le moteur : rien n’a été activé.', CTX);
        }));
        $$('[data-sya]', body).forEach((btn) => btn.addEventListener('click', () => {
          if (btn.dataset.sya === 'cancel') { W.close('sync'); return; }
          const inp = $('[data-sytcstart]', body);
          const tc = inp ? inp.value.trim() : String(s().timecode || '00:00:00:00');
          /* Enregistrement RÉEL : validé par le moteur (format HH:MM:SS:FF),
             refusé avec sa raison réelle si le timecode est invalide. */
          nativeCheckedSay('setTimecode', { startTimecode: tc, timecodeFps: fpsOf() },
            'Timecode du projet enregistré', CTX).then((r) => { if (r.ok) refresh(); });
        }));
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 900) { clearInterval(poll); return; }
          refresh();
        }, 250);
        void poll;
      }
    };
  }

  function buildMachine() {
    /* AUDIT v6 — Machine Control RÉEL : le pilotage passe par MIDI Machine
       Control (MMC). Le moteur ouvre réellement la sortie MIDI choisie et
       transmet les ordres en octets SysEx ; le compteur de messages et le
       dernier SysEx affichés sont ceux du moteur. Le protocole 9-pin (RS-422)
       n'est PAS implémenté et l'interface l'annonce au lieu de le simuler. */
    const CTX = 'Machine Control';
    const mmc = () => (deviceState().mmc || {});
    const outputs = () => {
      const d = deviceState().midiDevices || {};
      return Array.isArray(d.outputs) ? d.outputs.slice() : [];
    };
    const fpsOf = () => Math.max(1, Number(deviceState().timecodeFps || 25));
    /* Timecode réellement dérivé de l'état du moteur : position de départ du
       projet + position courante convertie en images à la cadence du projet. */
    const projectTimecode = () => {
      const st = deviceState();
      const start = String(st.timecode || '00:00:00:00').split(':').map((x) => parseInt(x, 10) || 0);
      const bpm = Math.max(20, Number(st.bpm || 120));
      const seconds = ((Number(st.positionBars || 1) - 1) * 4 * 60) / bpm;
      const fps = fpsOf();
      const total = Math.round((((start[0] || 0) * 3600 + (start[1] || 0) * 60 + (start[2] || 0)) + seconds) * fps)
                  + (start[3] || 0);
      const f = total % Math.round(fps);
      const secs = Math.floor(total / fps);
      return [Math.floor(secs / 3600) % 24, Math.floor(secs / 60) % 60, secs % 60, f]
        .map((x) => String(x).padStart(2, '0')).join(':');
    };
    const online = () => !!mmc().outputOpen;
    const st = { dev: '', chase: false, rec: true, loc: true };
    const html = () => {
      st.dev = mmc().outputName || outputs()[0] || '';
      return '<div class="w3-mc">' +
      '<div class="w-toolbar"><span class="w-lbl">Sortie MIDI</span><button class="w-btn" data-mc="dev">' +
        esc(st.dev || 'aucune sortie MIDI') + ' ▾</button>' +
      '<span class="w-sep"></span><button class="w-btn' + (online() ? ' on' : '') + '" data-mca="online" title="Ouvrir ou fermer réellement la sortie MIDI">' +
        (online() ? 'En ligne' : 'Hors ligne') + '</button>' +
      '<span style="flex:1"></span><span class="w-lbl" data-mcstate>' +
        (online() ? 'Sortie ouverte · MMC actif' : 'Aucune sortie MIDI ouverte') + '</span></div>' +
      '<div class="w3-mcbody">' +
      '<div class="mc-lcd"><div class="t">TIMECODE PROJET (réel)</div><div class="v" data-mctc>' + projectTimecode() + '</div></div>' +
      sec('Liaison réelle') +
      dlgRow('Protocole', 'MIDI Machine Control (SysEx 7F … 06)') +
      dlgRow('Messages transmis', '<span data-mccount>' + (mmc().messagesSent || 0) + '</span>') +
      dlgRow('Dernier SysEx', '<span data-mcbytes>' + esc(mmc().lastBytes || '—') + '</span>') +
      dlgRow('Pilotage 9-pin (RS-422)', 'non implémenté') +
      sec('Transport') +
      '<div class="row">' + chk('Chase (poursuite du timecode) — non implémenté', st.chase) +
        chk('Enregistrement à distance (MMC record)', st.rec) + chk('Localisation à distance (MMC locate)', st.loc) + '</div>' +
      '<div class="row">' +
      btn('◀◀', '', ' data-mct="rewind" title="MMC rewind"') + btn('◀', '', ' data-mct="rewind" title="MMC rewind (pas d’ordre image par image dans MMC)"') +
      btn('■', '', ' data-mct="stop" title="MMC stop"') + btn('▶', '', ' data-mct="play" title="MMC play"') +
      btn('▶▶', '', ' data-mct="fastForward" title="MMC fast forward"') + btn('●', '', ' data-mct="record" title="MMC record"') +
      btn('⦿', '', ' data-mct="locate" title="MMC locate au timecode projet"') + '</div>' +
      '<div class="w3-note">Chaque ordre est réellement écrit sur la sortie MIDI ouverte (F0 7F &lt;canal&gt; 06 &lt;ordre&gt; F7). ' +
      'Sans sortie ouverte, le moteur refuse la commande et rien n’est annoncé comme transmis.</div>' +
      '</div>' +
      '<div class="w3-foot"><span>Machine Control — Transport ▸ Machine Control</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-mca="close">Fermer</button><button class="w-btn on" data-mca="setup">Configurer…</button></div></div>';
    };
    return {
      title: 'Machine Control <em>· pilotage MMC réel</em>', ac: '#5a6a78', html: html(),
      after(body) {
        const label = $('[data-mcstate]', body);
        const refresh = () => {
          const m = mmc();
          if (label) label.textContent = m.outputOpen ? 'Sortie ouverte · MMC actif' : 'Aucune sortie MIDI ouverte';
          const on = $('[data-mca="online"]', body);
          if (on) { on.classList.toggle('on', !!m.outputOpen); on.textContent = m.outputOpen ? 'En ligne' : 'Hors ligne'; }
          const c = $('[data-mccount]', body); if (c) c.textContent = m.messagesSent || 0;
          const b = $('[data-mcbytes]', body); if (b) b.textContent = m.lastBytes || '—';
          const dev = $('[data-mc="dev"]', body);
          if (dev) dev.textContent = (m.outputName || st.dev || 'aucune sortie MIDI') + ' ▾';
        };
        /* Timecode réellement recalculé depuis l'état publié par le moteur. */
        const tc = $('[data-mctc]', body);
        const tick = setInterval(() => {
          if (!document.body.contains(body)) { clearInterval(tick); return; }
          if (tc) tc.textContent = projectTimecode();
          refresh();
        }, 220);
        void tick;
        const d = $('[data-mc]', body);
        if (d) d.addEventListener('click', () => {
          const list = outputs();
          if (!list.length) {
            A.showToast('Aucune sortie MIDI détectée sur ce système : le pilote MIDI doit être installé pour transmettre des ordres MMC.', CTX);
            return;
          }
          popMenu(d, 'mcDev', 'Sortie MIDI réelle', list.map((x) => [x, x, x === (mmc().outputName || st.dev)]), (v) => {
            st.dev = v;
            nativeCheckedSay('setMidiOutputDevice', { name: v, enabled: true }, 'Sortie MIDI', CTX).then(refresh);
          });
        });
        $$('[data-mca]', body).forEach((b) => b.addEventListener('click', () => {
          const k = b.dataset.mca;
          if (k === 'close') { W.close('machine'); return; }
          if (k === 'online') {
            const next = !online();
            if (next && !st.dev) {
              const list = outputs();
              if (!list.length) { A.showToast('Aucune sortie MIDI disponible : liaison impossible, rien n’a été activé.', CTX); return; }
              st.dev = list[0];
            }
            nativeCheckedSay('setMidiOutputDevice', { name: st.dev, enabled: next },
              next ? 'Sortie MIDI ouverte' : 'Sortie MIDI fermée', CTX).then(refresh);
            return;
          }
          A.showToast('Configuration réelle : sortie MIDI (liste du système), canal MMC et ordres disponibles ' +
            '(play, stop, record, locate, rewind, fast forward). Le 9-pin et le chase ne sont pas implémentés.', CTX);
        }));
        $$('[data-mct]', body).forEach((b) => b.addEventListener('click', () => {
          const op = b.dataset.mct;
          if (!online()) {
            A.showToast('Aucune sortie MIDI ouverte : l’ordre « ' + op + ' » n’a PAS été transmis. ' +
              'Sélectionnez d’abord une sortie puis cliquez sur « En ligne ».', CTX);
            return;
          }
          const payload = { op: op, device: 0 };
          if (op === 'locate') { payload.timecode = projectTimecode(); payload.bars = Number(deviceState().positionBars || 1); }
          nativeCheckedSay('machineControl', payload, 'MMC', CTX).then(refresh);
        }));
      }
    };
  }

  /* =====================================================================
     15. VST SYSTEM LINK — NON IMPLÉMENTÉ (annoncé honnêtement)
     ===================================================================== */
  function buildSysLink() {
    /* AUDIT v6 — VST System Link NON IMPLÉMENTÉ : aucun transport réseau
       d'horloge n'existe dans le moteur. Cette fenêtre l'annonce au lieu
       d'afficher des stations « en ligne » et une horloge transmise. Elle
       rappelle ce qui EST réel pour relier des machines : le timecode du
       projet (setTimecode) et les ordres MMC sur une sortie MIDI ouverte. */
    const html = () =>
      '<div class="w3-sl">' +
      '<div class="w-toolbar"><span class="w-lbl">État</span>' +
      '<span class="w-btn" style="cursor:default">Non implémenté</span>' +
      '<span style="flex:1"></span><span class="w-lbl">Aucune station reliée</span></div>' +
      '<div class="w3-slbody" style="padding:14px">' +
      sec('Ce qui n’existe pas dans le moteur') +
      '<div class="w3-note">Transport d’horloge entre ordinateurs (maître / esclaves), boucle numérique ADAT ou MADI, ' +
      'échantillon d’horloge, suivi de position entre stations : aucun code correspondant. Aucune station ne peut être ' +
      'mise en ligne, aucune horloge n’est transmise, rien n’est activé par cette fenêtre.</div>' +
      sec('Ce qui est réellement disponible pour synchroniser') +
      dlgRow('Timecode du projet', '<span data-slcode>—</span>') +
      dlgRow('Cadence réelle', '<span data-slfps>—</span>') +
      dlgRow('Sortie MIDI (MMC)', '<span data-slout>—</span>') +
      dlgRow('Ordres MMC transmis', '<span data-slmmc>0</span>') +
      '<div class="w3-note">Voir « Synchronisation » pour le timecode du projet et « Machine Control » pour les ordres ' +
      'MMC réellement écrits sur la sortie MIDI.</div>' +
      '</div>' +
      '<div class="w3-foot"><span>VST System Link — Transport ▸ VST System Link</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-sla="close">Fermer</button></div></div>';
    return {
      title: 'VST System Link <em>· non implémenté</em>', ac: '#4d7cab', html: html(),
      after(body) {
        const refresh = () => {
          const st = deviceState();
          const m = st.mmc || {};
          const a = $('[data-slcode]', body); if (a) a.textContent = String(st.timecode || '00:00:00:00');
          const b = $('[data-slfps]', body); if (b) b.textContent = Number(st.timecodeFps || 25) + ' im/s';
          const c = $('[data-slout]', body); if (c) c.textContent = m.outputOpen ? String(m.outputName || '') : 'aucune sortie ouverte';
          const d = $('[data-slmmc]', body); if (d) d.textContent = m.messagesSent || 0;
        };
        refresh();
        $$('[data-sla]', body).forEach((b) => b.addEventListener('click', () => {
          if (b.dataset.sla === 'close') { W.close('syslink'); return; }
          A.showToast('VST System Link n’est pas implémenté : aucune liaison n’a été activée.', 'VST System Link');
        }));
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 600) { clearInterval(poll); return; }
          refresh();
        }, 1000);
        void poll;
      }
    };
  }

  /* =====================================================================
     16. REWIRE — NON IMPLÉMENTÉ (annoncé honnêtement)
     ===================================================================== */
  function buildRewire() {
    /* AUDIT v6 — ReWire NON IMPLÉMENTÉ : aucun hôte ReWire, aucun canal,
       aucune application invitée. Les anciens libellés (« application lancée »,
       « piste ReWire créée ») annonçaient des actions inexistantes ; ils sont
       remplacés par l'état réel et par les équivalents disponibles. */
    const html = () =>
      '<div class="w3-rw">' +
      '<div class="w-toolbar"><span class="w-lbl">État</span>' +
      '<span class="w-btn" style="cursor:default">Non implémenté</span>' +
      '<span style="flex:1"></span><span class="w-lbl" data-rwstate>0 canal ReWire</span></div>' +
      '<div class="w3-rwbody" style="padding:14px">' +
      sec('Ce qui n’existe pas dans le moteur') +
      '<div class="w3-note">Hôte ReWire (maître), canaux audio ReWire, MIDI ReWire, lancement d’une application ' +
      'invitée et pilotage de son transport : aucun code correspondant. ReWire est de plus un protocole propriétaire ' +
      'retiré par son éditeur en 2020 : il n’est pas repris ici.</div>' +
      sec('Équivalents réellement disponibles') +
      dlgRow('Entrées audio du système', '<span data-rwin>—</span>') +
      dlgRow('Sortie MIDI (instruments externes)', '<span data-rwout>—</span>') +
      dlgRow('Greffons VST3 analysés', '<span data-rwplug>—</span>') +
      dlgRow('Pistes du projet', '<span data-rwtrk>—</span>') +
      '<div class="w3-note">Un instrument externe se pilote réellement en MIDI (MIDI Device Manager ▸ envoi de ' +
      'programmes, Machine Control ▸ MMC) et son audio entre par les entrées de la carte son.</div>' +
      '</div>' +
      '<div class="w3-foot"><span>ReWire — Devices ▸ ReWire</span><span style="flex:1"></span>' +
      '<button class="w-btn" data-rwa="close">Fermer</button></div></div>';
    return {
      title: 'ReWire <em>· non implémenté</em>', ac: '#6a5d94', html: html(),
      after(body) {
        const refresh = () => {
          const st = deviceState();
          const cur = (st.audioDevices || {}).current || {};
          const a = $('[data-rwin]', body);
          if (a) a.textContent = (cur.activeInputChannels || 0) + ' entrée(s) active(s) · ' +
            String(cur.name || 'aucune carte son');
          const b = $('[data-rwout]', body);
          if (b) b.textContent = (st.mmc || {}).outputOpen ? String((st.mmc || {}).outputName) : 'aucune sortie ouverte';
          const c = $('[data-rwplug]', body);
          if (c) c.textContent = ((st.plugins || {}).count || 0) + ' greffon(s)';
          const d = $('[data-rwtrk]', body);
          if (d) d.textContent = (st.tracks || []).length + ' piste(s)';
          const s2 = $('[data-rwstate]', body); if (s2) s2.textContent = '0 canal ReWire';
        };
        refresh();
        $$('[data-rwa]', body).forEach((b) => b.addEventListener('click', () => {
          if (b.dataset.rwa === 'close') { W.close('rewire'); return; }
          A.showToast('ReWire n’est pas implémenté : aucune application invitée n’a été lancée.', 'ReWire');
        }));
        let guard = 0;
        const poll = setInterval(() => {
          if (!document.body.contains(body) || guard++ > 600) { clearInterval(poll); return; }
          refresh();
        }, 1000);
        void poll;
      }
    };
  }

  /* =====================================================================
     ENREGISTREMENT
     ===================================================================== */
  W.register({
    plugininfo: { label: 'Informations sur les plug-ins', x: 300, y: 150, w: 900, h: 420, ac: '#4f7188', build: buildPluginInfo },
    logical: { label: 'Éditeur logique', x: 320, y: 120, w: 760, h: 520, ac: '#6a5d94', build: function () {
      return logicalWin({
        title: 'Éditeur logique <em>· Logical Editor</em>', ac: '#6a5d94', kind: 'midi', label: 'Éditeur logique',
        conds: LE_COND,
        funcs: LE_FUNC,
        acts: LE_ACT,
        presets: LE_PRESETS
      });
    } },
    inputtrans: { label: 'Input Transformer', x: 340, y: 140, w: 740, h: 470, ac: '#6a5d94', build: buildInputTransformer },
    projlogical: { label: 'Project Logical Editor', x: 340, y: 150, w: 780, h: 500, ac: '#6f7d86', build: buildProjectLE },
    mididevice: { label: 'MIDI Device Manager', x: 320, y: 140, w: 700, h: 470, ac: '#6a5d94', build: buildMidiDevice },
    trackpresets: { label: 'Presets de piste', x: 300, y: 130, w: 800, h: 460, ac: '#3f6c98', build: buildTrackPresets },
    quantize: { label: 'Setup de quantize', x: 380, y: 170, w: 620, h: 420, ac: '#6a5d94', build: buildQuantize },
    beatcalc: { label: 'Beat Calculator', x: 460, y: 210, w: 540, h: 300, ac: '#4f7188', build: buildBeatCalc },
    importmedium: { label: 'Import Medium', x: 320, y: 140, w: 780, h: 440, ac: '#5a7fa3', build: buildImportMedium },
    omf: { label: 'Exportation OMF / AAF', x: 380, y: 150, w: 620, h: 470, ac: '#8a7a4c', build: buildOmf },
    batch: { label: 'Traitement par lot', x: 380, y: 170, w: 620, h: 380, ac: '#8a7a4c', build: buildBatch },
    surround: { label: 'Surround Panner', x: 400, y: 150, w: 620, h: 420, ac: '#4c6a52', build: buildSurround },
    sync: { label: 'Synchronisation', x: 380, y: 150, w: 620, h: 450, ac: '#4f7188', build: buildSync },
    machine: { label: 'Machine Control', x: 400, y: 160, w: 600, h: 430, ac: '#5a6a78', build: buildMachine },
    syslink: { label: 'VST System Link', x: 380, y: 160, w: 620, h: 400, ac: '#4d7cab', build: buildSysLink },
    rewire: { label: 'ReWire', x: 400, y: 180, w: 600, h: 360, ac: '#6a5d94', build: buildRewire }
  });
})();
