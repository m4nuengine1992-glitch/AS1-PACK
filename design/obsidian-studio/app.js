(() => {
  const BARS = 32;
  const state = {
    workspace: "produktion",
    playing: false,
    recording: false,
    loop: true,
    metro: false,
    beat: 0,
    selected: "clip-lead",
    browserPage: "samples",
    browserCat: "Alle",
    dock: "mixer",
    panels: { browser: true, inspector: true, mixer: true, piano: false },
  };

  const tracks = [
    { id: "grp-drums", name: "Drums", kind: "group", color: "#C4A574", group: true },
    { id: "kick", name: "Kick", kind: "audio", color: "#C4A574", child: true },
    { id: "snare", name: "Snare", kind: "audio", color: "#C4A574", child: true },
    { id: "hats", name: "Hi-Hat", kind: "audio", color: "#C4A574", child: true },
    { id: "bass", name: "808", kind: "midi", color: "#8B7FD4" },
    { id: "piano", name: "Piano", kind: "midi", color: "#7C9BB8" },
    { id: "lead", name: "Lead", kind: "audio", color: "#5AA8A4" },
    { id: "dbl", name: "Doubles", kind: "audio", color: "#5AA8A4" },
    { id: "pad", name: "Pad", kind: "audio", color: "#6A8494" },
    { id: "hall", name: "Hall", kind: "fx", color: "#7C6CFF" },
  ];

  const clips = [
    { id: "clip-kick", track: "kick", name: "Kick 03", type: "audio", start: 0, bars: 32, seed: 2 },
    { id: "clip-snare", track: "snare", name: "Snare 04", type: "audio", start: 8, bars: 24, seed: 5 },
    { id: "clip-hats", track: "hats", name: "Hats Loop", type: "audio", start: 0, bars: 32, seed: 8 },
    { id: "clip-bass", track: "bass", name: "808 Linie", type: "midi", start: 8, bars: 16, seed: 3 },
    { id: "clip-piano", track: "piano", name: "Piano Motiv", type: "midi", start: 0, bars: 16, seed: 7 },
    { id: "clip-piano-2", track: "piano", name: "Piano Hook", type: "midi", start: 16, bars: 8, seed: 11 },
    { id: "clip-lead", track: "lead", name: "Lead · Take 3", type: "audio", start: 8, bars: 16, seed: 4 },
    { id: "clip-lead-2", track: "lead", name: "Lead Outro", type: "audio", start: 24, bars: 8, seed: 9 },
    { id: "clip-dbl", track: "dbl", name: "Doubles", type: "audio", start: 16, bars: 8, seed: 6 },
    { id: "clip-pad", track: "pad", name: "Pad C-Moll", type: "audio", start: 0, bars: 32, seed: 1 },
  ];

  const mixerChannels = [
    { id: "kick", name: "Kick", color: "#C4A574", db: "−6,2", pan: 50, inserts: ["EQ"], send: "Hall", fader: 0.62, meter: 0.58 },
    { id: "snare", name: "Snare", color: "#C4A574", db: "−8,0", pan: 50, inserts: ["Smooth Comp"], send: "Hall", fader: 0.55, meter: 0.5 },
    { id: "hats", name: "Hi-Hat", color: "#C4A574", db: "−14,4", pan: 38, inserts: [], send: "—", fader: 0.4, meter: 0.32 },
    { id: "bass", name: "808", color: "#8B7FD4", db: "−5,1", pan: 50, inserts: ["EQ"], send: "—", fader: 0.66, meter: 0.64 },
    { id: "piano", name: "Piano", color: "#7C9BB8", db: "−10,8", pan: 58, inserts: ["Hall"], send: "Hall", fader: 0.48, meter: 0.4 },
    { id: "lead", name: "Lead", color: "#5AA8A4", db: "−4,6", pan: 50, inserts: ["V0K4LZ", "EQ"], send: "Hall", fader: 0.7, meter: 0.72 },
    { id: "dbl", name: "Doubles", color: "#5AA8A4", db: "−9,4", pan: 30, inserts: ["EQ"], send: "Hall", fader: 0.5, meter: 0.44 },
    { id: "pad", name: "Pad", color: "#6A8494", db: "−12,0", pan: 50, inserts: [], send: "Hall", fader: 0.42, meter: 0.36 },
    { id: "grp-drums", name: "Drums", color: "#C4A574", db: "−3,8", pan: 50, inserts: ["Bummble-G"], send: "—", fader: 0.74, meter: 0.68 },
    { id: "hall", name: "Hall", color: "#7C6CFF", db: "−16,2", pan: 50, inserts: ["Hall"], send: "—", fader: 0.34, meter: 0.28 },
    { id: "master", name: "Master", color: "#00D4C7", db: "−1,4", pan: 50, inserts: ["Master Channel", "Limiter"], send: "—", fader: 0.78, meter: 0.76, master: true },
  ];

  const library = {
    samples: {
      cats: ["Alle", "Kicks", "Snares", "Hi-Hats", "808", "Vocals"],
      items: [
        { folder: "Kicks", name: "Kick 03 Tight", meta: "C · 92", star: true },
        { folder: "Kicks", name: "Kick 04 Deep", meta: "C" },
        { folder: "Snares", name: "Snare 04 Crunch", meta: "—" },
        { folder: "Snares", name: "Snare 03 Rim", meta: "—" },
        { folder: "Hi-Hats", name: "Closed Hat 02", meta: "—" },
        { folder: "Hi-Hats", name: "Open Hat 01", meta: "92 BPM" },
        { folder: "808", name: "808 Dusty C", meta: "C-Moll" },
        { folder: "Vocals", name: "Adlib Breath", meta: "—" },
      ],
    },
    midi: {
      cats: ["Alle", "Bass", "Keys", "Drums"],
      items: [
        { folder: "Bass", name: "808 Linie C 92.mid", meta: "C-Moll · 92", star: true },
        { folder: "Keys", name: "Piano Dm 90BPM.mid", meta: "D-Moll · 90" },
        { folder: "Keys", name: "Pad Motion C.mid", meta: "C-Moll" },
        { folder: "Drums", name: "Hats 16tel.mid", meta: "92 BPM" },
      ],
    },
    sounds: {
      cats: ["Alle", "Instrumente", "Kits", "Presets"],
      items: [
        { folder: "Instrumente", name: "Upright Piano", meta: "Halten", star: true },
        { folder: "Instrumente", name: "Cello Section", meta: "Sustain" },
        { folder: "Instrumente", name: "Pipe Organ", meta: "Sustain" },
        { folder: "Kits", name: "Punch Kit", meta: "16 Pads" },
        { folder: "Presets", name: "Dusty Keys", meta: "Synth" },
        { folder: "Presets", name: "Night Pad", meta: "Synth" },
      ],
    },
  };

  const $ = (id) => document.getElementById(id);

  function wavePath(seed, w, h) {
    const mid = h / 2;
    let d = `M 0 ${mid}`;
    const n = 48;
    for (let i = 0; i <= n; i++) {
      const x = (i / n) * w;
      const env = 0.35 + 0.65 * Math.sin((i / n) * Math.PI);
      const y = mid + Math.sin(i * 0.7 + seed) * env * (h * 0.38) * (0.55 + 0.45 * Math.sin(i * 0.23 + seed * 2));
      d += ` L ${x.toFixed(1)} ${y.toFixed(1)}`;
    }
    for (let i = n; i >= 0; i--) {
      const x = (i / n) * w;
      const env = 0.35 + 0.65 * Math.sin((i / n) * Math.PI);
      const y = mid - Math.sin(i * 0.7 + seed) * env * (h * 0.38) * (0.55 + 0.45 * Math.sin(i * 0.23 + seed * 2));
      d += ` L ${x.toFixed(1)} ${y.toFixed(1)}`;
    }
    return d + " Z";
  }

  function midiNotes(seed) {
    const notes = [];
    for (let i = 0; i < 8; i++) {
      notes.push({
        l: 4 + ((i * 11 + seed * 3) % 86),
        t: 8 + ((i * 7 + seed) % 22),
        w: 8 + ((i * 5 + seed) % 14),
      });
    }
    return notes;
  }

  function renderArrangement() {
    const headers = $("headers");
    const lanes = $("lanes");
    headers.innerHTML = `<div class="song-spacer"></div><div class="ruler"></div>` + tracks.map((t) => `
      <div class="track-head ${t.group ? "group" : ""} ${t.child ? "child" : ""}">
        <span class="swatch" style="background:${t.color}"></span>
        <span class="tname">${t.name}</span>
        ${t.group ? "" : `<button class="mini ${t.id === "lead" ? "on-r" : ""}" type="button">R</button>
        <button class="mini" type="button">S</button>
        <button class="mini" type="button">M</button>`}
      </div>`).join("");

    const bars = Array.from({ length: BARS }, (_, i) => `<span>${i + 1}</span>`).join("");
    lanes.innerHTML = `<div class="ruler">${bars}</div>` + tracks.map((t) => {
      const trackClips = clips.filter((c) => c.track === t.id).map((c) => {
        const left = c.start * 48;
        const width = c.bars * 48 - 6;
        const selected = state.selected === c.id ? " selected" : "";
        const body = c.type === "audio"
          ? `<svg viewBox="0 0 200 32" preserveAspectRatio="none"><path d="${wavePath(c.seed, 200, 32)}" fill="rgba(0,212,199,0.45)"></path></svg>`
          : `<div class="notes">${midiNotes(c.seed).map((n) => `<i style="left:${n.l}%;top:${n.t}px;width:${n.w}%"></i>`).join("")}</div>`;
        return `<button class="clip ${c.type}${selected}" data-clip="${c.id}" style="left:${left}px;width:${width}px" type="button">
          <div class="cname">${c.name}</div>${body}
        </button>`;
      }).join("");
      const auto = t.id === "lead"
        ? `<div class="auto-line"><svg viewBox="0 0 1792 64" preserveAspectRatio="none"><path d="M0 40 C 200 38, 400 22, 640 28 S 1100 48, 1400 30 S 1792 36, 1792 36" fill="none" stroke="#FFB454" stroke-width="1.5" opacity="0.7"/></svg></div>`
        : "";
      return `<div class="lane ${t.group ? "group" : ""}">${auto}${trackClips}</div>`;
    }).join("") + `<div class="playhead" id="playhead"></div>`;

    $("song-strip").innerHTML = [
      ["Intro", 8], ["Strophe", 8], ["Hook", 8], ["Outro", 8],
    ].map(([name, bars]) => `<div class="part" style="width:${bars * 48}px">${name}</div>`).join("");

    lanes.querySelectorAll(".clip").forEach((el) => {
      el.addEventListener("click", () => selectClip(el.dataset.clip));
    });
    syncScroll();
  }

  function syncScroll() {
    const headers = $("headers");
    const lanes = $("lanes");
    const strip = $("song-strip");
    lanes.onscroll = () => {
      headers.scrollTop = lanes.scrollTop;
      strip.scrollLeft = lanes.scrollLeft;
    };
    headers.onscroll = () => { lanes.scrollTop = headers.scrollTop; };
  }

  function channelHtml(ch, compact) {
    const route = ch.master ? "Out 1/2" : "→ " + (ch.id === "kick" || ch.id === "snare" || ch.id === "hats" ? "Drums" : "Master");
    const inserts = compact
      ? ""
      : `<div class="inserts">${(ch.inserts.length ? ch.inserts : ["+ Plugin"]).map((n) => `<div class="insert"><span class="dot"></span>${n}</div>`).join("")}
        <div class="insert"><span class="dot"></span>${ch.send === "—" ? "+ Send" : "Send " + ch.send}</div>
      </div>`;
    const ticks = [12, 28, 46, 64, 82].map((top, i) => `<span class="tick ${i === 2 ? "zero" : ""}" style="top:${top}%"></span>`).join("");
    const meter = Math.round(ch.meter * 100);
    return `<article class="channel ${ch.master ? "master" : ""} ${compact ? "compact" : ""}" data-channel="${ch.id}">
      <div class="ch-color" style="background:${ch.color}"></div>
      <div class="cname">${ch.name}</div>
      ${compact ? "" : `<div class="route">${route}</div>`}
      ${inserts}
      ${compact ? "" : `<div class="pan"><span>L</span><b><i style="left:${ch.pan}%"></i></b><span>R</span></div>`}
      <div class="fader-row">
        <div class="meters">
          <div class="meter"><div class="fill" data-meter="${ch.id}" style="height:${meter}%"></div></div>
          <div class="meter"><div class="fill" data-meter="${ch.id}-r" style="height:${Math.max(8, meter - 6)}%"></div></div>
        </div>
        <div class="fader">${ticks}<div class="rail"></div><div class="cap" style="bottom:${Math.round(ch.fader * 100)}%"></div></div>
      </div>
      <div class="db">${ch.db} dB</div>
      <div class="ch-btns">
        <button class="mini" type="button">M</button>
        <button class="mini" type="button">S</button>
        ${ch.master ? "" : `<button class="mini ${ch.id === "lead" ? "on-r" : ""}" type="button">R</button>`}
      </div>
    </article>`;
  }

  function renderMixer() {
    const strips = mixerChannels.filter((ch) => !ch.master);
    const master = mixerChannels.find((ch) => ch.master);
    $("mixer").innerHTML = strips.map((ch) => channelHtml(ch, true)).join("");
    $("mixer-master").innerHTML = channelHtml(master, true);
    $("mixer-full").innerHTML = strips.map((ch) => channelHtml(ch, false)).join("");
    $("mixer-full-master").innerHTML = channelHtml(master, false);
  }

  function renderPiano() {
    const names = ["C5", "B4", "A#4", "A4", "G#4", "G4", "F#4", "F4", "E4", "D#4", "D4", "C#4", "C4", "B3", "A#3", "A3"];
    $("piano-keys").innerHTML = names.map((n) => `<div class="key ${n.includes("#") ? "black" : ""}">${n}</div>`).join("");
    const notes = [
      [4, 18, 10], [16, 28, 8], [26, 22, 9], [38, 34, 12],
      [52, 40, 10], [64, 28, 7], [74, 46, 11], [88, 32, 9],
      [8, 52, 6], [22, 58, 5], [48, 62, 6],
    ];
    $("piano-roll").innerHTML = notes.map(([l, t, w], i) =>
      `<div class="note ${i > 7 ? "ghost" : ""}" style="left:${l}%;top:${t}%;width:${w}%"></div>`
    ).join("");
    $("piano-vel").innerHTML = [18, 26, 14, 30, 22, 16, 28, 20, 12, 24, 18, 26, 15, 21].map((h) => `<b style="height:${h}px"></b>`).join("");
  }

  function renderBrowser() {
    const page = library[state.browserPage];
    $("browser-cats").innerHTML = page.cats.map((c) =>
      `<button type="button" class="${c === state.browserCat ? "active" : ""}" data-cat="${c}">${c}</button>`
    ).join("");
    const items = page.items.filter((it) => state.browserCat === "Alle" || it.folder === state.browserCat);
    let html = "";
    let folder = "";
    items.forEach((it) => {
      if (it.folder !== folder) {
        folder = it.folder;
        html += `<div class="folder">${folder}</div>`;
      }
      html += `<button class="file" type="button" data-file="${it.name}"><span class="star ${it.star ? "on" : ""}">★</span>${it.name}<span class="meta">${it.meta}</span></button>`;
    });
    $("browser-list").innerHTML = html;
    $("browser-cats").querySelectorAll("button").forEach((b) => {
      b.onclick = () => { state.browserCat = b.dataset.cat; renderBrowser(); };
    });
    $("browser-list").querySelectorAll(".file").forEach((b) => {
      b.onclick = () => {
        $("browser-list").querySelectorAll(".file").forEach((x) => x.classList.remove("active"));
        b.classList.add("active");
        $("preview-name").textContent = b.dataset.file;
      };
    });
  }

  function selectClip(id) {
    state.selected = id;
    document.querySelectorAll(".clip").forEach((c) => c.classList.toggle("selected", c.dataset.clip === id));
    renderInspector();
  }

  function renderInspector() {
    const clip = clips.find((c) => c.id === state.selected);
    const body = $("insp-body");
    if (!clip) {
      body.innerHTML = `<div class="insp-kicker">Projekt</div><div class="insp-title">Nachtfahrt</div><div class="insp-sub">Kein Clip ausgewählt</div>`;
      $("status-sel").textContent = "—";
      return;
    }
    const track = tracks.find((t) => t.id === clip.track);
    $("status-sel").textContent = `${track.name} · ${clip.name}`;
    if (clip.type === "audio") {
      body.innerHTML = `
        <div>
          <div class="insp-kicker">Audioclip</div>
          <div class="insp-title">${clip.name}</div>
          <div class="insp-sub">Spur ${track.name} · Audio</div>
        </div>
        <div class="kv">
          <span>Start</span><strong>${clip.start + 1}.1.1</strong>
          <span>Länge</span><strong>${clip.bars} Takte</strong>
          <span>Datei</span><strong>Lead_T3.wav</strong>
          <span>Raster</span><strong>an</strong>
        </div>
        <div class="slider-row"><label>Pegel <strong>−1,8 dB</strong></label><input type="range" min="0" max="100" value="62"></div>
        <div class="slider-row"><label>Tonhöhe <strong>0 HT</strong></label><input type="range" min="0" max="100" value="50"></div>
        <div class="slider-row"><label>Fade-In <strong>24 ms</strong></label><input type="range" min="0" max="100" value="18"></div>
        <div class="slider-row"><label>Fade-Out <strong>80 ms</strong></label><input type="range" min="0" max="100" value="34"></div>
        <div class="insp-actions">
          <button class="chip" type="button">Normalisieren</button>
          <button class="chip ghost" type="button">Umkehren</button>
          <button class="chip ghost" type="button">Stumm</button>
          <button class="chip ghost" type="button">Audio-Editor</button>
        </div>`;
    } else {
      body.innerHTML = `
        <div>
          <div class="insp-kicker">MIDI-Clip</div>
          <div class="insp-title">${clip.name}</div>
          <div class="insp-sub">Spur ${track.name} · ${track.id === "piano" ? "Upright Piano" : "808 Dusty"}</div>
        </div>
        <div class="kv">
          <span>Start</span><strong>${clip.start + 1}.1.1</strong>
          <span>Länge</span><strong>${clip.bars} Takte</strong>
          <span>Variante</span><strong>A</strong>
          <span>Skala</span><strong>C-Moll</strong>
        </div>
        <div class="slider-row"><label>Velocity <strong>96</strong></label><input type="range" min="0" max="127" value="96"></div>
        <div class="slider-row"><label>Swing <strong>12 %</strong></label><input type="range" min="0" max="100" value="12"></div>
        <div class="insp-actions">
          <button class="chip" type="button">Quantisieren</button>
          <button class="chip ghost" type="button">Akkorde</button>
          <button class="chip ghost" type="button">Humanize</button>
          <button class="chip ghost" type="button">Arpeggio</button>
          <button class="chip ghost" type="button">Piano Roll</button>
        </div>`;
      body.querySelector(".insp-actions").lastElementChild.onclick = () => setDock("piano");
    }
  }

  function renderTakes() {
    const takes = [
      ["Take 1", "0:42 · −8,4 dB", false],
      ["Take 2", "0:42 · −5,1 dB", false],
      ["Take 3", "0:42 · −3,1 dB · Comp", true],
      ["Take 4", "0:18 · Punch Hook", false],
    ];
    $("takes").innerHTML = takes.map(([n, m, a]) =>
      `<button class="take ${a ? "active" : ""}" type="button"><strong>${n}</strong><div class="meta">${m}</div></button>`
    ).join("");
    $("rec-wave").innerHTML = `<svg viewBox="0 0 800 220" preserveAspectRatio="none"><path d="${wavePath(4, 800, 220)}" fill="rgba(0,212,199,0.35)"></path>
      <line x1="180" y1="0" x2="180" y2="220" stroke="#FFB454" stroke-width="1"/>
      <line x1="360" y1="0" x2="360" y2="220" stroke="#FFB454" stroke-width="1"/>
      <line x1="520" y1="0" x2="520" y2="220" stroke="#FFB454" stroke-width="1"/>
      <line x1="700" y1="0" x2="700" y2="220" stroke="#00D4C7" stroke-width="2"/></svg>`;
  }

  function pluginCards(target, items) {
    $(target).innerHTML = items.map((p) => `
      <article class="plugin-card">
        <header><span class="dot" style="width:8px;height:8px;border-radius:50%;background:var(--primary);display:inline-block"></span>${p.name}<span style="margin-left:auto;color:var(--muted);font-weight:500">${p.mix}</span></header>
        ${p.rows.map(([k, v]) => `<div class="row"><span>${k}</span><strong>${v}</strong></div>`).join("")}
      </article>`).join("");
  }

  function drawSpectrum(svg, tall) {
    const bars = [];
    const n = tall ? 48 : 28;
    const h = tall ? 280 : 140;
    const width = tall ? 620 : 380;
    for (let i = 0; i < n; i++) {
      const bh = 24 + (Math.sin(i * 0.45) * 0.5 + 0.5) * (h * 0.72) * (1 - i / (n * 1.35));
      const x = 16 + i * (width / n);
      bars.push(`<rect x="${x}" y="${h - 18 - bh}" width="${tall ? 9 : 10}" height="${bh}" rx="2" fill="#00D4C7" opacity="${0.4 + (i % 5) * 0.08}"/>`);
    }
    svg.innerHTML = bars.join("");
  }

  function drawStereo() {
    $("mix-stereo").innerHTML = `
      <circle cx="200" cy="78" r="46" fill="none" stroke="#2C3340"/>
      <ellipse cx="200" cy="78" rx="34" ry="22" fill="rgba(124,108,255,0.25)" stroke="#7C6CFF"/>
      <line x1="200" y1="24" x2="200" y2="132" stroke="#2C3340"/>
      <line x1="140" y1="78" x2="260" y2="78" stroke="#2C3340"/>`;
    $("master-gonio").innerHTML = `
      <circle cx="120" cy="108" r="70" fill="none" stroke="#2C3340"/>
      <ellipse cx="120" cy="108" rx="48" ry="30" fill="rgba(0,212,199,0.18)" stroke="#00D4C7"/>
      <line x1="120" y1="30" x2="120" y2="186" stroke="#2C3340"/>
      <line x1="42" y1="108" x2="198" y2="108" stroke="#2C3340"/>`;
    drawSpectrum($("mix-levels"), false);
    drawSpectrum($("master-spectrum"), true);
  }

  function setWorkspace(name) {
    state.workspace = name;
    document.querySelectorAll("[data-workspace]").forEach((b) => b.classList.toggle("active", b.dataset.workspace === name));
    const prod = name === "produktion";
    $("arrange").classList.toggle("hidden", !prod);
    $("dock").classList.toggle("hidden", !prod || (!state.panels.mixer && !state.panels.piano));
    $("split-dock").classList.toggle("hidden", !prod || (!state.panels.mixer && !state.panels.piano));
    $("mode-record").classList.toggle("show", name === "aufnahme");
    $("mode-mix").classList.toggle("show", name === "mix");
    $("mode-master").classList.toggle("show", name === "mastering");
    $("center").classList.toggle("alt-mode", !prod);
    $("stage").classList.toggle("mode-focus", !prod);
    applyPanels();
  }

  function setDock(which) {
    state.dock = which;
    state.panels.mixer = which === "mixer";
    state.panels.piano = which === "piano";
    document.querySelectorAll("[data-dock]").forEach((b) => b.classList.toggle("active", b.dataset.dock === which));
    $("mixer-wrap").classList.toggle("show", which === "mixer");
    $("piano-wrap").classList.toggle("show", which === "piano");
    if (which === "piano") {
      const current = parseFloat(getComputedStyle(document.documentElement).getPropertyValue("--dock-h"));
      if (current < 280) document.documentElement.style.setProperty("--dock-h", "280px");
    }
    document.querySelector('[data-panel="mixer"]').classList.toggle("on", which === "mixer");
    document.querySelector('[data-panel="piano"]').classList.toggle("on", which === "piano");
    applyPanels();
  }

  function applyPanels() {
    const stage = $("stage");
    stage.classList.toggle("hide-browser", !state.panels.browser);
    stage.classList.toggle("hide-inspector", !state.panels.inspector);
    document.querySelector('[data-panel="browser"]').classList.toggle("on", state.panels.browser);
    document.querySelector('[data-panel="inspector"]').classList.toggle("on", state.panels.inspector);

    const prod = state.workspace === "produktion";
    const dockOpen = prod && (state.panels.mixer || state.panels.piano);
    $("center").classList.toggle("hide-dock", !dockOpen);
    $("dock").classList.toggle("hidden", !dockOpen);
    $("split-dock").classList.toggle("hidden", !dockOpen);
  }

  function togglePanel(name) {
    if (name === "mixer") {
      if (state.panels.mixer && state.dock === "mixer") {
        state.panels.mixer = false;
        if (state.panels.piano) setDock("piano");
        else applyPanels();
      } else {
        state.panels.mixer = true;
        setDock("mixer");
        if (state.workspace !== "produktion") setWorkspace("produktion");
      }
      document.querySelector('[data-panel="mixer"]').classList.toggle("on", state.panels.mixer && state.dock === "mixer");
      return;
    }
    if (name === "piano") {
      if (state.panels.piano && state.dock === "piano") {
        state.panels.piano = false;
        if (state.panels.mixer) setDock("mixer");
        else applyPanels();
      } else {
        state.panels.piano = true;
        setDock("piano");
        if (state.workspace !== "produktion") setWorkspace("produktion");
      }
      document.querySelector('[data-panel="piano"]').classList.toggle("on", state.panels.piano && state.dock === "piano");
      return;
    }
    state.panels[name] = !state.panels[name];
    applyPanels();
  }

  function formatClock(beat) {
    const bar = Math.floor(beat / 4) + 1;
    const b = Math.floor(beat % 4) + 1;
    const t = Math.floor((beat % 1) * 4) + 1;
    return `${bar}.${b}.${t}`;
  }

  let last = 0;
  function tick(ts) {
    if (!last) last = ts;
    const dt = (ts - last) / 1000;
    last = ts;
    if (state.playing) {
      state.beat += dt * (92 / 60);
      if (state.loop && state.beat >= 32 * 4) state.beat = 0;
      if (!state.loop && state.beat >= 32 * 4) {
        state.playing = false;
        state.beat = 32 * 4;
      }
      $("clock").textContent = formatClock(state.beat);
      const head = $("playhead");
      if (head) head.style.left = `${(state.beat / 4) * 48}px`;
      $("cpu").textContent = `${10 + Math.round(Math.random() * 4)} %`;
      document.querySelectorAll("[data-meter]").forEach((m) => {
        const base = 0.3 + Math.random() * 0.5;
        m.style.height = `${Math.round(base * 100)}%`;
      });
      const fill = $("in-fill");
      if (fill) fill.style.width = `${48 + Math.round(Math.random() * 18)}%`;
    }
    requestAnimationFrame(tick);
  }

  function bindTransport() {
    $("btn-play").onclick = () => {
      state.playing = true;
      $("btn-play").classList.add("on");
    };
    $("btn-stop").onclick = () => {
      state.playing = false;
      state.recording = false;
      $("btn-play").classList.remove("on");
      $("btn-rec").classList.remove("on");
    };
    $("btn-rec").onclick = () => {
      state.recording = !state.recording;
      $("btn-rec").classList.toggle("on", state.recording);
      if (state.recording) {
        state.playing = true;
        $("btn-play").classList.add("on");
      }
    };
    $("btn-start").onclick = () => {
      state.beat = 0;
      $("clock").textContent = "1.1.1";
      const head = $("playhead");
      if (head) head.style.left = "0px";
    };
    $("btn-loop").onclick = () => {
      state.loop = !state.loop;
      $("btn-loop").classList.toggle("on", state.loop);
    };
    $("btn-metro").onclick = () => {
      state.metro = !state.metro;
      $("btn-metro").classList.toggle("on", state.metro);
    };
  }

  function bindResize() {
    document.querySelectorAll("[data-resize]").forEach((split) => {
      split.addEventListener("pointerdown", (e) => {
        e.preventDefault();
        split.classList.add("dragging");
        const kind = split.dataset.resize;
        const startX = e.clientX;
        const startY = e.clientY;
        const styles = getComputedStyle(document.documentElement);
        const startBrowser = parseFloat(styles.getPropertyValue("--browser-w"));
        const startInspector = parseFloat(styles.getPropertyValue("--inspector-w"));
        const startDock = parseFloat(styles.getPropertyValue("--dock-h"));
        const move = (ev) => {
          if (kind === "browser") {
            const w = Math.min(420, Math.max(180, startBrowser + (ev.clientX - startX)));
            document.documentElement.style.setProperty("--browser-w", `${w}px`);
          } else if (kind === "inspector") {
            const w = Math.min(440, Math.max(200, startInspector - (ev.clientX - startX)));
            document.documentElement.style.setProperty("--inspector-w", `${w}px`);
          } else if (kind === "dock") {
            const h = Math.min(420, Math.max(140, startDock - (ev.clientY - startY)));
            document.documentElement.style.setProperty("--dock-h", `${h}px`);
          }
        };
        const up = () => {
          split.classList.remove("dragging");
          window.removeEventListener("pointermove", move);
          window.removeEventListener("pointerup", up);
        };
        window.addEventListener("pointermove", move);
        window.addEventListener("pointerup", up);
      });
    });
  }

  function bindUi() {
    document.querySelectorAll("[data-workspace]").forEach((b) => {
      b.onclick = () => setWorkspace(b.dataset.workspace);
    });
    document.querySelectorAll("[data-panel]").forEach((b) => {
      b.onclick = () => togglePanel(b.dataset.panel);
    });
    document.querySelectorAll("[data-hide]").forEach((b) => {
      b.onclick = () => {
        const which = b.dataset.hide;
        if (which === "dock") {
          state.panels.mixer = false;
          state.panels.piano = false;
          document.querySelector('[data-panel="mixer"]').classList.remove("on");
          document.querySelector('[data-panel="piano"]').classList.remove("on");
          applyPanels();
        } else togglePanel(which);
      };
    });
    document.querySelectorAll("[data-browser]").forEach((b) => {
      b.onclick = () => {
        state.browserPage = b.dataset.browser;
        state.browserCat = "Alle";
        document.querySelectorAll("[data-browser]").forEach((x) => x.classList.toggle("active", x === b));
        renderBrowser();
      };
    });
    document.querySelectorAll("[data-dock]").forEach((b) => {
      b.onclick = () => setDock(b.dataset.dock);
    });
    document.querySelector(".search").addEventListener("input", (e) => {
      const q = e.target.value.toLowerCase();
      $("browser-list").querySelectorAll(".file").forEach((f) => {
        f.style.display = f.dataset.file.toLowerCase().includes(q) ? "" : "none";
      });
    });
  }

  renderArrangement();
  renderMixer();
  renderPiano();
  renderBrowser();
  renderInspector();
  renderTakes();
  pluginCards("mix-chain", [
    { name: "V0K4LZ", mix: "100 %", rows: [["De-Ess", "−4,2 dB"], ["Comp", "3,1 : 1"], ["Air", "+1,4 dB"]] },
    { name: "EQ", mix: "100 %", rows: [["Low Cut", "90 Hz"], ["Presence", "+2,0 dB"]] },
    { name: "Hall", mix: "18 %", rows: [["Decay", "1,8 s"], ["Pre", "24 ms"]] },
  ]);
  pluginCards("master-chain", [
    { name: "Auto EQ", mix: "an", rows: [["Profil", "Mix"], ["Stärke", "70 %"]] },
    { name: "Smooth Comp", mix: "an", rows: [["Threshold", "−18 dB"], ["Ratio", "2,0 : 1"]] },
    { name: "Master Channel", mix: "an", rows: [["Ceiling", "−1,0 dB"], ["Width", "108 %"]] },
    { name: "Limiter", mix: "an", rows: [["Gain", "+1,6 dB"], ["Release", "80 ms"]] },
  ]);
  drawStereo();
  bindTransport();
  bindResize();
  bindUi();
  applyPanels();
  const head = $("playhead");
  if (head) head.style.left = "0px";
  requestAnimationFrame(tick);
})();
