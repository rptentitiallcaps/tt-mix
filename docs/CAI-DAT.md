# Cài đặt Bếp Anh Trung trên Windows

1. Tải file `BepAnhTrung-Windows.zip` từ mục Actions của repo (bản build mới nhất), giải nén.
2. Copy cả thư mục `Bep Anh Trung.vst3` vào `C:\Program Files\Common Files\VST3\`.
3. Mở DAW, quét lại plug-in (FL Studio: Options > Manage plugins > Find more plugins).
4. Cắm "Bếp Anh Trung" lên track như một plug-in hiệu ứng.
Đổi tên từ TT Mix: xoá thư mục `TT Mix.vst3` cũ rồi cài `Bep Anh Trung.vst3`. Plug-in giữ nguyên mã định danh nên project cũ dùng TT Mix vẫn mở được. Trong danh sách plug-in của DAW, tên hiện không dấu: "Bep Anh Trung".

5. Bản mới thay bản cũ: đóng DAW, xoá thư mục `Bep Anh Trung.vst3` cũ, copy bản mới vào. Project cũ mở lại bình thường.

Sidechain (Rhythm Duck, Glue Comp): plug-in có ngõ vào sidechain stereo. Trong FL Studio, chọn track kick, chuột phải nút route tới mixer track có Bếp Anh Trung, chọn "Sidechain to this track".

Nốt MIDI (Pitch Correction, Harmony mode MIDI): gửi MIDI từ một kênh nhạc cụ tới plug-in (FL Studio: Patcher hoặc MIDI Out, cổng trùng với Bếp Anh Trung).

Muốn thử nhanh không cần DAW: chạy `Bep Anh Trung.exe` (bản Standalone), vào Options > Audio settings chọn sound card.

Windows có thể cảnh báo vì file chưa ký số. Bản này dùng cá nhân nên không ký; chọn "More info > Run anyway" khi chạy bản Standalone.

## Preset

- Preset có sẵn hiện theo vai trò đang chọn (Vocal, Nhạc cụ, Bus, Master).
- Danh sách preset và hướng dẫn từng module: [HUONG-DAN.md](HUONG-DAN.md).
- Preset tự lưu nằm ở `Documents\Bep Anh Trung\Presets\` (Windows) hoặc `~/Documents/Bep Anh Trung/Presets/` (macOS), copy sang máy khác được.

---

## Cho Claude dùng BepAnhTrungMCP

1. Đặt `BepAnhTrungMCP.exe` cố định, ví dụ `C:\Program Files\Bep Anh Trung\BepAnhTrungMCP.exe` (bộ cài 1 chạm tự chép vào đây).
2. Claude Desktop: Settings > Developer > Edit Config, thêm vào `claude_desktop_config.json`:

```json
{
  "mcpServers": {
    "bep-anh-trung": {
      "command": "C:\\Program Files\\Bep Anh Trung\\BepAnhTrungMCP.exe"
    }
  }
}
```

3. Thoát hẳn Claude Desktop (cả icon khay hệ thống) rồi mở lại.
4. Các lệnh điều khiển trực tiếp (bat_set_param, bat2_trigger_pad...) chỉ tác dụng khi plug-in đang mở trong DAW hoặc Standalone, cùng tài khoản Windows. Lệnh xử lý file (bat_render_mix, bat_analyze_audio...) chạy không cần DAW.

# Cài đặt Bếp Anh Trung & Bếp Anh Trung 2 trên macOS (10.13+ Intel & Apple Silicon)

1. Tải file `BepAnhTrung-macOS.zip` (và/hoặc `BepAnhTrung2-macOS.zip`) từ mục **Actions** của repo, giải nén toàn bộ vào một thư mục.
2. **Cách nhanh (1 click):** Chuột phải vào `CAI-DAT-MAC.command` → chọn **Open** (lần đầu macOS hỏi xác nhận thì bấm **Open**). Script sẽ tự động:
   - Cài **VST3** vào `~/Library/Audio/Plug-Ins/VST3/` (Ableton, FL Studio, Cubase, Reaper...).
   - Cài **AU (.component)** vào `~/Library/Audio/Plug-Ins/Components/` (Logic Pro, GarageBand).
   - Cài **Standalone (.app)** vào `~/Applications/`.
   - Gỡ cảnh báo Gatekeeper (`xattr -cr`) và ký ad-hoc để không bị báo *"file bị hỏng"*.
3. Nếu macOS vẫn chặn chạy script, mở **Terminal**, gõ `bash ` rồi kéo thả file `CAI-DAT-MAC.command` vào cửa sổ Terminal và nhấn **Enter**.
4. Mở lại DAW và quét lại plug-in. Bản cài là **Universal Binary** (chạy native trên cả chip Apple Silicon M1–M4 lẫn Mac Intel từ macOS 10.13 High Sierra trở lên).
