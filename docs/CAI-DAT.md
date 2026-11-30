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
- Preset tự lưu nằm ở `Documents\Bep Anh Trung\Presets\` (file `.ttpreset`), copy sang máy khác được.
