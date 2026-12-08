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

## 2. FL Studio — Tự động đánh màu Mixer Tracks
1. Copy cả thư mục `FL_BepAnhTrung_AutoColor` vào:
   - Windows: `Documents\Image-Line\FL Studio\Settings\Hardware\`
   - macOS: `~/Documents/Image-Line/FL Studio/Settings/Hardware/`
2. Mở FL Studio → **Options → MIDI Settings** → chọn 1 cổng ảo (hoặc controller bất kỳ) → **Controller type** chọn **Bep Anh Trung Auto-Color (Mixer)**.
3. Mỗi khi mở project hoặc đổi tên Mixer track, màu sắc sẽ tự động cập nhật. Kết hợp với **Virtual Auto-Bus** trong tab `OVERVIEW` của Bếp Anh Trung để chỉnh VCA/Mute/Solo theo nhóm.

## 3. Ableton Live (Max for Live) — Tự động đánh màu Track
1. Tạo 1 **Max Audio Effect** mới trong Ableton Live.
2. Đặt 1 `[button]` nối vào `[js Ableton_AutoColor_LiveAPI.js]` (chép file `Ableton_AutoColor_LiveAPI.js` cùng thư mục với device `.amxd`).
3. Bấm nút để tự động tô màu toàn bộ track trong Live Set.
