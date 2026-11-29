# Cài đặt TT Mix trên Windows

1. Tải file `TTMix-Windows.zip` từ mục Actions của repo (bản build mới nhất), giải nén.
2. Copy cả thư mục `TT Mix.vst3` vào `C:\Program Files\Common Files\VST3\`.
3. Mở DAW, quét lại plug-in (FL Studio: Options > Manage plugins > Find more plugins).
4. Cắm "TT Mix" lên track như một plug-in hiệu ứng.
5. Bản mới thay bản cũ: đóng DAW, xoá thư mục `TT Mix.vst3` cũ, copy bản mới vào. Project cũ mở lại bình thường.

Sidechain (Rhythm Duck, Glue Comp): plug-in có ngõ vào sidechain stereo. Trong FL Studio, chọn track kick, chuột phải nút route tới mixer track có TT Mix, chọn "Sidechain to this track".

Nốt MIDI (Pitch Correction, Harmony mode MIDI): gửi MIDI từ một kênh nhạc cụ tới plug-in (FL Studio: Patcher hoặc MIDI Out, cổng trùng với TT Mix).

Muốn thử nhanh không cần DAW: chạy `TT Mix.exe` (bản Standalone), vào Options > Audio settings chọn sound card.

Windows có thể cảnh báo vì file chưa ký số. Bản này dùng cá nhân nên không ký; chọn "More info > Run anyway" khi chạy bản Standalone.

## Preset

- Preset có sẵn hiện theo vai trò đang chọn (Vocal, Nhạc cụ, Bus, Master).
- Danh sách preset và hướng dẫn từng module: [HUONG-DAN.md](HUONG-DAN.md).
- Preset tự lưu nằm ở `Documents\TT Mix\Presets\` (file `.ttpreset`), copy sang máy khác được.
