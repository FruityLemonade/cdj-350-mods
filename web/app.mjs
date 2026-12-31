import stock from "./stock.mjs";

const get = (id) => document.getElementById(id);
const steps = [...document.querySelectorAll(".step")];
const builds = get("builds");
const dropzone = get("dropzone");
const picker = get("firmware");
const pick = get("pick");
const build = get("build");
const download = get("download");
const cheatSheet = get("cheatsheet");
const cheatSheetContent = get("cheatsheet-content");
const cheatSheetPrint = get("cheatsheet-print");
const cheatSheetDownload = get("cheatsheet-download");

const LABEL_OFFSET = 0x60000; // "CDJ-350", then the version at +0x10
const STEP_CHOOSE = 1, STEP_FILE = 2, STEP_PATCH = 3, STEP_INSTALL = 4;

let input = null;
let busy = false;
let fileAttempt = 0;
let downloadUrl = null;
let cheatSheetUrl = null;
let displayedPatchCount = -1;
let chosen = stock.builds[0];

function el(tag, className, ...children) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  node.append(...children);
  return node;
}

// ---- Page content from patcher.py

const inBuild = (feature, build) => feature.builds.includes(build.id);

function buildCard(option, index) {
  const radio = el("input");
  Object.assign(radio, { type: "radio", name: "build", id: `build-${option.id}`, value: option.id, checked: index === 0 });
  const list = el("ul");
  const base = stock.builds[index - 1];
  if (base) list.append(el("li", "all", `Everything in the ${base.title.toLowerCase()}`));
  const fresh = stock.features.filter((feature) => feature.card && inBuild(feature, option) && !(base && inBuild(feature, base)));
  for (const line of new Set(fresh.map((feature) => feature.card))) list.append(el("li", "", line));
  const card = el("label", "build", el("strong", "", `${option.title} `, el("span", "version", `(${option.version})`)), radio,
    el("span", "badge", option.badge), el("p", "", option.description), list);
  card.dataset.build = option.id;
  return card;
}

function featureRow(feature) {
  const name = el("th", "", el("strong", "", feature.name), el("span", "", feature.what));
  name.scope = "row";
  if (feature.emulatorOnly) name.append(el("span", "emu", "Only run in the emulator so far"));
  if (feature.danger) name.append(el("span", "emu danger", feature.danger));
  if (feature.note) name.append(el("span", "emu", feature.note));
  const cells = stock.builds.map((option) => {
    const has = inBuild(feature, option);
    const cell = el("td", has ? "has" : "has no", has ? "✓ Yes" : "No");
    cell.dataset.label = shortTitle(option);
    return cell;
  });
  return el("tr", "", name, ...cells);
}

function shortTitle(option) {
  return option.title.replace(/ build$/, "");
}

function featureGroup([title, features]) {
  const columns = el("colgroup", "", el("col"), ...stock.builds.map(() => el("col", "has")));
  const heads = ["Feature", ...stock.builds.map(shortTitle)].map((text) => {
    const head = el("th", "", text);
    head.scope = "col";
    return head;
  });
  const table = el("table", "", columns, el("thead", "", el("tr", "", ...heads)),
    el("tbody", "", ...features.map(featureRow)));
  table.setAttribute("aria-label", title);
  return el("div", "group", el("h3", "", title), table);
}

builds.append(...stock.builds.map(buildCard));
const groups = new Map();
for (const feature of stock.features) groups.set(feature.group, [...(groups.get(feature.group) ?? []), feature]);
get("feature-groups").append(...[...groups].map(featureGroup));

// ---- Steps

function show(current, focus = true) {
  for (const step of steps) {
    const number = Number(step.dataset.step);
    const state = number === current ? "active" : number < current ? "done" : "todo";
    step.dataset.state = state;
    step.querySelector(".step-body").hidden = state !== "active";
    if (state === "active") step.setAttribute("aria-current", "step");
    else step.removeAttribute("aria-current");
    const change = step.querySelector(".change");
    if (change) change.hidden = state !== "done";
  }
  get("summary-1").textContent = current > STEP_CHOOSE ? `${chosen.title} ${chosen.version}` : "";
  get("summary-2").textContent = current > STEP_FILE ? `CDJ-350 v${stock.stockVersion}, verified` : "";
  get("summary-3").textContent = current > STEP_PATCH ? "Patched and verified" : "";
  get("to-patch").hidden = !input;
  if (current === STEP_PATCH) preparePatch();
  if (focus) {
    const step = steps[current - 1];
    step.querySelector("h3").focus({ preventScroll: true });
    step.scrollIntoView({ block: "start" });
  }
}

function resetDownload() {
  if (downloadUrl) URL.revokeObjectURL(downloadUrl);
  downloadUrl = null;
  download.removeAttribute("href");
  if (cheatSheetUrl) URL.revokeObjectURL(cheatSheetUrl);
  cheatSheetUrl = null;
  cheatSheetDownload.removeAttribute("href");
  cheatSheetDownload.removeAttribute("download");
  cheatSheetContent.replaceChildren();
  cheatSheet.hidden = true;
}

function preparePatch() {
  const untested = stock.features.filter((feature) => feature.emulatorOnly && inBuild(feature, chosen));
  get("patch-intro").textContent = `The page adds the ${chosen.title.toLowerCase()} mods to your firmware, then checks the result.`;
  const dangers = stock.features.filter((feature) => feature.danger && inBuild(feature, chosen));
  get("risk").textContent = dangers.map((feature) => `${feature.name}: ${feature.danger}. `).join("") + (untested.length
    ? `Only run in the emulator so far, never on a real deck: ${untested.map((feature) => feature.name).join(", ")}. `
    : "") + "The main risk is a crash during playback. If anything goes wrong, you can install Pioneer's original update again. Overall, the risk is similar to any firmware update.";
  get("risk").classList.toggle("calm", !dangers.length && !untested.length);
  get("progress").hidden = true;
  setStatus("");
}

for (const step of steps) {
  step.querySelector(".change")?.addEventListener("click", () => {
    if (busy) return;
    resetDownload();
    show(Number(step.dataset.step));
  });
}
builds.addEventListener("change", () => {
  const id = builds.querySelector("input:checked").value;
  chosen = stock.builds.find((option) => option.id === id);
});
get("to-file").addEventListener("click", () => show(input ? STEP_PATCH : STEP_FILE));
get("to-patch").addEventListener("click", () => show(STEP_PATCH));

// ---- Step 2: the original firmware

// Says what a file that isn't the original update is, as far as its bytes tell.
function explainMismatch(bytes) {
  const wanted = `You need Pioneer's original CDJ-350 v${stock.stockVersion} file, C350MAIN.UPD.`;
  if (bytes[0] === 0x50 && bytes[1] === 0x4b) return "This is the ZIP file. Unzip it first, then add the C350MAIN.UPD inside.";
  const text = (start, length) => String.fromCharCode(...bytes.subarray(start, start + length)).replace(/\0.*$/s, "");
  const found = text(LABEL_OFFSET + 0x10, 4);
  if (!text(LABEL_OFFSET, 16).includes("CDJ-350") || !/^\d\.\d\d$/.test(found)) return `This isn't a CDJ-350 update. ${wanted}`;
  if (found.startsWith("0") || found >= stock.stockVersion) return `This file has already been patched or changed. ${wanted}`;
  return `This file is v${found}. ${wanted}`;
}

async function chooseFile(file) {
  if (!file || busy) return;
  const attempt = ++fileAttempt;
  const error = get("file-error");
  input = null;
  resetDownload();
  error.hidden = true;
  dropzone.dataset.ready = "false";
  get("to-patch").hidden = true;
  get("file-title").textContent = file.name;
  get("file-detail").textContent = "Checking the file…";
  try {
    if (file.size > 0x4000000) throw new Error("This file is too big to be a CDJ-350 update.");
    const buffer = await file.arrayBuffer();
    const hash = await crypto.subtle.digest("SHA-256", buffer);
    const fingerprint = Array.from(new Uint8Array(hash), (byte) => byte.toString(16).padStart(2, "0")).join("");
    if (attempt !== fileAttempt) return;
    if (fingerprint !== stock.stockHash) throw new Error(explainMismatch(new Uint8Array(buffer)));
    input = buffer;
    dropzone.dataset.ready = "true";
    get("file-detail").textContent = `Original v${stock.stockVersion} firmware, verified`;
    pick.textContent = "Choose another file";
    show(STEP_PATCH);
  } catch (failure) {
    if (attempt !== fileAttempt) return;
    get("file-title").textContent = "Drop C350MAIN.UPD here";
    get("file-detail").textContent = "or choose it from your computer";
    pick.textContent = "Choose file";
    error.textContent = failure.message;
    error.hidden = false;
  }
}

pick.addEventListener("click", () => picker.click());
picker.addEventListener("change", () => {
  chooseFile(picker.files[0]);
  picker.value = "";
});
// A file dropped beside the box must not replace the page.
for (const type of ["dragover", "drop"]) window.addEventListener(type, (event) => event.preventDefault());
dropzone.addEventListener("dragover", () => dropzone.classList.add("dragging"));
dropzone.addEventListener("dragleave", (event) => {
  if (!dropzone.contains(event.relatedTarget)) dropzone.classList.remove("dragging");
});
dropzone.addEventListener("drop", (event) => {
  dropzone.classList.remove("dragging");
  chooseFile(event.dataTransfer.files[0]);
});

// ---- Step 3: patch

function setStatus(message, tone = "") {
  get("status").textContent = message;
  get("status").dataset.tone = tone;
}

function setBusy(value) {
  busy = value;
  build.disabled = value;
  build.textContent = value ? "Patching…" : "Patch firmware";
  for (const change of document.querySelectorAll(".change")) change.disabled = value;
}

build.addEventListener("click", () => {
  if (!input || busy) return;
  const bars = [...get("progress").children];
  let phase = -1;
  let worker;

  function advance() {
    phase += 1;
    bars.forEach((bar, index) => { bar.className = index < phase ? "on" : index === phase ? "now" : ""; });
  }
  function fail(message) {
    worker?.terminate();
    setBusy(false);
    get("progress").hidden = true;
    setStatus(message, "error");
  }
  function finish(output) {
    worker.terminate();
    setBusy(false);
    downloadUrl = URL.createObjectURL(new Blob([output], { type: "application/octet-stream" }));
    download.href = downloadUrl;
    get("ready").textContent = `Your ${chosen.title.toLowerCase()} ${chosen.version} is ready.`;
    get("version-check").textContent = chosen.versionLine;
    renderCheatSheet(chosen);
    show(STEP_INSTALL);
    void updatePatchCount("POST");
  }

  setBusy(true);
  get("progress").hidden = false;
  bars.forEach((bar) => { bar.className = ""; });
  setStatus("Starting…");
  try {
    worker = new Worker(new URL("./worker.mjs", import.meta.url), { type: "module" });
    worker.addEventListener("message", ({ data }) => {
      if (data.type === "progress") {
        advance();
        setStatus(data.message);
      } else if (data.type === "done") {
        finish(data.output);
      } else if (data.type === "error") {
        fail(data.message);
      }
    });
    worker.addEventListener("error", () => fail("Could not start the patching engine. Reload the page and try again."));
    const copy = input.slice(0);
    worker.postMessage({ input: copy, build: chosen.id }, [copy]);
  } catch {
    fail("Could not start the patching engine. Reload the page and try again.");
  }
});

// ---- Step 4: button cheat sheet, drawn like the deck: its display as the header,
// its keys on the black panel, UTILITY below

const TRIDENT = "M1 6a1.6 1.6 0 1 1 3.1.5h2.2L8.6 9h2v1H8.1L5 6.9l-.8-.3zM4.1 5.5h1.1L7.6 2.700h2.500V2h1.800v2h-1.800v-.6H8L6.300 5.500H13V4.300L16 6l-3 1.700V6.500H4z";
const LAPTOP = "M3 1h10v7H3zm1 1v5h8V2zM2 9h12l2 2H0z";

// The keys the sheet uses. "shape" is the drawing in style.css, "face" is printed
// on the key and "label" next to it, as on the deck.
const KEYS = {
  lock: { shape: "square light", face: "BPM LOCK" },
  usb: { shape: "square lamp", icon: TRIDENT, say: "USB" },
  pc: { shape: "square lamp", icon: LAPTOP, say: "PC" },
  usbStop: { shape: "square lamp red", face: "USB STOP" },
  loopIn: { shape: "round dot", label: "IN/CUE" },
  loopOut: { shape: "round dot", label: "OUT" },
  divideMinus: { shape: "round", label: "DIVIDE −", say: "LOOP DIVIDE minus" },
  dividePlus: { shape: "round", label: "DIVIDE +", say: "LOOP DIVIDE plus" },
  searchBack: { shape: "round", label: "SEARCH", icon: "M8 1v10L1 6zM15 1v10L8 6z", say: "SEARCH back" },
  searchNext: { shape: "round", label: "SEARCH", icon: "M8 1v10l7-5zM1 1v10l7-5z", say: "SEARCH forward" },
  range: { shape: "round small", label: "TEMPO RANGE" },
  masterTempo: { shape: "round small dot red", label: "MASTER TEMPO" },
  display: { shape: "round small", label: "DISPLAY/UTILITY" },
  back: { shape: "round small", label: "BACK" },
  knob: { shape: "round knob", label: "SELECT", say: "rotary selector" },
};

// Rows are [keys, what it does, details]. In the keys, "+" is hold the first and
// press the next, ">" is one after the other, "/" is either one. Other words are
// printed as they are.
function cheatSheetGroups(option) {
  const pages = ["knob", "Change what's under the title", "Title and artist, BPM and key, rating, phase meter."];
  const zoom = ["knob", "Zoom the waveform", "Turn on past the phase meter: 2.6, 5 or 10 seconds."];
  const loops = ["loopIn > loopOut", "Set a loop on the beat", "On tracks analysed in rekordbox. CUE while paused snaps too."];
  const resize = ["divideMinus / dividePlus", "Halve or double the loop", "While a loop plays on USB."];
  if (option.id === "standard") return [["Display", [pages, zoom]], ["Loops", [loops, resize]]];
  return [
    ["Display and tempo", [
      pages,
      zoom,
      ["range", "Wider tempo range", "Steps through ±6%, ±10%, ±16% and WIDE (±100%) on USB."],
    ]],
    ["USBdjLink", [
      ["usb + pc", "Show the computer's drives", "Press both again to leave. BACK at the top menu returns to the drives."],
      ["lock + range", "Beat Sync on or off", "Stays on for the next track. Nudge the jog to match only the tempo."],
      ["knob", "Compare both waveforms", "One turn past the phase meter. The other deck is on top."],
      ["lock + masterTempo", "Make this deck the master", "While it plays. On the master, it passes the role on."],
      ["Hold usbStop 1.5\u00a0s", "Eject a drive", "If the bridge supports it (Linux)."],
    ]],
    ["Loops", [
      loops,
      resize,
      ["lock + loopIn", "Quantize on or off", "Isn't saved. QUANTIZE has to be ON in UTILITY."],
    ]],
    ["Beat Jump and cue points", [
      ["lock + searchBack / searchNext", "Jump back or ahead", "In a loop, the whole loop moves."],
      ["lock + divideMinus / dividePlus", "Set the jump size", "1 to 32 beats."],
      ["lock + knob", "Play from a cue point", "Turn to pick a rekordbox cue, push to play from it."],
    ]],
  ];
}

function cheatSheetUtility(option) {
  return {
    choices: [
      ["QUANTIZE", "ON or OFF", "Loops and cues on the beat."],
      ["Q SIZE", "1, 1/2 or 1/4 beat", "Needs QUANTIZE."],
      ...(option.id === "experimental" ? [["JUMP SIZE", "1 to 32 beats", "4 after switching on."]] : []),
      ["SORT", "DEFAULT, BPM or KEY", "For the USB track lists."],
    ],
    note: option.id === "experimental" ? "JUMP SIZE isn't saved, the others are." : "All of them are saved.",
  };
}

function svg(tag, attributes, ...children) {
  const node = document.createElementNS("http://www.w3.org/2000/svg", tag);
  for (const [name, value] of Object.entries(attributes)) node.setAttribute(name, value);
  node.append(...children);
  return node;
}

function drawKey({ shape, face = "", label = "", icon, say }) {
  const cap = el("span", `cs-cap ${shape}`, face);
  if (icon) cap.append(svg("svg", { viewBox: "0 0 16 12", "aria-hidden": "true" }, svg("path", { d: icon })));
  const key = el("span", "cs-key", ...(label ? [el("span", "cs-label", label)] : []), cap);
  if (!say) return [key];
  key.setAttribute("aria-hidden", "true");
  return [key, el("span", "sr", say)];
}

function drawKeys(combination) {
  const joints = { "+": ["+", "and"], ">": ["›", "then"], "/": ["", "or"] };
  return combination.split(" ").flatMap((word) => {
    if (KEYS[word]) return drawKey(KEYS[word]);
    if (!joints[word]) return [el("span", "cs-word", word)];
    const [sign, say] = joints[word];
    const joint = el("span", "cs-joint", sign);
    joint.setAttribute("aria-hidden", "true");
    return [...(sign ? [joint] : []), el("span", "sr", ` ${say} `)];
  });
}

// The deck's 5 × 7 dot letters, one byte per column, top dot first.
const DOTS = Object.fromEntries(`A7E1111117E B7F49494936 C3E41414122 D7F4141221C E7F49494941 F7F09090901 G3E4149497A
H7F0808087F I00417F4100 J2040413F01 K7F08142241 L7F40404040 M7F020C027F N7F0408107F O3E4141413E P7F09090906 Q3E4151215E
R7F09192946 S4649494931 T01017F0101 U3F4040403F V1F2040201F W3F4038403F X6314081463 Y0708700807 Z6151494543 03E5149453E
100427F4000 24261514946 32141454B31 41814127F10 52745454539 63C4A494930 70171090503 83649494936 9064949291E .0060600000`
  .split(/\s+/).map((glyph) => [glyph[0], glyph.slice(1).match(/../g).map((byte) => parseInt(byte, 16))]));

// The deck's two rows of 13 letters, with the red track bar and the BPM box, which
// shows the build's number.
function drawDisplay(title, build, version) {
  const cells = (list) => list.map(([x, y]) => `M${x + .08} ${y + .08}h.84v.84h-.84z`).join("");
  const lit = [], dim = [];
  const write = (text, letters, x, y) => [...text.toUpperCase().padEnd(letters)].forEach((letter, index) => {
    for (let dx = 0; dx < 5; dx++) for (let dy = 0; dy < 7; dy++) {
      ((DOTS[letter]?.[dx] ?? 0) >> dy & 1 ? lit : dim).push([x + index * 6 + dx, y + dy]);
    }
  });
  write(title, 13, 0, 6);
  write(build, 13, 0, 15);
  write(version, 4, 86, 10);
  const bar = Array.from({ length: 26 }, (_, index) => `M${index * 3} 0h2.200v3h-2.200z`).join("");
  return svg("svg", { class: "cs-dots", viewBox: "0 0 114 23", "aria-hidden": "true" },
    svg("path", { class: "cs-red", d: bar }),
    svg("path", { class: "cs-dim", d: cells(dim) }),
    svg("path", { class: "cs-lit", d: cells(lit) }),
    svg("path", { class: "cs-lit", d: "M82 5.500h31.500v16.500h-31.500zm.6.600v15.300h30.300v-15.300z", "fill-rule": "evenodd" }));
}

function drawCheatSheet(option) {
  const utility = cheatSheetUtility(option);
  const row = ([keys, name, details]) => el("div", KEYS[keys] ? "cs-row single" : "cs-row", el("dt", "", ...drawKeys(keys)),
    el("dd", "", el("strong", "", name), ...(details ? [` ${details}`] : [])));
  return [
    el("div", "cs-glass cs-display", drawDisplay("Cheat sheet", option.id, option.version),
      el("p", "sr", `${option.title} ${option.version}`)),
    el("div", "cs-groups", ...cheatSheetGroups(option).map(([title, rows]) =>
      el("div", "cs-group", el("h5", "", title), el("dl", "", ...rows.map(row))))),
    el("div", "cs-glass cs-utility",
      el("div", "cs-open", el("h5", "", "UTILITY menu"),
        el("p", "", el("span", "cs-word", "Hold"), ...drawKeys("display > knob"),
          el("span", "cs-how", "Turn past the version and press to change."))),
      el("dl", "",
        ...utility.choices.map(([name, values, needs]) =>
          el("div", "", el("dt", "cs-item", name), el("dd", "", el("strong", "", values), ` ${needs}`)))),
      el("p", "cs-note", utility.note)),
  ];
}

// The sheet as one file: the same drawing, with the rules of style.css it needs.
function cheatSheetFile(option) {
  const wanted = /\.cs-|\.sr\b|:root|^\*/;
  const rules = (list) => [...list].map((rule) => {
    if (rule.selectorText) return wanted.test(rule.selectorText) ? rule.cssText : "";
    if (!rule.media) return "";
    const inner = rules(rule.cssRules);
    return inner && `@media ${rule.media.mediaText} {\n${inner}\n}`;
  }).filter(Boolean).join("\n");
  const css = [...document.styleSheets].map((sheet) => rules(sheet.cssRules)).join("\n");
  const title = `CDJ-350 button cheat sheet, ${option.title.toLowerCase()} ${option.version}`;
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${title}</title>
<style>
${css}
body { max-width: 860px; margin: 0 auto; padding: 16px; background: #fff; }
@media print { @page { margin: 9mm; } body { max-width: none; padding: 0; } }
</style>
</head>
<body>
<h1 class="sr">${title}</h1>
<div class="cs-sheet">${cheatSheetContent.innerHTML}</div>
</body>
</html>
`;
}

function renderCheatSheet(option) {
  if (cheatSheetUrl) URL.revokeObjectURL(cheatSheetUrl);
  cheatSheetContent.replaceChildren(...drawCheatSheet(option));
  cheatSheetUrl = URL.createObjectURL(new Blob([cheatSheetFile(option)], { type: "text/html;charset=utf-8" }));
  cheatSheetDownload.href = cheatSheetUrl;
  cheatSheetDownload.download = `cdj-350-${option.id}-${option.version}-cheatsheet.html`;
  cheatSheet.hidden = false;
}

cheatSheetPrint.addEventListener("click", () => window.print());

// ---- Total of patched firmwares, both patchers combined

// The CDJ-850 patcher's counter: only read here, never raised.
const OTHER_COUNTER_URL = "https://cdj850-patch-counter.cdj850-patcher.workers.dev/patches";

async function fetchCount(url, method) {
  const response = await fetch(url, {
    method,
    credentials: "omit",
    referrerPolicy: "no-referrer",
    keepalive: method === "POST",
  });
  const { count } = response.ok ? await response.json() : {};
  if (!Number.isSafeInteger(count)) throw new Error("No count");
  return count;
}

async function updatePatchCount(method) {
  if (!stock.counterUrl) return;
  try {
    // Without both numbers there is no combined total to show.
    const counts = await Promise.all([fetchCount(stock.counterUrl, method), fetchCount(OTHER_COUNTER_URL, "GET")]);
    const total = counts[0] + counts[1];
    if (total <= displayedPatchCount) return;
    displayedPatchCount = total;
    get("patch-total").textContent = total.toLocaleString("en");
    get("patch-unit").textContent = "combined CDJ-350 and CDJ-850 firmwares patched";
    get("patch-count").hidden = false;
  } catch {
    // The counter is independent of the firmware download.
  }
}

show(STEP_CHOOSE, false);
void updatePatchCount("GET");
