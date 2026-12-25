# Mstupid — Firmware độc lập cho Metalio E-Ink 4 Plus (ESP32-S31)

Firmware mã nguồn mở **Mstupid** phát triển trên nền [`kiikoread`](https://github.com/wegooo-cell/Metalio-S31-kiikoread) / [`anhthuyz/zReader`](https://github.com/anhthuyz/zReader) dành riêng cho máy đọc sách **Metalio E-Ink 4 Plus** (phần cứng **V1.5**, SoC **ESP32-S31**, 16 MB Flash, 16 MB PSRAM, màn hình 4.7" 34-pin `E0470A14-AF` 1216×684).

- **Web Flasher (Chrome / Edge / Brave):** https://masterstupid.github.io/ms-metalio-4plus/
- **OTA Manifest (HTTPS):** https://masterstupid.github.io/ms-metalio-4plus/mstupid-s31-update.json
- **Mã định danh dự án:** `Mstupid_Metalio_S31` (bắt đầu từ `v0.1.0`)

---

## Tính năng & Cấu hình Mstupid

- **Định danh độc lập:**
  - Project / App ID: `Mstupid_Metalio_S31` (`boards/metalio47/board.json`, `boards/metalio47/kiiko_board_config.h`)
  - USB Mass Storage: `Mstupid Metalio 4 Plus` (`boards/metalio47/sdkconfig.defaults`)
  - Wi-Fi SoftAP truyền sách: SSID `Mstupid-XXXX`, mật khẩu mặc định `mstupid88` (`components/read_pico_transfer/`)
  - Web Transfer Portal nội bộ (`http://192.168.4.1`): duyệt thẻ TF, tải sách EPUB/TXT, font TTF/OTF, cắt ảnh khóa 684×1216, đặt chữ ký thanh trạng thái (`components/read_pico_transfer/upload.html`)
  - Gói cập nhật qua thẻ nhớ TF: `/sdcard/Mstupid-S31-update.bin`
- **Tự động build & phát hành trên GitHub Actions:**
  - `.github/workflows/build.yml`: tự chạy bộ test hồi quy S31, biên dịch bằng container chính thức `espressif/idf:v6.1` và tự tạo GitHub Release khi push tag `v*` (ví dụ `git tag v0.1.0 && git push origin v0.1.0`).
  - `.github/workflows/pages.yml`: tự biên dịch firmware ESP32-S31 và xuất bản **Web Flasher + OTA feed** lên GitHub Pages.
- **Web Flasher hỗ trợ trực tiếp ESP32-S31 (`flash/`):**
  - Sử dụng `esptool-js` v0.8.0 (Apache-2.0) hỗ trợ native chip `ESP32-S31`.
  - Hỗ trợ nạp bản build mới nhất từ GitHub Pages (kiểm tra SHA-256 & header ESP32-S31 trước khi ghi), nạp file `.bin` cục bộ từ máy tính, **đọc thông tin chip/MAC/Flash ID**, và **Serial Monitor (115200 baud)** ngay trên trình duyệt.

---

## Bật Web Flasher & OTA tự động trên GitHub (chỉ làm 1 lần)

1. Vào **GitHub Repo → Settings → Pages**.
2. Ở mục **Build and deployment → Source**, chọn **GitHub Actions**.
3. Sau khi push lên nhánh `main` (hoặc bấm **Run workflow** tại mục **Actions → Deploy Mstupid Web Flasher & OTA**), trang nạp firmware sẽ sẵn sàng tại:
   `https://masterstupid.github.io/ms-metalio-4plus/`

### Tự dựng Web Portal / OTA mirror riêng sau này

Mọi cấu hình nguồn OTA và Portal tập trung tại [`main/mstupid_portal_config.h`](main/mstupid_portal_config.h):
- `MSTUPID_OTA_PRIMARY_ORIGIN`: mặc định `https://masterstupid.github.io/ms-metalio-4plus/`
- `MSTUPID_PORTAL_BASE_URL`: mặc định `https://masterstupid.github.io/ms-metalio-4plus/ota/` — khi bạn tự dựng server HTTPS riêng, chỉ cần thay URL tại đây (hoặc truyền `-DMSTUPID_PORTAL_BASE_URL="\"https://your-domain/\""` khi build).

---

## Build cục bộ (nếu cài ESP-IDF v6.1 trên máy)

```sh
. "$IDF_PATH/export.sh"
python3 tools/build_firmware.py --board metalio47 \
  --idf-metalio47 "$IDF_PATH" \
  --python "$(command -v python3)" \
  --output build/boards \
  --s31-pie --s31-text-ripple --s31-reader-panel37
```

Sản phẩm sau khi build nằm tại `build/boards/packages/metalio47/` gồm:
- `bootloader.bin` (`0x2000`), `partitions.bin` (`0x8000`), `ota_data_initial.bin` (`0xd000`), `firmware.bin` (`0x10000`)
- `Mstupid-S31-update.bin`, `mstupid-s31-update.json`, `manifest.json`, `SHA256SUMS.txt`, `flash-command.txt`
- Gói nén USB đầy đủ: `build/boards/packages/mstupid-metalio47-<version>-USB.zip`

---

## Nạp firmware lên máy Metalio E-Ink 4 Plus

> **Khuyến nghị:** Luôn sao lưu toàn bộ flash 16 MB gốc trước khi nạp lần đầu.

- **Cách 1 (Khuyên dùng):** Mở **Mstupid Web Flasher** bằng Chrome / Edge / Brave desktop, cắm cáp USB-C dữ liệu, giữ **AI + Nguồn (3–5 giây)** để vào BOOT mode, bấm **Kết nối & Đọc Chip ESP32-S31** rồi chọn nạp.
- **Cách 2 (CLI `esptool` v5+):** Chạy đúng lệnh trong `flash-command.txt` đi kèm gói build.
- **Cách 3 (Cập nhật OTA / Thẻ TF):** Sau khi máy đã chạy nền **Mstupid**, bạn có thể cập nhật trực tiếp qua **Cài đặt → Cập nhật OTA** (Wi-Fi) hoặc chép `Mstupid-S31-update.bin` vào thư mục gốc thẻ TF.

---

## Giấy phép & Ghi công

Dự án này giữ nguyên toàn bộ thông báo bản quyền và giấy phép thượng nguồn trong [`LICENSE`](LICENSE), [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) và thư mục [`licenses/`](licenses/):
- Các phần kế thừa từ **MindReset Read Pico / kiikoread (`<= rc93`)** và **esptool-js**: **Apache-2.0**.
- Thư viện driver màn hình **`components/epdiy`**: **LGPL-3.0-or-later**.
- Các thành phần mới của `kiikoread` được đánh dấu `LicenseRef-Kiikoread-Personal-Study-1.0`: áp dụng giấy phép **Personal Study License 1.0** (chỉ dùng cho mục đích cá nhân học tập/nghiên cứu/thử nghiệm, không thương mại).
