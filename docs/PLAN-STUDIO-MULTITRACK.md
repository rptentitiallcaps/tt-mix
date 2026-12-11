# Kế Hoạch Lưu Trữ: Bếp Anh Trung Studio (Standalone Multitrack All-in-One)

> **Trạng thái:** Tạm lưu (chưa triển khai). Triển khai sau khi hoàn thiện `BepAnhTrungMCP`.

## 1. Mục tiêu
Gộp **Bếp Anh Trung 1 (`TTMix`)** và **Bếp Anh Trung 2 (`BepAnhTrung2`)** thành 1 ứng dụng Standalone duy nhất (**`BepAnhTrungStudio`**) có **Khay Timeline Multitrack**, đồng thời giữ nguyên 2 plugin VST3/AU rời cho người dùng DAW ngoài.

## 2. Kiến trúc đề xuất (Phương án 1 — Lightweight Native Multitrack trên nền JUCE)
- **Target CMake riêng:** `BepAnhTrungStudio` (không làm nặng hoặc phá vỡ `Bep Anh Trung.vst3` & `Bep Anh Trung 2.vst3`).
- **Transport Bar:** `▶ PHÁT`, `■ DỪNG`, `↻ LOOP`, `● THU MIC`, `BPM`, `Nhịp (4/4, 3/4, 6/8)`, `Metronome`, `Bar:Beat`, `XUẤT MIX (WAV 24-bit / Stems)`.
- **Khay Timeline Multitrack (8–16 tracks):**
  - **Audio Track:** kéo thả WAV/MP3, thu mic trực tiếp, nhấp mở `ZAI ĐIỆU` chỉnh nốt trên clip.
  - **Instrument / MIDI Track:** gắn sẵn 1 instance `BepAnhTrung2Processor` (Sampler / `.sfz` / nhạc cụ dân tộc), chứa MIDI Clip do người dùng vẽ hoặc AI soạn qua `BepAnhTrungMCP`.
  - Hỗ trợ Snap lưới nhịp (`1/4, 1/8, 1/16`), cắt/xoá/nhân bản clip, Volume/Pan/Mute/Solo, màu track tự động (`TrackClassifier`) & Bus VCA (`VOCAL/DRUMS/BASS/MUSIC/FX`).
- **Khay Chi tiết phía dưới (Tabbed Dock):**
  - Chọn track → chuyển 1 click giữa `Bếp Anh Trung 1 (Mix Rack)`, `Bếp Anh Trung 2 (Sampler / Piano Roll)`, `ZAI ĐIỆU`, `Không gian 3D`, `Mix Overview / VCA`.
  - Chọn `Master` → chuỗi Master BAT1 (`YT -14 / SP -10 / CLB -8`, Loudness LUFS, Frequency Map).
- **Audio Graph & PDC:**
  - **Automatic PDC (Plugin Delay Compensation):** tự động căn trễ giữa mọi track (đặc biệt khi 1 track bật `PitchCorrection` `42.7 ms` và track trống `0 ms`).
  - Auto-sleep track im lặng + tính năng Freeze track thành WAV tạm.
- **Định dạng dự án (`.batproj`):** XML/ZIP lưu timeline, MIDI clip, đường dẫn tương đối file WAV, trạng thái BAT1 & BAT2 của từng track.
