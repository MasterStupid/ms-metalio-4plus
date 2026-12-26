// SPDX-FileCopyrightText: 2026 MasterStupid
// SPDX-License-Identifier: Apache-2.0
// Mstupid Web Flasher & Interactive Showcase for Metalio E-Ink 4 Plus (ESP32-S31)
// using esptool-js v0.8.0 (Apache-2.0).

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

/* ==================== Interactive E-Ink Device Preview ==================== */
const PREVIEW_SCREENS = {
  window: {
    night: false,
    html: `
      <div class="eink-status"><span>20:30 · T7</span><span>Mstupid</span><span>94%</span></div>
      <div class="eink-body">
        <div style="display:flex;justify-content:space-between;align-items:center;">
          <strong style="font-size:15px;">Trang chủ</strong>
          <span style="border:1px solid #555;border-radius:99px;padding:1px 7px;font-size:9px;background:#e8e8e0;font-weight:700;">Mẫu: Cửa sổ</span>
        </div>
        <div class="eink-card eink-sunlight" style="padding:9px;">
          <div style="font-size:9px;font-weight:700;border-bottom:1px solid #555;padding-bottom:4px;margin-bottom:6px;">
            T7 · 26/12 · 17/11 ÂL (Bính Ngọ)
          </div>
          <div style="display:flex;gap:8px;align-items:center;">
            <div style="width:52px;height:72px;border:1.5px solid #222;border-radius:4px;background:#e4e4dc;display:grid;place-items:center;font-weight:800;font-size:9px;text-align:center;flex:none;">TRUYỆN<br>KIỀU</div>
            <div style="min-width:0;flex:1;">
              <div style="font-weight:800;font-size:12px;">Truyện Kiều</div>
              <div style="font-size:9.5px;color:#555;">Nguyễn Du</div>
              <div style="margin-top:8px;font-size:9px;font-weight:700;display:flex;justify-content:space-between;"><span>Đã đọc 68%</span><span>Đọc tiếp ›</span></div>
              <div style="height:4px;background:#d4d4cc;border-radius:4px;margin-top:3px;"><div style="width:68%;height:100%;background:#141514;border-radius:4px;"></div></div>
            </div>
          </div>
        </div>
        <div class="eink-grid-2">
          <div class="eink-card" style="text-align:center;">
            <div style="width:54px;height:54px;border-radius:50%;border:2px solid #222;margin:2px auto 4px;display:grid;place-items:center;font-weight:800;">20:30</div>
            <div style="font-size:8.5px;color:#555;">Moon Clock</div>
          </div>
          <div class="eink-card" style="text-align:center;padding:0;overflow:hidden;">
            <div style="background:#1a1b1a;color:#fff;font-size:8.5px;font-weight:700;padding:3px;">THÁNG 12 / 2026</div>
            <div style="padding:5px;">
              <div style="font-size:22px;font-weight:800;line-height:1.1;">26</div>
              <div style="font-size:9px;font-weight:700;">17/11 ÂL</div>
              <div style="font-size:8px;color:#555;">Đọc 35/30 phút</div>
            </div>
          </div>
        </div>
        <div class="eink-dock">
          <span class="active">Nghe nhạc</span>
          <span>Lịch Âm</span>
          <span>Kho Game</span>
          <span>Truyền tệp</span>
        </div>
      </div>
    `,
  },
  journal: {
    night: false,
    html: `
      <div class="eink-status"><span>08:15 · CN</span><span>Nhật Ký</span><span>88%</span></div>
      <div class="eink-body">
        <div style="display:flex;justify-content:space-between;align-items:center;">
          <strong style="font-size:15px;">Nhật Ký</strong>
          <span class="eink-seal">ĐANG ĐỌC</span>
        </div>
        <div class="eink-card" style="border-left:4px solid #141514;">
          <div style="font-size:9px;color:#555;margin-bottom:4px;">“Trăm năm trong cõi người ta…”</div>
          <div style="font-weight:800;font-size:12px;">Số Đỏ · Vũ Trọng Phụng</div>
          <div style="height:4px;background:#d8d8d0;border-radius:4px;margin:7px 0 4px;"><div style="width:45%;height:100%;background:#141514;border-radius:4px;"></div></div>
          <div style="font-size:9px;display:flex;justify-content:space-between;"><span>Chương 6 · 45%</span><strong>Đọc tiếp ›</strong></div>
        </div>
        <div class="eink-grid-2">
          <div class="eink-card" style="padding:0;overflow:hidden;text-align:center;">
            <div style="background:#141514;color:#fff;font-size:8.5px;padding:3px;font-weight:700;">HOÀNG LỊCH</div>
            <div style="padding:6px 4px;">
              <div style="font-size:24px;font-weight:800;line-height:1;">27</div>
              <div style="font-size:9px;font-weight:700;">Chủ Nhật</div>
              <div style="font-size:8.5px;color:#444;margin-top:3px;">18/11 ÂL · Bính Ngọ</div>
            </div>
          </div>
          <div class="eink-card">
            <div style="font-size:9px;font-weight:800;margin-bottom:4px;">Mục tiêu tháng 12</div>
            <div style="font-size:8.5px;color:#444;line-height:1.5;">
              T2 T3 T4 T5 T6<br>
              <strong><u>07</u> <u>08</u></strong> 09 <strong><u>10</u> <u>11</u></strong><br>
              <strong><u>14</u> <u>15</u> <u>16</u></strong> 17 <strong><u>18</u></strong>
            </div>
            <div style="font-size:8px;color:#555;margin-top:4px;">· Đạt mục tiêu</div>
          </div>
        </div>
        <div class="eink-dock">
          <span>Nghe nhạc</span>
          <span class="active">Lịch Âm</span>
          <span>Kho Game</span>
          <span>Truyền tệp</span>
        </div>
      </div>
    `,
  },
  music: {
    night: false,
    html: `
      <div class="eink-status"><span>21:10</span><span>BH1098G Audio</span><span>91%</span></div>
      <div class="eink-body" style="text-align:center;">
        <div style="display:flex;justify-content:space-between;align-items:center;">
          <strong style="font-size:13.5px;">‹ Nghe nhạc</strong>
          <span style="border:1px solid #333;border-radius:99px;padding:1px 7px;font-size:8.5px;font-weight:700;">Danh sách</span>
        </div>
        <div class="eink-vinyl"></div>
        <div>
          <div style="font-weight:800;font-size:12.5px;">Mưa Rừng · Lofi Việt</div>
          <div style="font-size:9.5px;color:#555;">MP3 · 44.1 kHz · Nền khi đọc sách</div>
        </div>
        <div>
          <div style="height:5px;background:#d6d6ce;border-radius:5px;overflow:hidden;"><div style="width:58%;height:100%;background:#141514;"></div></div>
          <div style="display:flex;justify-content:space-between;font-size:8.5px;margin-top:2px;"><span>02:14</span><span>03:52</span></div>
        </div>
        <div style="display:flex;justify-content:center;gap:12px;align-items:center;">
          <span style="border:1.5px solid #222;border-radius:50%;width:28px;height:28px;display:grid;place-items:center;font-weight:800;">|‹</span>
          <span style="background:#141514;color:#fff;border-radius:50%;width:38px;height:38px;display:grid;place-items:center;font-weight:800;">||</span>
          <span style="border:1.5px solid #222;border-radius:50%;width:28px;height:28px;display:grid;place-items:center;font-weight:800;">›|</span>
        </div>
        <div style="display:grid;grid-template-columns:repeat(3,1fr);gap:4px;">
          <span style="background:#141514;color:#fff;border-radius:7px;padding:4px 2px;font-size:8.5px;font-weight:700;">Loa ngoài</span>
          <span style="border:1px solid #555;border-radius:7px;padding:4px 2px;font-size:8.5px;font-weight:700;">Tai nghe BT</span>
          <span style="border:1px solid #555;border-radius:7px;padding:4px 2px;font-size:8.5px;font-weight:700;">Loa BT RX</span>
        </div>
        <div style="font-size:8.5px;color:#444;">Âm lượng 65% · Hẹn ngủ 30p · Khóa túi</div>
      </div>
    `,
  },
  reader: {
    night: true,
    html: `
      <div class="eink-status"><span>22:45</span><span>Night · Bionic</span><span>86%</span></div>
      <div class="eink-body">
        <div style="border:2px double #e8e8e0;border-radius:6px;padding:10px 9px;flex:1;display:flex;flex-direction:column;justify-content:space-between;">
          <div style="font-size:9px;opacity:0.75;border-bottom:1px solid #555;padding-bottom:4px;">Chương 1 · Khung viền Đôi</div>
          <div style="font-size:11.5px;line-height:1.68;text-align:justify;">
            <p style="margin:0 0 8px;"><strong>Tr</strong>ăm <strong>nă</strong>m <strong>tro</strong>ng <strong>cõ</strong>i <strong>ngư</strong>ời <strong>t</strong>a, <strong>ch</strong>ữ <strong>tà</strong>i <strong>ch</strong>ữ <strong>mệ</strong>nh <strong>kh</strong>éo <strong>l</strong>à <strong>gh</strong>ét <strong>nh</strong>au.</p>
            <p style="margin:0;"><strong>Tr</strong>ải <strong>qu</strong>a <strong>mộ</strong>t <strong>cu</strong>ộc <strong>bể</strong> <strong>dâ</strong>u, <strong>nhữ</strong>ng <strong>đi</strong>ều <strong>trô</strong>ng <strong>th</strong>ấy <strong>m</strong>à <strong>đa</strong>u <strong>đớ</strong>n <strong>lò</strong>ng.</p>
          </div>
          <div style="display:flex;justify-content:space-between;font-size:8.5px;opacity:0.8;border-top:1px solid #555;padding-top:4px;">
            <span>Đọc tập trung Bionic</span><span>12/48 · 25%</span>
          </div>
        </div>
      </div>
    `,
  },
  lunar: {
    night: false,
    html: `
      <div class="eink-status"><span>07:00</span><span>Lịch Âm VN</span><span>100%</span></div>
      <div class="eink-body">
        <div class="eink-card" style="padding:0;overflow:hidden;text-align:center;">
          <div style="background:#141514;color:#fff;padding:5px;font-weight:800;font-size:10px;">THÁNG 2 · NĂM 2026</div>
          <div style="padding:10px 6px;">
            <div style="font-size:44px;font-weight:800;line-height:1;">17</div>
            <div style="font-size:12px;font-weight:700;margin-top:2px;">Thứ Ba</div>
            <div style="display:inline-block;background:#141514;color:#fff;border-radius:99px;padding:2px 9px;font-size:9px;font-weight:700;margin:6px 0;">Tết Nguyên Đán</div>
            <div style="border-top:1px solid #bbb;padding-top:6px;font-size:9.5px;font-weight:700;">Âm lịch: 1/1 · Năm Bính Ngọ</div>
          </div>
        </div>
        <div class="eink-card" style="font-size:9px;">
          <div style="font-weight:800;margin-bottom:4px;">Giờ Hoàng Đạo</div>
          <div style="display:grid;grid-template-columns:repeat(3,1fr);gap:3px;text-align:center;">
            <span style="background:#ecece5;border-radius:4px;padding:2px;">Tý 23-1</span>
            <span style="background:#ecece5;border-radius:4px;padding:2px;">Sửu 1-3</span>
            <span style="background:#ecece5;border-radius:4px;padding:2px;">Thìn 7-9</span>
            <span style="background:#ecece5;border-radius:4px;padding:2px;">Tỵ 9-11</span>
            <span style="background:#ecece5;border-radius:4px;padding:2px;">Mùi 13-15</span>
            <span style="background:#ecece5;border-radius:4px;padding:2px;">Tuất 19-21</span>
          </div>
        </div>
      </div>
    `,
  },
  games: {
    night: false,
    html: `
      <div class="eink-status"><span>19:40</span><span>Kho Game E-Ink</span><span>82%</span></div>
      <div class="eink-body">
        <div style="display:flex;justify-content:space-between;align-items:center;">
          <strong style="font-size:14px;">2048 Cổ điển</strong>
          <span style="font-size:9.5px;font-weight:700;">Điểm: 4096</span>
        </div>
        <div class="eink-2048">
          <i>2</i><i>4</i><i class="mid">32</i><i class="hi">256</i>
          <i>4</i><i class="mid">16</i><i class="mid">64</i><i class="hi">512</i>
          <i></i><i>8</i><i class="mid">32</i><i class="hi">1024</i>
          <i>2</i><i>4</i><i>8</i><i class="hi">2048</i>
        </div>
        <div class="eink-card" style="font-size:9px;text-align:center;">
          <strong>3 Game ngoại tuyến:</strong> 2048 · Sudoku (3 cấp độ) · Cờ Caro 13×13 đấu AI
        </div>
      </div>
    `,
  },
};

function renderPreviewScreen(key, animate = true) {
  const screen = $("einkScreen");
  const spec = PREVIEW_SCREENS[key] || PREVIEW_SCREENS.window;
  if (animate) {
    screen.classList.add("flashing");
    setTimeout(() => {
      screen.classList.toggle("night", Boolean(spec.night));
      screen.innerHTML = spec.html;
      screen.classList.remove("flashing");
    }, 110);
  } else {
    screen.classList.toggle("night", Boolean(spec.night));
    screen.innerHTML = spec.html;
  }
  document.querySelectorAll(".screen-tab").forEach((b) => {
    b.classList.toggle("active", b.dataset.screen === key);
  });
}

document.querySelectorAll(".screen-tab").forEach((btn) => {
  btn.addEventListener("click", () => renderPreviewScreen(btn.dataset.screen, true));
});

/* ==================== Changelog Modal ==================== */
function openChangelog() {
  $("changelogModal")?.showModal();
}
$("btnOpenChangelog")?.addEventListener("click", openChangelog);
$("btnChangelogSmall")?.addEventListener("click", openChangelog);
$("btnCloseChangelog")?.addEventListener("click", () => $("changelogModal")?.close());

/* ==================== Console & Utility Helpers ==================== */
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
  clean() { $("consoleLog").textContent = ""; },
  writeLine(data) { log(data); },
  write(data) { logRaw(data); },
};

function setPill(el, text, kind = "") {
  if (!el) return;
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
  const ackRelease = Boolean($("riskAckRelease")?.checked);
  const ackLocal = Boolean($("riskAckLocal")?.checked);
  const hasLocalFiles = Boolean(
    $("fileApp").files.length ||
    $("fileBoot").files.length ||
    $("filePart").files.length ||
    $("fileOta").files.length
  );

  $("btnConnect").disabled = busy || connected || monitorActive || !("serial" in navigator);
  $("btnDisconnect").disabled = busy || !connected;
  $("btnFlashRelease").disabled = busy || !connected || !hasRelease || !ackRelease;
  $("btnFlashLocal").disabled = busy || !connected || !hasLocalFiles || !ackLocal;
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
    el.textContent = "Mở bằng Chrome / Edge desktop";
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
    setPill($("manifestBadge"), `v${data.version} sẵn sàng`, "ok");
    if ($("navVersionPill")) $("navVersionPill").textContent = `v${data.version}`;

    const partsHtml = data.parts
      .map(
        (p) =>
          `<li><code>0x${p.offset.toString(16)}</code> · ${p.name} (${formatBytes(p.size)}) · sha256: ${p.sha256.slice(0, 12)}…</li>`
      )
      .join("");

    $("releaseSummary").innerHTML = `
      <p><strong>${data.name} v${data.version}</strong> · <code>${data.project}</code></p>
      <p class="hint" style="margin-bottom:6px;">${data.notes || "Metalio E-Ink 4 Plus (ESP32-S31)"}</p>
      <ul class="parts-list">${partsHtml}</ul>
    `;

    const links = [];
    if (data.tfUpdatePath) {
      links.push(`<a href="./${data.tfUpdatePath}" download>Tải ${data.tfUpdatePath} (Thẻ TF) ↓</a>`);
    }
    if (data.usbZipPath) {
      links.push(`<a href="./${data.usbZipPath}" download>Gói USB đầy đủ (.zip) ↓</a>`);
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
      <p class="hint" style="margin-bottom:0;">Sau khi workflow <code>Deploy Mstupid Web Flasher &amp; OTA</code> hoàn tất, bản mới nhất sẽ tự xuất hiện tại đây. Bạn vẫn có thể chọn tab <strong>File .bin cục bộ</strong> để nạp ngay.</p>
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
    } catch {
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
  } catch {}
  transport = null;
  espLoader = null;
  serialPort = null;
  connectedChip = "";
  setPill($("connBadge"), "Chưa kết nối", "muted");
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
  if (busy || !espLoader || !manifestData || !$("riskAckRelease").checked) return;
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
      log(`OK Xác thực thành công ${part.name} (SHA-256 khớp)`);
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
  if (busy || !espLoader || !$("riskAckLocal").checked) return;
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
        log(`OK Kiểm tra App: project=${info.project}, version=${info.version}, chip_id=${info.chipId}`);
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
  try { if (monitorReader) await monitorReader.cancel(); } catch {}
  try { if (monitorPort) await monitorPort.close(); } catch {}
  monitorReader = null;
  monitorPort = null;
  setPill($("monBadge"), "Đang tắt", "muted");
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
$("btnClearLog").addEventListener("click", () => { $("consoleLog").textContent = ""; });

["fileApp", "fileBoot", "filePart", "fileOta", "riskAckRelease", "riskAckLocal"].forEach((id) => {
  $(id)?.addEventListener("change", updateButtons);
});

renderPreviewScreen("window", false);
initBrowserCheck();
loadManifest();
updateButtons();
