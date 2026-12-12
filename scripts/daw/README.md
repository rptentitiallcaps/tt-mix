# Bộ Script Tự Động Gom Bus & Đánh Màu Track (DAW Companion)

Tất cả các DAW (FL Studio, Ableton, Logic Pro, Cubase, REAPER...) đều đã có sẵn **Virtual Auto-Bus (5 nhóm VCA: VOCAL / DRUMS / BASS / MUSIC / FX) + Tự đánh màu** ngay trong tab **`OVERVIEW`** của plugin **Bếp Anh Trung** (chỉ cần bấm nút **`AUTO GOM BUS`**).

Nếu bạn muốn tự động **tô màu track thật** và **tạo Bus thật** ngoài giao diện DAW, dùng các script đi kèm trong thư mục này:

## Bảng màu chuẩn Bếp Anh Trung
- **VOCAL** — Vàng đồng (`#F59E28`)
- **DRUMS** — Đỏ cam (`#F97316`)
- **BASS / 808** — Tím (`#A855F7`)
- **MUSIC / Nhạc cụ & Dân tộc** — Xanh ngọc (`#14B8A6`)
- **FX / SFX** — Xanh dương (`#38BDF8`)

---

## 1. REAPER — Tạo Bus thật + Nối dây + Đánh màu + Gắn sẵn Bếp Anh Trung (100% tự động)
1. Mở REAPER → menu **Actions** → **Show action list…**
2. Bấm **New action…** → **Load ReaScript…** → chọn file `BepAnhTrung_AutoBus_Color.lua`.
3. Chạy Action đó: toàn bộ track sẽ được tô màu chuẩn, gom vào các Folder Bus thật (`[BUS] VOCAL`, `[BUS] DRUMS`, `[BUS] BASS`, `[BUS] MUSIC`, `[BUS] FX`) và gắn sẵn **Bếp Anh Trung** lên từng Bus.
4. Bấm `Ctrl+Z` / `Cmd+Z` nếu muốn hoàn tác toàn bộ trong 1 bước.

## 2. FL Studio (20.7+ đến 2026.2+) — Tự động dựng 8 track BAT2 + BUS DRUMS + Tô màu
1. Copy cả thư mục `FL_BepAnhTrung_AutoColor` vào:
   - Windows: `Documents\Image-Line\FL Studio\Settings\Hardware\`
   - macOS: `~/Documents/Image-Line/FL Studio/Settings/Hardware/`
2. Mở FL Studio → **Options → MIDI Settings** → chọn 1 cổng MIDI (hoặc cổng ảo) → **Controller type** chọn **Bep Anh Trung Auto-Color (Mixer + BAT2 8-Track)**.
3. Gắn kênh **Bếp Anh Trung 2** vào 1 Mixer Insert (ví dụ Insert `1`) và bấm **Plugin Wrapper → Processing → Auto map outputs** (tương thích cả FL 20–2025 dùng offset tương đối lẫn FL 2026.2+ dùng số track tuyệt đối).
4. Script sẽ tự động:
   - Nhận diện kênh `Bep Anh Trung 2`, tô màu Channel Rack và đặt tên + tô màu 8 Mixer track liên tiếp: `BAT2 MAIN`, `KICK`, `808`, `SNARE`, `HAT`, `PERC`, `KEYS`, `VOX` (chỉ đặt tên trên các Insert còn trống, không ghi đè tên track bro đã tự đặt).
   - Nếu Insert ngay sau `VOX` còn trống, tự tạo `BUS DRUMS` và gom `KICK / SNARE / HAT / PERC` vào bus này (FL 20.8+).
   - Tô màu mọi Mixer track & Channel Rack khác theo bảng màu chuẩn (đã sửa lỗi `HAT / HiHat` không bị tô nhầm màu `VOCAL`).

## 3. Ableton Live (Max for Live) — Tự động đánh màu Track
1. Tạo 1 **Max Audio Effect** mới trong Ableton Live.
2. Đặt 1 `[button]` nối vào `[js Ableton_AutoColor_LiveAPI.js]` (chép file `Ableton_AutoColor_LiveAPI.js` cùng thư mục với device `.amxd`).
3. Bấm nút để tự động tô màu toàn bộ track trong Live Set.
