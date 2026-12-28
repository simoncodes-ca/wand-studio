const byId = (id) => document.getElementById(id);

const canvas = byId("trace");
const context = canvas.getContext("2d");
let points = [];
let historyId;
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
  if (historyId === newest && byId("history").children.length) return;
  historyId = newest;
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
let page = 0;
const pageSize = 12;

function spellCard(spell) {
  const card = element("article", null, "spell-card");
  const art = element("figure", null, spell.kind === "builtin" ? "builtin" : "");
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
  detail.append(element("h3", spell.name));
  if (spell.kind === "builtin") detail.append(element("span", "Built-in wand reference", "kind"));
  if (spell.kind === "gallery") detail.append(element("span", "Gallery reference", "kind"));
  const support = coverage.get(spell.name);
  if (support) detail.append(element("p", support.status, "coverage-status"));
  detail.append(element("p", spell.meaning));
  for (const source of spell.sources) {
    const link = element("a", source.label);
    link.href = source.url;
    link.rel = "noopener";
    link.target = "_blank";
    detail.append(link);
  }
  card.append(art, detail);
  return card;
}

function renderSpells() {
  const query = byId("search").value.trim().toLowerCase();
  const filter = byId("filter").value;
  const filtered = catalog.filter((spell) => {
    if (!`${spell.name} ${spell.meaning}`.toLowerCase().includes(query)) return false;
    if (filter === "builtin") return spell.kind === "builtin";
    if (filter === "with-art") return Boolean(spell.image);
    if (filter === "missing-art") return !spell.image;
    const support = coverage.get(spell.name);
    if (filter === "observed") return Boolean(support?.prior_baseline_observation);
    if (filter === "templates") return Boolean(support?.segment_template || support?.optional_sample_template);
    if (filter === "needs-samples") return Boolean(support?.status.startsWith("Needs"));
    return true;
  });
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
  const response = await fetch("/spells.json");
  if (!response.ok) throw new Error("Spell catalog request failed");
  catalog = await response.json();
  renderSpells();
} catch {
  byId("spell-count").textContent = "Spellbook unavailable";
}

try {
  const response = await fetch("/coverage.json");
  if (!response.ok) throw new Error("Coverage request failed");
  const report = await response.json();
  for (const row of report.spells) coverage.set(row.name, row);
  const observed = report.spells.filter((row) => row.prior_baseline_observation).length;
  const templates = report.spells.filter((row) => row.segment_template).length;
  byId("coverage-summary").textContent = `${observed} spells observed on C6 · ${templates} segment templates · ${report.total} catalog entries`;
  if (catalog.length) renderSpells();
} catch {
  byId("coverage-summary").textContent = "Recognition coverage unavailable";
  for (const value of ["observed", "templates", "needs-samples"]) {
    byId("filter").querySelector(`[value="${value}"]`).disabled = true;
  }
}
