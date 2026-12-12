# Checklist Dựng Template FL Studio cho Bếp Anh Trung 2 (FL 20 -> 2026.2+)

Tài liệu này hướng dẫn dựng **1 template gốc 8 track + `BUS DRUMS`** cho **Bếp Anh Trung 2** dùng được cho **mọi phiên bản FL Studio từ FL 20 (2020) đến FL 2026.2+**, sau đó nhân bản nhanh ra các template theo 9 thể loại (`TRAP`, `RAGE`, `CINEMATIC`, `BOOM BAP`, `LO-FI`, `HOUSE`, `UK GARAGE / STUTTER`, `ROCK / INDIE`, `DÂN GIAN`).

---

## 1. Bảng chia 8 đầu ra chuẩn + `BUS DRUMS`

| Out trên BAT2 | Cặp kênh VST3 | Mixer Insert (ví dụ gốc = Insert 1) | Tên Track | Nhóm màu | Vai trò |
| :--- | :--- | :--- | :--- | :--- | :--- |
| Out 1 | 1-2 | Insert 1 | `BAT2 MAIN` | Xanh lá (`#22C55E`) | Tổng / Preview / Send FX |
| Out 2 | 3-4 | Insert 2 | `KICK` | Cam (`#F97316`) | Kick |
| Out 3 | 5-6 | Insert 3 | `808` | Tím (`#A855F7`) | 808 / Sub / Bass |
| Out 4 | 7-8 | Insert 4 | `SNARE` | Cam (`#F97316`) | Snare / Clap |
| Out 5 | 9-10 | Insert 5 | `HAT` | Cam (`#F97316`) | Closed Hat / Open Hat |
| Out 6 | 11-12 | Insert 6 | `PERC` | Cam (`#F97316`) | Perc / Cymbal / FX |
| Out 7 | 13-14 | Insert 7 | `KEYS` | Xanh ngọc (`#14B8A6`) | `PHÍM` (Piano / Synth / Guitar / Dân tộc / Strings) |
| Out 8 | 15-16 | Insert 8 | `VOX` | Vàng đồng (`#F59E28`) | Vocal / Chop |
| Bus | — | Insert 9 | `BUS DRUMS` | Cam đậm (`#EA580C`) | Gom 4 kênh `KICK`, `SNARE`, `HAT`, `PERC` |

---

## 2. Khác biệt quan trọng giữa FL 20–2025 và FL 2026.2+

| Phiên bản FL Studio | Cách Plugin Wrapper đánh số Output | Cách bấm chuẩn (dùng chung mọi bản) |
| :--- | :--- | :--- |
| **FL 20, FL 21, FL 2024, FL 2025** | **Khoảng cách tương đối** tính từ Insert của kênh (ví dụ kênh ở Insert `1`, offset `+1` -> Insert `2`, `+6` -> Insert `7`). | Gắn BAT2 vào Insert `1`, vào **Wrapper Settings (bánh răng) -> Processing -> Auto map outputs**. |
| **FL 2026.2 trở lên** | **Số Mixer Track tuyệt đối** (chọn trực tiếp `2`, `3`, ..., `8`). | Gắn BAT2 vào Insert `1`, vào **Wrapper Settings (bánh răng) -> Processing -> Auto map outputs** (FL tự điền đúng `1..8`). |

> Dùng nút **Auto map outputs** của FL Studio luôn khớp đúng cả hai cơ chế mà không cần nhớ công thức lệch số.

---

## 3. Checklist dựng Template gốc (5 phút, làm 1 lần)

- [ ] **Bước 1 — Cài đặt plug-in & script**: Chạy `CAI-DAT-VST3.bat` (chọn Run as Administrator). File tự cài `Bep Anh Trung 2.vst3` vào `C:\Program Files\Common Files\VST3` và chép script `FL_BepAnhTrung_AutoColor` vào `Documents\Image-Line\FL Studio\Settings\Hardware\`.
- [ ] **Bước 2 — Bật script tự tô màu & đặt tên 8 track (khuyến nghị)**: Trong FL Studio, mở **Options -> MIDI Settings**, chọn 1 cổng MIDI (hoặc cổng ảo) -> **Controller type** chọn **`Bep Anh Trung Auto-Color (Mixer + BAT2 8-Track)`**.
- [ ] **Bước 3 — Mở project trắng & thêm Bếp Anh Trung 2**: Mở **File -> New from template -> Minimal -> Empty**. Trong **Channel Rack**, bấm `+` -> chọn **Bep Anh Trung 2**.
- [ ] **Bước 4 — Gắn kênh vào Insert `1`**: Trong Channel Rack, đặt ô **Target mixer track** của `Bep Anh Trung 2` = **`1`**.
- [ ] **Bước 5 — Chia 8 đầu ra trên FL**: Bấm biểu tượng **bánh răng (Detailed settings)** góc trên trái cửa sổ plug-in -> tab **Processing** -> phần **Connections -> Outputs** bấm **`Auto map outputs`**.
- [ ] **Bước 6 — Kiểm tra Mixer (Insert `1..9`)**:
  - Nếu đã bật script ở Bước 2: Insert `1..8` tự đổi tên thành `BAT2 MAIN`, `KICK`, `808`, `SNARE`, `HAT`, `PERC`, `KEYS`, `VOX` đúng màu chuẩn, và Insert `9` thành `BUS DRUMS` (đã gom `KICK / SNARE / HAT / PERC`).
  - Nếu chưa bật script: tự đổi tên Insert `1..9` theo bảng ở Mục 1, rồi chọn từng track `KICK`, `SNARE`, `HAT`, `PERC` -> chuột phải mũi tên đáy Insert `9 (BUS DRUMS)` -> **Route to this track only**.
- [ ] **Bước 7 — Gắn Bếp Anh Trung 1 (tuỳ chọn cho mix nhanh)**: Cắm **Bếp Anh Trung** lên `BUS DRUMS` (preset `DRUM BUS`), `808` (preset `808 / BASS`), `KEYS` (preset `NHẠC CỤ`), `VOX` (preset `VOCAL`).
- [ ] **Bước 8 — Kiểm tra phát tiếng từng kênh**:
  - Trong **Bếp Anh Trung 2**, mở **`THỂ LOẠI`** -> chọn `TRAP`, bật **`CHIA OUT 2..8`**, bấm **`NẤU`**.
  - Gõ pad `KICK` -> thấy đèn nhảy đúng Insert `2 (KICK)`.
  - Gõ pad `808` -> thấy đèn nhảy đúng Insert `3 (808)`.
  - Gõ pad `HAT` -> thấy đèn nhảy đúng Insert `5 (HAT)`.
  - Chuyển tab **`PHÍM`** và bấm nốt -> thấy đèn nhảy đúng Insert `7 (KEYS)`.
- [ ] **Bước 9 — Lưu làm Template FL Studio**:
  - Vào **File -> Save as…**, lưu vào thư mục Template của FL:
    - Windows: `Documents\Image-Line\FL Studio\Projects\Templates\BepAnhTrung2\BAT2_8Track_Base.flp`
  - Khởi động lại FL Studio: template sẽ xuất hiện ngay trong **File -> New from template -> BepAnhTrung2**.

---

## 4. Nhân bản nhanh cho 9 thể loại

Từ file `BAT2_8Track_Base.flp`, muốn lưu riêng template cho từng gu:
1. Mở `BAT2_8Track_Base.flp`.
2. Đặt **Tempo** FL khớp thể loại (bảng bên dưới).
3. Trong Bếp Anh Trung 2, mở **`THỂ LOẠI`**, chọn gu tương ứng, giữ **`CHIA OUT 2..8`** bật, bấm **`NẤU`**.
4. **File -> Save as…** vào cùng thư mục `Templates\BepAnhTrung2\`.

| Tên file gợi ý | Thể loại | Tempo gợi ý | Tông / Thang mặc định | Nhạc cụ `PHÍM` |
| :--- | :--- | :--- | :--- | :--- |
| `01_BAT2_Trap.flp` | `TRAP` | 140 BPM | C Minor | Bell / Keys |
| `02_BAT2_Rage.flp` | `RAGE` | 152 BPM | F Minor | Synth |
| `03_BAT2_Cinematic.flp` | `CINEMATIC` | 96 BPM | D Minor | Strings |
| `04_BAT2_BoomBap.flp` | `BOOM BAP` | 90 BPM | A Penta Minor | Keys |
| `05_BAT2_LoFi.flp` | `LO-FI` | 78 BPM | F Major | Piano |
| `06_BAT2_House.flp` | `HOUSE` | 124 BPM | A Minor | Keys |
| `07_BAT2_UKGarage.flp` | `UK GARAGE / STUTTER` | 132 BPM | G Minor | Keys |
| `08_BAT2_RockIndie.flp` | `ROCK / INDIE` | 118 BPM | E Major | Guitar |
| `09_BAT2_DanGian.flp` | `DÂN GIAN` | 104 BPM | C Ngũ cung Bắc | Nhạc cụ dân tộc |

---

## 5. Xử lý nhanh nếu không thấy tiếng trên Mixer phụ

| Hiện tượng | Nguyên nhân | Cách xử lý |
| :--- | :--- | :--- |
| Tất cả tiếng chỉ ra Insert `1 (BAT2 MAIN)` | Chưa bật `CHIA OUT 2..8` hoặc chưa bấm `Auto map outputs` trong FL | Bấm nút **`CHIA OUT`** trên Bếp Anh Trung 2, sau đó vào **Wrapper -> Processing -> Auto map outputs** trong FL. |
| Pad có tiếng nhưng `PHÍM` không ra Insert `7 (KEYS)` | Ô `ĐẦU RA` trên tab `PHÍM` đang là `1-2` | Mở tab **`PHÍM`**, đặt **`ĐẦU RA`** = **`13-14`** (Out 7). |
| Bấm bàn phím máy tính trong FL không kêu pad | FL Studio đang giữ Typing Keyboard | Bấm nút **Typing keyboard to piano keyboard** (`Ctrl+T`) hoặc tắt biểu tượng bàn phím trên thanh top của Wrapper để phím đi thẳng vào Bếp Anh Trung 2. |
