# Mstupid · Sổ tay đọc sách tiếng Việt

## Chào mừng đến với Mstupid

Đây là bản firmware độc lập được tối ưu sâu cho người đọc Việt Nam trên **Metalio E-Ink 4 Plus (ESP32-S31)**. Toàn bộ giao diện, phông chữ cài sẵn, bộ gõ Telex, chuẩn hóa dấu Unicode NFC, tách chương TXT và tìm kiếm sách không dấu đều được tinh chỉnh để mang lại trải nghiệm đọc mượt mà, sắc nét trên màn hình E-Ink 4,7 inch.

**Giữ nguyên hoàn toàn bảng sóng gốc GC48 / GL48 / DU20 và mạch nguồn TPS65185 để bảo vệ màn hình bền bỉ.**

## Chương 1: Phông chữ và hiển thị tiếng Việt

Phông chữ mặc định cài sẵn là **Be Vietnam Pro Medium** — phông chữ được thiết kế riêng cho chữ Quốc ngữ với dấu thanh tách bạch, độ đậm vừa mắt trên màn hình mực điện tử.

Ngoài ra, bạn có thể tải thêm 5 phông chữ tiếng Việt chọn lọc ngay trên máy trong mục **Cài đặt · Phông chữ · Phông chữ trực tuyến**:

1. **Literata** — phông chữ có chân chuẩn đọc sách dài.
2. **Lora** — nét thanh mảnh, giàu sắc thái văn chương.
3. **Bitter** — chân vuông chắc nét, dễ đọc ở cỡ chữ nhỏ trên E-Ink.
4. **Be Vietnam Pro** — phông không chân hiện đại, chuẩn dấu Việt.
5. **Noto Serif** — phông cổ điển cân bằng, hỗ trợ đầy đủ ký tự.

Bạn cũng có thể chép bất kỳ file `.ttf` hoặc `.otf` nào vào thư mục `/fonts` trên thẻ nhớ TF qua cổng Wi-Fi Truyền sách.

## Chương 2: Bàn phím Telex và tìm sách không dấu

Khi nhập tên Wi-Fi, tìm sách hoặc đặt tên thiết bị, bàn phím cảm ứng của Mstupid hỗ trợ gõ **Telex tiếng Việt** trực tiếp:

- **Nguyên âm mũ & móc**: `aa` thành `â`, `aw` thành `ă`, `ee` thành `ê`, `oo` thành `ô`, `ow` thành `ơ`, `uw` thành `ư`, `dd` thành `đ`, `uow` thành `ươ`.
- **Thanh điệu**: `s` (sắc), `f` (huyền), `r` (hỏi), `x` (ngã), `j` (nặng), `z` (xóa dấu).
- **Gõ đúp để hoàn tác**: bấm lại phím dấu để trả về ký tự tiếng Anh khi cần gõ tên riêng hoặc địa chỉ mạng.
- **Thanh chọn nhanh**: chạm nhanh 7 chữ Việt (`ă â đ ê ô ơ ư`) hoặc trang thanh điệu ở hàng trên cùng; nhấn nút **EN** để chuyển nhanh sang bàn phím tiếng Anh.

Ở Kệ sách và Trình quản lý tệp, tính năng **tìm kiếm không dấu** cho phép bạn gõ `dac nhan tam` hoặc viết tắt `dnt` để tìm ngay cuốn *Đắc Nhân Tâm*, kể cả khi tên file lưu ở dạng Unicode tổ hợp (NFD) từ macOS.

## Chương 3: Đọc sách TXT / EPUB và thao tác nhanh

Mstupid tự động chuẩn hóa Unicode NFC khi mở sách EPUB và TXT, giúp loại bỏ lỗi lệch dấu hoặc mất nét. Trình tách dòng tự nhận diện câu tiếng Việt và ngăn thuật toán ngắt từ tiếng Anh cắt ngang âm tiết có dấu.

Với sách TXT tiếng Việt, máy tự nhận diện mục lục theo **Chương, Hồi, Tiết, Bài, Quyển, Phần, Tập, Mở đầu, Ngoại truyện, Phụ lục** và nhóm theo quyển gọn gàng.

- **Vuốt cạnh dưới lên**: mở thanh công cụ đọc (mục lục, cỡ chữ, lề, đèn nền, dấu trang).
- **Chạm đúp giữa trang**: chuyển nhanh chế độ toàn màn hình.
- **Phím âm lượng bên hông**: lật trang trước/sau một tay.
- **Nhấn đúp nút nguồn**: đánh thức máy từ màn hình khóa (tránh bật nhầm trong túi).
- **Giờ Việt Nam (UTC+7)**: tự động đồng bộ qua máy chủ `vn.pool.ntp.org` khi kết nối Wi-Fi.

## Chương 4: Mẫu kiểm tra đầy đủ dấu thanh tiếng Việt

Buổi sớm ven sông, sương mỏng vừa tan trên những mái ngói nâu sẫm. Ánh nắng ấm áp len qua kẽ lá, rọi xuống mặt nước phẳng lặng như gương. Từ bến đò cũ, tiếng mái chèo khua nhẹ vang vọng giữa khoảng không tĩnh mịch, đánh thức cả một ngày mới yên bình.

Bảng đối chiếu trọn vẹn 134 chữ cái tiếng Việt có dấu:

a à á ả ã ạ · ă ằ ắ ẳ ẵ ặ · â ầ ấ ẩ ẫ ậ · đ · e è é ẻ ẽ ẹ · ê ề ế ể ễ ệ · i ì í ỉ ĩ ị · o ò ó ỏ õ ọ · ô ồ ố ổ ỗ ộ · ơ ờ ớ ở ỡ ợ · u ù ú ủ ũ ụ · ư ừ ứ ử ữ ự · y ỳ ý ỷ ỹ ỵ

A À Á Ả Ã Ạ · Ă Ằ Ắ Ẳ Ẵ Ặ · Â Ầ Ấ Ẩ Ẫ Ậ · Đ · E È É Ẻ Ẽ Ẹ · Ê Ề Ế Ể Ễ Ệ · I Ì Í Ỉ Ĩ Ị · O Ò Ó Ỏ Õ Ọ · Ô Ồ Ố Ổ Ỗ Ộ · Ơ Ờ Ớ Ở Ỡ Ợ · U Ù Ú Ủ Ũ Ụ · Ư Ừ Ứ Ử Ữ Ự · Y Ỳ Ý Ỷ Ỹ Ỵ
