// SPDX-FileCopyrightText: 2026 MasterStupid
// SPDX-License-Identifier: Apache-2.0
// Mstupid Web Flasher for Metalio E-Ink 4 Plus (ESP32-S31) using esptool-js v0.8.0 (Apache-2.0).

import { ESPLoader, Transport } from "https://cdn.jsdelivr.net/npm/esptool-js@0.8.0/bundle.js";

const EXPECTED_CHIP = "ESP32-S31";
const EXPECTED_CHIP_ID = 32;
const EXPECTED_PROJECT = "Mstupid_Metalio_S31";

const $ = (id) => document.getElementById(id);

let serialPort = null;
let transport = null;
let espLoader = null;
let connectedChip = "";
let manifestData = null;
let monitorReader = null;
let monitorPort = null;
let monitorActive = false;
let busy = false;

function log(line = "") {
  const el = $("consoleLog");
  el.textContent += (line.endsWith("\n") ? line : line + "\n");
  el.scrollTop = el.scrollHeight;
}

function logRaw(chunk) {
  const el = $("consoleLog");
  el.textContent += chunk;
  el.scrollTop = el.scrollHeight;
}

const espTerminal = {
  clean() {
    $("consoleLog").textContent = "";
  },
  writeLine(data) {
    log(data);
  },
  write(data) {
    logRaw(data);
  },
};

function setPill(el, text, kind = "") {
  el.textContent = text;
  el.className = "pill" + (kind ? " " + kind : "");
}

function formatBytes(n) {
  if (n >= 1048576) return (n / 1048576).toFixed(2) + " MB";
  if (n >= 1024) return (n / 1024).toFixed(1) + " KB";
  return n + " B";
}

async function sha256Hex(bytes) {
  const digest = await crypto.subtle.digest("SHA-256", bytes);
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

function validateS31AppHeader(bytes, expectedVersion = null) {
  if (bytes.byteLength < 288) {
    throw new Error("File ứng dụng quá ngắn (< 288 byte), không phải ảnh ESP hợp lệ.");
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (bytes[0] !== 0xe9) {
    throw new Error("Header ảnh ESP không hợp lệ (magic != 0xE9).");
  }
  const chipId = view.getUint16(12, true);
  if (chipId !== EXPECTED_CHIP_ID) {
    throw new Error(`Ảnh firmware dành cho chip_id=${chipId}, không phải ESP32-S31 (${EXPECTED_CHIP_ID}).`);
  }
  const appMagic = view.getUint32(32, true);
  if (appMagic !== 0xabcd5432) {
    throw new Error("Thiếu esp_app_desc_t magic (0xABCD5432) — không phải ảnh ứng dụng hợp lệ.");
  }
  const decodeField = (offset) =>
    new TextDecoder().decode(bytes.subarray(offset, offset + 32)).split("\0")[0];
  const version = decodeField(48);
  const project = decodeField(80);
  if (expectedVersion && version !== expectedVersion) {
    throw new Error(`Phiên bản trong file (${version}) không khớp manifest (${expectedVersion}).`);
  }
  return { chipId, version, project };
}

function updateButtons() {
  const connected = Boolean(espLoader && connectedChip);
  const hasRelease = Boolean(manifestData && Array.isArray(manifestData.parts) && manifestData.parts.length > 0);
  const hasLocalFiles = Boolean(
    $("fileApp").files.length ||
    $("fileBoot").files.length ||
    $("filePart").files.length ||
    $("fileOta").files.length
  );

  $("btnConnect").disabled = busy || connected || monitorActive || !("serial" in navigator);
  $("btnDisconnect").disabled = busy || !connected;
  $("btnFlashRelease").disabled = busy || !connected || !hasRelease;
  $("btnFlashLocal").disabled = busy || !connected || !hasLocalFiles;
  $("btnMonitorStart").disabled = busy || connected || monitorActive || !("serial" in navigator);
  $("btnMonitorStop").disabled = !monitorActive;
}

function setProgress(visible, label = "", pct = 0) {
  $("progressWrap").hidden = !visible;
  $("progressLabel").textContent = label;
  const clamped = Math.max(0, Math.min(100, Math.round(pct)));
  $("progressPct").textContent = clamped + "%";
  $("progressBar").style.width = clamped + "%";
}

function initBrowserCheck() {
  const el = $("browserStatus");
  if ("serial" in navigator) {
    el.textContent = "WebSerial sẵn sàng";
    el.className = "status-pill ok";
  } else {
    el.textContent = "Trình duyệt chưa hỗ trợ WebSerial (hãy mở bằng Chrome / Edge desktop)";
    el.className = "status-pill err";
  }
}

async function loadManifest() {
  try {
    const response = await fetch(`./manifest.json?t=${Date.now()}`, { cache: "no-store" });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    const data = await response.json();
    if (!data || !Array.isArray(data.parts) || data.parts.length === 0) {
      throw new Error("manifest.json chưa có danh sách file build");
    }
    manifestData = data;
    setPill($("manifestBadge"), `v${data.version}`, "ok");

    const partsHtml = data.parts
      .map(
        (p) =>
          `<li><code>0x${p.offset.toString(16)}</code> · ${p.name} (${formatBytes(p.size)}) · sha256: ${p.sha256.slice(0, 12)}…</li>`
      )
      .join("");

    $("releaseSummary").innerHTML = `
      <p><strong>${data.name} v${data.version}</strong> · <code>${data.project}</code></p>
      <p class="muted">${data.notes || "Metalio E-Ink 4 Plus (ESP32-S31)"}</p>
      <ul class="parts-list">${partsHtml}</ul>
    `;

    const links = [];
    if (data.tfUpdatePath) {
      links.push(`<a href="./${data.tfUpdatePath}" download>Tải ${data.tfUpdatePath} (cập nhật thẻ TF) ↓</a>`);
    }
    if (data.usbZipPath) {
      links.push(`<a href="./${data.usbZipPath}" download>Tải gói USB đầy đủ (.zip) ↓</a>`);
    }
    links.push(`<a href="./SHA256SUMS.txt" target="_blank" rel="noopener">SHA256SUMS.txt</a>`);
    links.push(`<a href="./flash-command.txt" target="_blank" rel="noopener">Lệnh esptool CLI</a>`);
    $("downloadLinks").innerHTML = links.join("");
    $("downloadLinks").hidden = false;
  } catch (err) {
    manifestData = null;
    setPill($("manifestBadge"), "Chưa có bản build online", "warn");
    $("releaseSummary").innerHTML = `
      <p><strong>Chưa tìm thấy bản build tự động trên trang này</strong> (${err.message}).</p>
      <p class="muted">Sau khi workflow <code>Deploy Mstupid Web Flasher &amp; OTA</code> chạy xong trên GitHub Actions, bản build mới nhất sẽ tự xuất hiện ở đây. Hiện tại bạn vẫn có thể chuyển sang tab <strong>Chọn file .bin trên máy</strong> để nạp ngay.</p>
    `;
  }
  updateButtons();
}

async function connectDevice() {
  if (busy) return;
  busy = true;
  updateButtons();
  try {
    const baudrate = Number($("baudRate").value) || 460800;
    log("=== Yêu cầu chọn cổng USB Serial ===");
    serialPort = await navigator.serial.requestPort({});
    transport = new Transport(serialPort, true);
    espLoader = new ESPLoader({
      transport,
      baudrate,
      romBaudrate: 115200,
      terminal: espTerminal,
    });

    const chipDesc = await espLoader.main("default_reset");
    connectedChip = chipDesc || espLoader.chip?.CHIP_NAME || "Unknown";

    const mac = espLoader.chip?.readMac ? await espLoader.chip.readMac(espLoader) : "—";
    const features = espLoader.chip?.getChipFeatures
      ? (await espLoader.chip.getChipFeatures(espLoader)).join(", ")
      : "—";

    let flashSummary = "—";
    try {
      const flashId = await espLoader.readFlashId();
      const sizeCode = (flashId >> 16) & 0xff;
      const sizeName = espLoader.DETECTED_FLASH_SIZES?.[sizeCode] || "Unknown";
      flashSummary = `0x${flashId.toString(16)} (${sizeName})`;
    } catch (e) {
      flashSummary = "Không đọc được Flash ID";
    }

    $("infoChip").textContent = connectedChip;
    $("infoMac").textContent = mac;
    $("infoFlash").textContent = flashSummary;
    $("infoFeatures").textContent = features;

    if (!connectedChip.toUpperCase().includes(EXPECTED_CHIP)) {
      setPill($("connBadge"), `Sai chip: ${connectedChip}`, "err");
      log(`CẢNH BÁO: Thiết bị kết nối là ${connectedChip}, không phải ${EXPECTED_CHIP}! Đã khóa nút nạp để tránh hỏng máy.`);
      connectedChip = "";
    } else {
      setPill($("connBadge"), `Đã kết nối · ${EXPECTED_CHIP}`, "ok");
      log(`Sẵn sàng nạp firmware Mstupid cho ${connectedChip}.`);
    }
  } catch (err) {
    log(`Lỗi kết nối: ${err?.message || err}`);
    await disconnectDevice(true);
  } finally {
    busy = false;
    updateButtons();
  }
}

async function disconnectDevice(silent = false) {
  try {
    if (transport) await transport.disconnect();
  } catch {
    // Ignore already-closed serial port errors.
  }
  transport = null;
  espLoader = null;
  serialPort = null;
  connectedChip = "";
  setPill($("connBadge"), "Chưa kết nối");
  if (!silent) log("Đã ngắt kết nối thiết bị.");
  updateButtons();
}

async function fetchVerifiedPart(part, expectedVersion) {
  const url = `./${part.path}?sha256=${encodeURIComponent(part.sha256)}`;
  const res = await fetch(url, { cache: "no-store" });
  if (!res.ok) throw new Error(`Không tải được ${part.name} (HTTP ${res.status})`);
  const bytes = new Uint8Array(await res.arrayBuffer());
  if (bytes.byteLength !== part.size) {
    throw new Error(`Kích thước ${part.name} sai: nhận ${bytes.byteLength}, mong đợi ${part.size}`);
  }
  const actualSha = await sha256Hex(bytes);
  if (actualSha !== part.sha256.toLowerCase()) {
    throw new Error(`SHA-256 của ${part.name} không khớp! Đã hủy nạp.`);
  }
  if (part.offset === 0x10000) {
    const appInfo = validateS31AppHeader(bytes, expectedVersion);
    if (appInfo.project !== EXPECTED_PROJECT) {
      throw new Error(`Project trong firmware là ${appInfo.project}, mong đợi ${EXPECTED_PROJECT}.`);
    }
  }
  return bytes;
}

async function runWriteFlash(entries, eraseAll) {
  const totalBytes = entries.reduce((sum, item) => sum + item.data.byteLength, 0);
  const offsetsBefore = [];
  let acc = 0;
  for (const item of entries) {
    offsetsBefore.push(acc);
    acc += item.data.byteLength;
  }

  setProgress(true, "Đang ghi Flash ESP32-S31…", 0);
  await espLoader.writeFlash({
    fileArray: entries.map((e) => ({ data: e.data, address: e.address })),
    flashMode: "dio",
    flashFreq: "80m",
    flashSize: "16MB",
    eraseAll: Boolean(eraseAll),
    compress: true,
    reportProgress(fileIndex, written, total) {
      const done = offsetsBefore[fileIndex] + written;
      const pct = totalBytes > 0 ? (done / totalBytes) * 100 : 0;
      const label = entries[fileIndex]?.label || `Part ${fileIndex + 1}`;
      setProgress(true, `Đang nạp ${label} (${formatBytes(written)} / ${formatBytes(total)})`, pct);
    },
  });

  setProgress(true, "Hoàn tất ghi Flash, đang khởi động lại thiết bị…", 100);
  try {
    await espLoader.after("hard_reset");
  } catch (err) {
    log(`Ghi chú reset: ${err?.message || err} (nếu máy chưa tự bật lại, hãy bấm nút Nguồn).`);
  }
  log("Nạp firmware hoàn tất!");
}

async function flashFromRelease() {
  if (busy || !espLoader || !manifestData) return;
  const mode = document.querySelector('input[name="flashMode"]:checked')?.value || "full";
  const eraseAll = $("eraseAll").checked;

  busy = true;
  updateButtons();
  try {
    const selectedParts =
      mode === "app"
        ? manifestData.parts.filter((p) => p.offset === 0x10000)
        : manifestData.parts;

    if (!selectedParts.length) throw new Error("Không tìm thấy phân vùng cần nạp trong manifest.");

    log(`=== Bắt đầu tải & xác thực SHA-256 (${mode === "app" ? "App Only" : "Full 4 parts"}) ===`);
    setProgress(true, "Đang tải và kiểm tra SHA-256…", 2);

    const entries = [];
    for (const part of selectedParts) {
      log(`Đang tải ${part.name} @ 0x${part.offset.toString(16)} (${formatBytes(part.size)})…`);
      const data = await fetchVerifiedPart(part, manifestData.version);
      log(`✓ Xác thực thành công ${part.name} (SHA-256 OK)`);
      entries.push({ address: part.offset, data, label: part.name });
    }

    await runWriteFlash(entries, eraseAll);
  } catch (err) {
    log(`LỖI NẠP FIRMWARE: ${err?.message || err}`);
    setProgress(false);
  } finally {
    busy = false;
    updateButtons();
  }
}

async function flashFromLocal() {
  if (busy || !espLoader) return;
  busy = true;
  updateButtons();
  try {
    const specs = [
      { id: "fileBoot", address: 0x2000, label: "bootloader.bin" },
      { id: "filePart", address: 0x8000, label: "partitions.bin" },
      { id: "fileOta", address: 0xd000, label: "ota_data_initial.bin" },
      { id: "fileApp", address: 0x10000, label: "firmware.bin" },
    ];
    const entries = [];
    for (const spec of specs) {
      const file = $(spec.id).files[0];
      if (!file) continue;
      const bytes = new Uint8Array(await file.arrayBuffer());
      if (spec.address === 0x10000) {
        const info = validateS31AppHeader(bytes);
        log(`✓ Kiểm tra App: project=${info.project}, version=${info.version}, chip_id=${info.chipId}`);
      }
      entries.push({ address: spec.address, data: bytes, label: file.name });
    }
    if (!entries.length) throw new Error("Chưa chọn file .bin nào.");
    await runWriteFlash(entries, $("localEraseAll").checked);
  } catch (err) {
    log(`LỖI NẠP FILE CỤC BỘ: ${err?.message || err}`);
    setProgress(false);
  } finally {
    busy = false;
    updateButtons();
  }
}

async function startMonitor() {
  if (busy || monitorActive) return;
  try {
    monitorPort = await navigator.serial.requestPort({});
    await monitorPort.open({ baudRate: 115200 });
    monitorActive = true;
    setPill($("monBadge"), "Đang đọc 115200", "ok");
    log("=== Serial Monitor đã mở (115200 baud) — khởi động lại máy để xem boot log ===");
    updateButtons();

    const decoder = new TextDecoderStream();
    const pipeDone = monitorPort.readable.pipeTo(decoder.writable).catch(() => {});
    monitorReader = decoder.readable.getReader();

    while (monitorActive) {
      const { value, done } = await monitorReader.read();
      if (done) break;
      if (value) logRaw(value);
    }
    await pipeDone;
  } catch (err) {
    if (monitorActive) log(`Lỗi Serial Monitor: ${err?.message || err}`);
  } finally {
    await stopMonitor();
  }
}

async function stopMonitor() {
  monitorActive = false;
  try {
    if (monitorReader) await monitorReader.cancel();
  } catch {}
  try {
    if (monitorPort) await monitorPort.close();
  } catch {}
  monitorReader = null;
  monitorPort = null;
  setPill($("monBadge"), "Đang tắt");
  updateButtons();
}

// Tabs
document.querySelectorAll(".tab").forEach((btn) => {
  btn.addEventListener("click", () => {
    const target = btn.dataset.tab;
    document.querySelectorAll(".tab").forEach((t) => {
      const active = t.dataset.tab === target;
      t.classList.toggle("active", active);
      t.setAttribute("aria-selected", String(active));
    });
    $("tabRelease").hidden = target !== "release";
    $("tabLocal").hidden = target !== "local";
  });
});

$("btnConnect").addEventListener("click", connectDevice);
$("btnDisconnect").addEventListener("click", () => disconnectDevice(false));
$("btnFlashRelease").addEventListener("click", flashFromRelease);
$("btnFlashLocal").addEventListener("click", flashFromLocal);
$("btnMonitorStart").addEventListener("click", startMonitor);
$("btnMonitorStop").addEventListener("click", stopMonitor);
$("btnCopyLog").addEventListener("click", async () => {
  try {
    await navigator.clipboard.writeText($("consoleLog").textContent);
    log("--- Đã sao chép log vào clipboard ---");
  } catch {
    log("Không sao chép được clipboard.");
  }
});
$("btnClearLog").addEventListener("click", () => {
  $("consoleLog").textContent = "";
});

["fileApp", "fileBoot", "filePart", "fileOta"].forEach((id) => {
  $(id).addEventListener("change", updateButtons);
});

initBrowserCheck();
loadManifest();
updateButtons();
