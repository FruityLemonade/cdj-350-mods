import stock from "./stock.mjs";
import { repackStock, validVersion, verifyStock } from "./firmware.mjs";

const get = (id) => document.getElementById(id);
const picker = get("firmware");
const pick = get("pick");
const dropzone = get("dropzone");
const buildOptions = get("builds");
const buildDetails = get("build-details");
const alwaysOnList = get("always-on-list");
const toggleableList = get("toggleable-list");
const version = get("version");
const build = get("build");
const download = get("download");
const patchCount = get("patch-count");

let input = null;
let checking = false;
let fileAttempt = 0;
let downloadUrl = null;
let activeWorker = null;
let displayedPatchCount = -1;

const buildsById = new Map(stock.builds.map((item) => [item.id, item]));
const selectedBuildId = () => buildOptions.querySelector("input:checked")?.value ?? stock.builds[0]?.id ?? "stable";

for (const [index, option] of stock.builds.entries()) {
  const card = get("build-template").content.cloneNode(true);
  const radio = card.querySelector("input");
  radio.value = option.id;
  radio.checked = index === 0;
  card.querySelector(".build-title strong").textContent = option.title;
  const badge = card.querySelector(".badge");
  badge.textContent = option.badge;
  badge.dataset.kind = option.id;
  card.querySelector(".build-desc").textContent = option.description;
  get("build-options").append(card);
}

function renderFeatureList(list, items) {
  list.replaceChildren();
  for (const label of items) {
    const li = document.createElement("li");
    li.textContent = label;
    list.append(li);
  }
}

function status(message, tone = "") {
  get("status").textContent = message;
  get("status").dataset.tone = tone;
}

async function updatePatchCount(method) {
  if (!stock.counterUrl) return;
  try {
    const response = await fetch(stock.counterUrl, {
      method,
      credentials: "omit",
      referrerPolicy: "no-referrer",
      keepalive: method === "POST",
    });
    if (!response.ok) return;
    const { count } = await response.json();
    if (!Number.isSafeInteger(count) || count <= displayedPatchCount) return;
    displayedPatchCount = count;
    patchCount.textContent = `${count.toLocaleString()} firmware ${count === 1 ? "build" : "builds"} completed`;
    patchCount.hidden = false;
  } catch {
    // The counter is independent of the firmware download.
  }
}

function resetDownload() {
  if (activeWorker) {
    activeWorker.terminate();
    activeWorker = null;
  }
  if (downloadUrl) URL.revokeObjectURL(downloadUrl);
  downloadUrl = null;
  download.removeAttribute("href");
  download.hidden = true;
  build.hidden = false;
}

function renderControls() {
  const buildId = selectedBuildId();
  const chosen = buildsById.get(buildId);
  const isStock = buildId === "stock";
  const badFormat = !validVersion(version.value);
  const sameVersion = !isStock && version.value === stock.stockVersion;
  const invalid = badFormat || sameVersion;
  const versionHelp = get("version-help");
  versionHelp.textContent = isStock
    ? `Enter ${stock.stockVersion} for an exact copy of the original file.`
    : `Choose a version that differs from stock v${stock.stockVersion}.`;
  build.textContent = isStock ? "Repack firmware" : "Patch firmware";
  get("input-summary").textContent = input ? `Verified v${stock.stockVersion}` : checking ? "Verifying…" : "Awaiting file";
  get("build-summary").textContent = chosen ? chosen.title : "—";
  if (chosen && (chosen.alwaysOn.length || chosen.toggleable.length)) {
    renderFeatureList(alwaysOnList, chosen.alwaysOn);
    renderFeatureList(toggleableList, chosen.toggleable);
    buildDetails.hidden = false;
  } else {
    buildDetails.hidden = true;
  }
  version.setAttribute("aria-invalid", String(invalid));
  build.disabled = !input || invalid || activeWorker !== null;
  if (!downloadUrl && !activeWorker) {
    if (badFormat) status("Enter a version like 1.15.", "error");
    else if (sameVersion) status("Choose a different output version for the patched update.", "error");
    else if (!input) status("Choose an original firmware file.");
    else status(isStock ? "Ready to repack stock firmware." : `Ready to build ${chosen.title}.`);
  }
}

async function chooseFile(file) {
  if (!file) return;
  const attempt = ++fileAttempt;
  const title = get("file-title");
  const detail = get("file-detail");
  const error = get("file-error");
  error.hidden = true;
  dropzone.dataset.ready = "false";
  input = null;
  checking = true;
  resetDownload();
  title.textContent = file.name;
  detail.textContent = "Checking the firmware fingerprint…";
  renderControls();

  try {
    if (!file.size || file.size > 0x400000) {
      throw new Error(`This file is the wrong size. Choose the original ${stock.model} v${stock.stockVersion} ${stock.filename}.`);
    }
    const bytes = await file.arrayBuffer();
    await verifyStock(bytes);
    if (attempt !== fileAttempt) return;
    input = bytes;
    dropzone.dataset.ready = "true";
    detail.textContent = `Verified v${stock.stockVersion} · ${(file.size / 1048576).toFixed(2)} MiB`;
    pick.textContent = "Change file";
  } catch (failure) {
    if (attempt !== fileAttempt) return;
    title.textContent = "Drop your update file here";
    detail.textContent = `Original v${stock.stockVersion} update · .UPD`;
    pick.textContent = "Choose file";
    error.textContent = failure.message;
    error.hidden = false;
  } finally {
    if (attempt === fileAttempt) {
      checking = false;
      renderControls();
    }
  }
}

pick.addEventListener("click", () => picker.click());
picker.addEventListener("change", () => {
  chooseFile(picker.files[0]);
  picker.value = "";
});
dropzone.addEventListener("dragover", (event) => {
  if (!event.dataTransfer.types.includes("Files")) return;
  event.preventDefault();
  event.dataTransfer.dropEffect = "copy";
  dropzone.classList.add("dragging");
});
dropzone.addEventListener("dragleave", (event) => {
  if (!dropzone.contains(event.relatedTarget)) dropzone.classList.remove("dragging");
});
dropzone.addEventListener("drop", (event) => {
  event.preventDefault();
  dropzone.classList.remove("dragging");
  chooseFile(event.dataTransfer.files[0]);
});
function optionsChanged() {
  resetDownload();
  renderControls();
}

version.addEventListener("input", optionsChanged);
buildOptions.addEventListener("change", optionsChanged);

function offerDownload(output, label, patched) {
  downloadUrl = URL.createObjectURL(new Blob([output], { type: "application/octet-stream" }));
  download.href = downloadUrl;
  build.hidden = true;
  download.hidden = false;
  status(patched ? `Patched firmware v${label} is ready.` : `Firmware v${label} repacked and verified.`, "success");
  download.focus();
  void updatePatchCount("POST");
}

build.addEventListener("click", () => {
  const label = version.value;
  const buildId = selectedBuildId();
  if (build.disabled || !input) return;
  if (buildId === "stock") {
    offerDownload(repackStock(input, label), label, false);
    return;
  }

  const worker = new Worker(new URL("./worker.mjs", import.meta.url), { type: "module" });
  activeWorker = worker;
  renderControls();
  status("Loading the patching engine…");

  function finish(error, output) {
    if (activeWorker !== worker) return;
    worker.terminate();
    activeWorker = null;
    renderControls();
    if (error) status(error, "error");
    else offerDownload(output, label, true);
  }

  worker.addEventListener("message", ({ data }) => {
    if (activeWorker !== worker) return;
    if (data.type === "progress") status(data.message);
    if (data.type === "done") finish(null, data.output);
    if (data.type === "error") finish(data.message);
  });
  worker.addEventListener("error", () => finish("The patching engine could not load. Try again."));
  worker.postMessage({ input, buildId, version: label });
});

renderControls();
void updatePatchCount("GET");
