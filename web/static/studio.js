const byId = (id) => document.getElementById(id);

const canvas = byId("trace");
const context = canvas.getContext("2d");
let points = [];
let historyId;
let historyInitialized = false;

const SOUND_STORAGE_KEY = "wandStudio.soundEnabled";
let soundEnabled = (() => {
  try {
    return localStorage.getItem(SOUND_STORAGE_KEY) !== "false";
  } catch {
    return true;
  }
})();
let autoplayBlocked = false;
const audioManifest = new Map();
const audioCache = new Map();
let audioCtx = null;
let currentAudio = null;
let currentFallbackTimer = null;
let playingSlug = null;
let lastLiveSpoken = { slug: null, time: 0 };

function slugify(name) {
  return String(name || "")
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, "-")
    .replace(/^-|-$/g, "");
}

function ensureAudioContext() {
  const AudioContextCtor = window.AudioContext || window.webkitAudioContext;
  if (!AudioContextCtor) return null;
  if (!audioCtx) audioCtx = new AudioContextCtor();
  if (audioCtx.state === "suspended") {
    audioCtx.resume().catch(() => {});
  }
  return audioCtx;
}

function updateSoundToggle() {
  const btn = byId("sound-toggle");
  if (!btn) return;
  btn.setAttribute("aria-pressed", String(soundEnabled));
  btn.dataset.blocked = String(autoplayBlocked && soundEnabled);
  btn.setAttribute("aria-label", soundEnabled ? "Mute live spell sounds" : "Enable live spell sounds");
  const label = btn.querySelector(".sound-label");
  if (label) {
    label.textContent = !soundEnabled ? "Sound muted" : autoplayBlocked ? "Click for sound" : "Sound on";
  }
}

function syncPlayButtons() {
  for (const btn of document.querySelectorAll(".play-btn")) {
    const active = Boolean(playingSlug && btn.dataset.spellSlug === playingSlug);
    btn.classList.toggle("playing", active);
    btn.setAttribute("aria-pressed", String(active));
  }
}

function stopSpellSound() {
  if (currentAudio) {
    currentAudio.pause();
    currentAudio.currentTime = 0;
    currentAudio.onended = null;
    currentAudio.onerror = null;
    currentAudio = null;
  }
  if (currentFallbackTimer !== null) {
    clearTimeout(currentFallbackTimer);
    currentFallbackTimer = null;
  }
  if ("speechSynthesis" in window) {
    window.speechSynthesis.cancel();
  }
  playingSlug = null;
  syncPlayButtons();
}

function playFallbackChime() {
  const ctx = ensureAudioContext();
  if (!ctx) return;
  const now = ctx.currentTime;
  const notes = [523.25, 659.25, 783.99, 1046.5];
  notes.forEach((freq, idx) => {
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = idx % 2 === 0 ? "sine" : "triangle";
    osc.frequency.setValueAtTime(freq, now + idx * 0.07);
    gain.gain.setValueAtTime(0.0001, now + idx * 0.07);
    gain.gain.exponentialRampToValueAtTime(0.06 / (idx + 1), now + idx * 0.07 + 0.03);
    gain.gain.exponentialRampToValueAtTime(0.0001, now + idx * 0.07 + 0.65);
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start(now + idx * 0.07);
    osc.stop(now + idx * 0.07 + 0.7);
  });
}

function pickPreferredVoice() {
  if (!("speechSynthesis" in window)) return null;
  const voices = window.speechSynthesis.getVoices();
  return (
    voices.find((v) => /^en[-_]GB/i.test(v.lang)) ||
    voices.find((v) => /^en[-_]IE/i.test(v.lang)) ||
    voices.find((v) => /^en/i.test(v.lang)) ||
    null
  );
}

function playFallbackSpell(spellName, slug) {
  playingSlug = slug;
  syncPlayButtons();
  playFallbackChime();

  const finish = () => {
    if (playingSlug === slug) {
      playingSlug = null;
      syncPlayButtons();
    }
    if (currentFallbackTimer !== null) {
      clearTimeout(currentFallbackTimer);
      currentFallbackTimer = null;
    }
  };

  if ("speechSynthesis" in window) {
    const utterance = new SpeechSynthesisUtterance(spellName);
    const voice = pickPreferredVoice();
    if (voice) utterance.voice = voice;
    utterance.rate = 0.96;
    utterance.pitch = 1.02;
    utterance.onend = finish;
    utterance.onerror = finish;
    window.speechSynthesis.speak(utterance);
    currentFallbackTimer = setTimeout(finish, 3500);
  } else {
    currentFallbackTimer = setTimeout(finish, 900);
  }
}

function playSpellSound(spellName, { live = false, toggle = false } = {}) {
  if (!spellName || spellName === "No match") return;
  const slug = slugify(spellName);
  if (toggle && playingSlug === slug) {
    stopSpellSound();
    return;
  }
  if (live) {
    if (!soundEnabled) return;
    const now = Date.now();
    if (lastLiveSpoken.slug === slug && now - lastLiveSpoken.time < 1500) return;
    lastLiveSpoken = { slug, time: now };
  }

  stopSpellSound();
  const url = audioManifest.get(slug);
  if (!url) {
    playFallbackSpell(spellName, slug);
    return;
  }

  let audio = audioCache.get(url);
  if (!audio) {
    audio = new Audio(url);
    audio.preload = "auto";
    audioCache.set(url, audio);
  }
  currentAudio = audio;
  playingSlug = slug;
  syncPlayButtons();

  const clearIfCurrent = () => {
    if (currentAudio === audio) {
      currentAudio = null;
      playingSlug = null;
      syncPlayButtons();
    }
  };
  audio.onended = clearIfCurrent;
  audio.onerror = () => {
    clearIfCurrent();
    playFallbackSpell(spellName, slug);
  };
  audio.currentTime = 0;
  const playPromise = audio.play();
  if (playPromise && typeof playPromise.then === "function") {
    playPromise
      .then(() => {
        if (autoplayBlocked) {
          autoplayBlocked = false;
          updateSoundToggle();
        }
      })
      .catch((err) => {
        if (err?.name === "NotAllowedError") {
          autoplayBlocked = true;
          updateSoundToggle();
          clearIfCurrent();
        } else {
          clearIfCurrent();
          playFallbackSpell(spellName, slug);
        }
      });
  }
}

function createColorSwatch(spell, extraClass = "") {
  const swatch = element("span", null, extraClass ? `spell-swatch ${extraClass}` : "spell-swatch");
  const color = spell?.color || "#48E5B5";
  swatch.style.setProperty("--swatch-color", color);
  swatch.style.backgroundColor = color;
  swatch.title = `Wand tip LED: ${color}`;
  swatch.setAttribute("role", "img");
  swatch.setAttribute("aria-label", `Wand tip LED color ${color}`);
  return swatch;
}

function createPlayButton(spellName) {
  const slug = slugify(spellName);
  const btn = element("button", null, "play-btn");
  btn.type = "button";
  btn.dataset.spellSlug = slug;
  btn.setAttribute("aria-label", `Play ${spellName} sound`);
  btn.setAttribute("aria-pressed", String(playingSlug === slug));
  btn.title = `Play ${spellName}`;
  btn.innerHTML =
    '<svg class="icon-play" viewBox="0 0 24 24" aria-hidden="true"><polygon points="6,4 20,12 6,20"/></svg>' +
    '<svg class="icon-stop" viewBox="0 0 24 24" aria-hidden="true"><rect x="6" y="6" width="12" height="12" rx="2"/></svg>';
  if (playingSlug === slug) btn.classList.add("playing");
  btn.addEventListener("click", () => playSpellSound(spellName, { toggle: true }));
  return btn;
}

function unlockAudioOnGesture() {
  ensureAudioContext();
  if (autoplayBlocked) {
    autoplayBlocked = false;
    updateSoundToggle();
  }
}
window.addEventListener("pointerdown", unlockAudioOnGesture, { passive: true });
window.addEventListener("keydown", unlockAudioOnGesture, { passive: true });

byId("sound-toggle").addEventListener("click", () => {
  ensureAudioContext();
  if (autoplayBlocked && soundEnabled) {
    autoplayBlocked = false;
    updateSoundToggle();
    return;
  }
  soundEnabled = !soundEnabled;
  autoplayBlocked = false;
  try {
    localStorage.setItem(SOUND_STORAGE_KEY, String(soundEnabled));
  } catch {
    // Ignore storage errors in restricted contexts.
  }
  if (!soundEnabled) stopSpellSound();
  updateSoundToggle();
});
updateSoundToggle();
const styles = {
  waiting: "Waiting for a cast",
  recording: "Recording gesture",
  unmatched: "No template matched",
  interrupted: "Wand disconnected",
};

function drawTrace() {
  const { width, height } = canvas.getBoundingClientRect();
  if (!width || !height) return;
  const dpr = window.devicePixelRatio || 1;
  canvas.width = Math.round(width * dpr);
  canvas.height = Math.round(height * dpr);
  context.setTransform(dpr, 0, 0, dpr, 0, 0);
  context.lineWidth = 1;
  context.strokeStyle = "#244049";
  context.beginPath();
  for (let x = width / 2 % 30; x <= width; x += 30) {
    context.moveTo(x, 0);
    context.lineTo(x, height);
  }
  for (let y = height / 2 % 30; y <= height; y += 30) {
    context.moveTo(0, y);
    context.lineTo(width, y);
  }
  context.stroke();
  if (!points.length) return;

  const xs = points.map(([x]) => x);
  const ys = points.map(([, y]) => y);
  const bounds = [Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)];
  const scale = Math.min((width - 48) / Math.max(0.8, bounds[1] - bounds[0]),
    (height - 48) / Math.max(0.8, bounds[3] - bounds[2]));
  const projected = points.map(([x, y]) => [
    width / 2 + (x - (bounds[0] + bounds[1]) / 2) * scale,
    height / 2 - (y - (bounds[2] + bounds[3]) / 2) * scale,
  ]);
  context.beginPath();
  context.moveTo(...projected[0]);
  for (const point of projected.slice(1)) context.lineTo(...point);
  context.strokeStyle = "#8de6cf";
  context.lineWidth = 3;
  context.lineJoin = "round";
  context.lineCap = "round";
  context.stroke();

  for (const [point, color] of [[projected[0], "#e8bd76"], [projected.at(-1), "#8de6cf"]]) {
    context.beginPath();
    context.arc(...point, 4, 0, Math.PI * 2);
    context.fillStyle = color;
    context.fill();
  }
}
new ResizeObserver(drawTrace).observe(canvas);

function connection(text, connected = false) {
  byId("connection").textContent = text;
  byId("connection").dataset.connected = String(connected);
}

function element(tag, text, className) {
  const node = document.createElement(tag);
  if (text) node.textContent = text;
  if (className) node.className = className;
  return node;
}

function renderHistory(events) {
  const newest = events[0] ? `${events[0].time}:${events[0].id}` : undefined;
  if (historyInitialized && historyId === newest && byId("history").children.length) return;
  const isNewEvent = historyInitialized && newest !== undefined && newest !== historyId;
  historyInitialized = true;
  historyId = newest;
  if (isNewEvent && events[0]) {
    handlePracticeEvent(events[0]);
    playSpellSound(events[0].spell, { live: true });
  }
  const items = events.map((event) => {
    const item = element("li");
    const score = event.score === null ? "" : ` · score ${event.score}`;
    const time = element("time", new Date(event.time).toLocaleTimeString());
    time.dateTime = event.time;
    item.append(element("strong", event.spell), element("span", event.source + score), time);
    return item;
  });
  byId("history").replaceChildren(...(items.length ? items : [element("li", "No events yet")]));
}

const stream = new EventSource("/events");
stream.onerror = () => connection("Reconnecting to server");
stream.onmessage = ({ data }) => {
  const state = JSON.parse(data);
  if (state.usb === "offline") connection("C6 USB disconnected");
  else if (state.usb === "silent") connection("Waiting for C6 telemetry");
  else if (state.wand === "connected") connection("C6 and wand connected", true);
  else connection("C6 scanning for wand");

  const label = state.result === "matched" ? state.spell : styles[state.result];
  byId("capture-state").textContent = state.wand !== "connected" ? "Waiting for wand" : state.result === "recording" ? "Recording" : "Ready";
  if (byId("last-result").textContent !== label) byId("last-result").textContent = label;
  points = state.points;
  byId("plot-empty").hidden = points.length > 0;
  const count = state.samples ? `${state.samples} motion samples` : `${points.length} trace points`;
  byId("samples").textContent = count;

  const pads = [...byId("grip").querySelectorAll("i")];
  let covered = 0;
  pads.forEach((pad, index) => {
    const active = Boolean(state.grip & (1 << index));
    pad.classList.toggle("active", active);
    covered += Number(active);
  });
  byId("grip").setAttribute("aria-label", `Grip sensors: ${covered} of 4`);
  renderHistory(state.history);
  drawTrace();
};

let catalog = [];
const coverage = new Map();
let focusOrder = [];
let activePractice = "Protego";
const landedPractice = new Set();
let practiceFeedback = { text: "Ready to practice", state: "ready" };
let page = 0;
const pageSize = 14;

function selectPractice(name, scrollToLive = false) {
  activePractice = name;
  practiceFeedback = { text: "Ready to practice", state: "ready" };
  renderPractice();
  if (scrollToLive) {
    byId("live").scrollIntoView({ behavior: "smooth", block: "start" });
  }
}

function handlePracticeEvent(event) {
  if (!event?.spell || event.spell === "No match") return;
  const matched = event.spell.toLowerCase();
  const matchedFocus = focusOrder.find((name) => name.toLowerCase() === matched);
  if (matchedFocus) landedPractice.add(matchedFocus);
  if (matched === activePractice.toLowerCase()) {
    practiceFeedback = { text: `Matched ${activePractice}!`, state: "matched" };
  } else {
    practiceFeedback = { text: `Recognized as ${event.spell}`, state: "other" };
  }
  renderPractice();
}

function renderPractice() {
  if (!catalog.length) return;
  const byName = new Map(catalog.map((spell) => [spell.name, spell]));
  const list = focusOrder.length ? focusOrder : catalog.slice(0, 14).map((s) => s.name);
  if (!byName.has(activePractice) && list.length) activePractice = list[0];
  const current = byName.get(activePractice);
  if (!current) return;

  byId("practice-name").textContent = current.name;
  byId("practice-meaning").textContent = current.meaning;
  const practiceSwatch = byId("practice-swatch");
  if (practiceSwatch) {
    const color = current.color || "#48E5B5";
    practiceSwatch.style.setProperty("--swatch-color", color);
    practiceSwatch.style.backgroundColor = color;
    practiceSwatch.title = `Wand tip LED: ${color}`;
    practiceSwatch.setAttribute("aria-label", `${current.name} wand tip LED color ${color}`);
  }
  const practicePlay = byId("practice-play");
  if (practicePlay) {
    practicePlay.dataset.spellSlug = slugify(current.name);
    practicePlay.setAttribute("aria-label", `Play ${current.name} sound`);
    practicePlay.title = `Play ${current.name}`;
    syncPlayButtons();
  }
  const badge = byId("practice-badge");
  badge.textContent = practiceFeedback.text;
  badge.dataset.state = practiceFeedback.state;

  const art = byId("practice-art");
  if (current.image) {
    const image = element("img");
    image.src = `/${current.image}`;
    image.alt = `${current.name} gesture illustration`;
    art.replaceChildren(image);
  } else {
    art.textContent = "Illustration unavailable";
  }

  byId("practice-progress").textContent = landedPractice.size
    ? `${landedPractice.size} of ${list.length} practice spells landed this session.`
    : `Pick any of the ${list.length} focus spells to keep its gesture guide beside your live cast.`;

  const pills = list.map((name) => {
    const button = element("button", null, "practice-pill");
    button.type = "button";
    const spell = byName.get(name);
    if (spell?.color) {
      const dot = createColorSwatch(spell, "spell-swatch-sm");
      dot.removeAttribute("role");
      dot.removeAttribute("aria-label");
      dot.setAttribute("aria-hidden", "true");
      button.append(dot);
    }
    button.append(document.createTextNode(name));
    button.classList.toggle("active", name === activePractice);
    button.classList.toggle("landed", landedPractice.has(name));
    button.setAttribute("aria-pressed", String(name === activePractice));
    button.addEventListener("click", () => selectPractice(name));
    return button;
  });
  byId("practice-pills").replaceChildren(...pills);
}

byId("practice-next").addEventListener("click", () => {
  if (!focusOrder.length) return;
  const index = focusOrder.indexOf(activePractice);
  const nextName = focusOrder[(index + 1) % focusOrder.length];
  selectPractice(nextName);
});

byId("practice-play").addEventListener("click", () => {
  playSpellSound(activePractice, { toggle: true });
});

function spellCard(spell) {
  const support = coverage.get(spell.name);
  const isFocus = Boolean(support?.focus_spell);
  const card = element("article", null, isFocus ? "spell-card focus-card" : "spell-card");
  const art = element("figure");
  if (spell.image) {
    const image = element("img");
    image.loading = "lazy";
    image.src = `/${spell.image}`;
    image.alt = `${spell.name} gesture illustration`;
    art.append(image);
  } else {
    art.append("Illustration unavailable");
  }
  const detail = element("div", null, "detail");
  const titleRow = element("div", null, "card-title-row");
  const titleGroup = element("div", null, "card-title-group");
  if (spell.color) titleGroup.append(createColorSwatch(spell));
  titleGroup.append(element("h3", spell.name));
  titleRow.append(titleGroup, createPlayButton(spell.name));
  detail.append(titleRow);
  const badges = element("div", null, "badges");
  if (isFocus) badges.append(element("span", "Practice spell", "focus-tag"));
  if (spell.kind === "builtin") badges.append(element("span", "Built-in wand reference", "kind"));
  if (spell.kind === "gallery") badges.append(element("span", "Gallery reference", "kind"));
  if (badges.children.length) detail.append(badges);
  if (support) detail.append(element("p", support.status, "coverage-status"));
  detail.append(element("p", spell.meaning));
  const actions = element("div", null, "card-actions");
  const links = element("div");
  for (const source of spell.sources) {
    const link = element("a", source.label);
    link.href = source.url;
    link.rel = "noopener";
    link.target = "_blank";
    links.append(link);
  }
  actions.append(links);
  if (spell.image) {
    const practiceBtn = element("button", "Practice", "practice-btn");
    practiceBtn.type = "button";
    practiceBtn.addEventListener("click", () => selectPractice(spell.name, true));
    actions.append(practiceBtn);
  }
  detail.append(actions);
  card.append(art, detail);
  return card;
}

function renderSpells() {
  const query = byId("search").value.trim().toLowerCase();
  const filter = byId("filter").value;
  let filtered = catalog.filter((spell) => {
    if (!`${spell.name} ${spell.meaning}`.toLowerCase().includes(query)) return false;
    const support = coverage.get(spell.name);
    if (filter === "focus") return Boolean(support?.focus_spell);
    if (filter === "builtin") return spell.kind === "builtin";
    if (filter === "with-art") return Boolean(spell.image);
    if (filter === "missing-art") return !spell.image;
    if (filter === "observed") return Boolean(support?.prior_baseline_observation);
    if (filter === "templates") return Boolean(support?.focus_template || support?.segment_template || support?.optional_sample_template);
    if (filter === "needs-samples") return Boolean(support?.status.startsWith("Needs"));
    return true;
  });
  if (filter === "focus" && focusOrder.length) {
    const order = new Map(focusOrder.map((name, i) => [name, i]));
    filtered = [...filtered].sort((a, b) => (order.get(a.name) ?? 999) - (order.get(b.name) ?? 999));
  }
  const total = Math.ceil(filtered.length / pageSize);
  const visible = filtered.slice(page * pageSize, (page + 1) * pageSize);
  byId("spell-grid").replaceChildren(...(visible.length ? visible.map(spellCard) : [element("p", "No spells match.")]));
  byId("spell-count").textContent = `${filtered.length} spells`;
  byId("pages").hidden = total <= 1;
  byId("previous").disabled = page === 0;
  byId("next").disabled = page + 1 >= total;
  byId("page-number").textContent = `Page ${page + 1} of ${total}`;
}

byId("search").addEventListener("input", () => { page = 0; renderSpells(); });
byId("filter").addEventListener("change", () => { page = 0; renderSpells(); });
document.querySelector(".filters").addEventListener("submit", (event) => event.preventDefault());
for (const [button, direction] of [["previous", -1], ["next", 1]]) {
  byId(button).addEventListener("click", () => {
    page += direction;
    renderSpells();
    byId("spell-grid").scrollIntoView({ block: "start" });
  });
}

try {
  const response = await fetch("/audio/manifest.json");
  if (response.ok) {
    const manifest = await response.json();
    for (const [slug, url] of Object.entries(manifest)) {
      audioManifest.set(slug, url);
    }
  }
} catch {
  // Fallback to Web Speech API + Web Audio chime when manifest is unavailable.
}

try {
  const response = await fetch("/spells.json?v=6", { cache: "no-cache" });
  if (!response.ok) throw new Error("Spell catalog request failed");
  catalog = await response.json();
  renderPractice();
  renderSpells();
} catch {
  byId("spell-count").textContent = "Spellbook unavailable";
}

try {
  const response = await fetch("/coverage.json", { cache: "no-cache" });
  if (!response.ok) throw new Error("Coverage request failed");
  const report = await response.json();
  focusOrder = report.focus_spells || [];
  for (const row of report.spells) coverage.set(row.name, row);
  const focusCount = report.spells.filter((row) => row.focus_template).length;
  const observed = report.spells.filter((row) => row.prior_baseline_observation).length;
  const templates = report.spells.filter((row) => row.segment_template || row.focus_template).length;
  byId("coverage-summary").textContent = `${focusCount} C6 focus practice spells · ${observed} observed on hardware · ${templates} total templates · ${report.total} catalog entries`;
  if (catalog.length) {
    renderPractice();
    renderSpells();
  }
} catch {
  byId("coverage-summary").textContent = "Recognition coverage unavailable";
  byId("filter").value = "all";
  for (const value of ["focus", "observed", "templates", "needs-samples"]) {
    byId("filter").querySelector(`[value="${value}"]`).disabled = true;
  }
  if (catalog.length) renderSpells();
}
