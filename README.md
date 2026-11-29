# TT Mix

Plug-in mixing all-in-one (VST3, Windows) của tai thủng studio. Mỗi instance chọn một vai trò (Vocal, Nhạc cụ, Bus, Master) và chạy một chuỗi module xử lý kéo thả được thứ tự.

Đặc tả đầy đủ: [Khung tổng thể plug-in mixing all-in-one](https://claude.ai/artifact/75st5ZHn415YZZJNPhNRrZ).

## Trạng thái: giai đoạn 1 (nền tảng)

| Thành phần | Có gì |
| --- | --- |
| EQ | 8 band: HP, low shelf, 4 peak, high shelf, LP; đường cong đáp tuyến trực quan |
| Compressor | Threshold, ratio, attack, release, knee, makeup, mix (nén song song) |
| Limiter | Look-ahead 1,5 ms, input, ceiling, release; không vượt ceiling |
| Loudness | Momentary, short-term, integrated (LUFS, chuẩn EBU R128), true peak |
| Chuỗi | Kéo thả để đổi thứ tự EQ, Compressor, Limiter; bật tắt từng module |
| Chung | Input/output gain, đảo pha, mono, bypass giữ nguyên độ trễ, A/B, undo/redo |
| Preset | Preset có sẵn theo vai trò, lưu preset riêng vào `Documents\TT Mix\Presets` |

Chưa có: AI Assistant, Vocal FX, các module giai đoạn 2 trở đi (xem đặc tả).

## Tải và cài

Mỗi lần đẩy code, GitHub Actions build bản Windows. Vào tab **Actions**, mở lần chạy mới nhất, tải `TTMix-Windows`. Hướng dẫn cài: [docs/CAI-DAT.md](docs/CAI-DAT.md).

## Build từ mã nguồn

Cần CMake 3.22+ và Visual Studio 2022 (Windows) hoặc GCC 11+/Clang (Linux). JUCE 8.0.9 được tải tự động.

```
cmake -S . -B build -DTTMIX_BUILD_TESTS=ON
cmake --build build --config Release
```

Chạy test DSP: `build/TTMixTests_artefacts/Release/TTMixTests`.

## Cấu trúc

```
Source/
  dsp/            Xử lý âm thanh, không phụ thuộc UI (EQ, Compressor, Limiter, LoudnessMeter)
  ui/             Giao diện (LookAndFeel, knob, meter, panel từng module)
  Parameters.*    Danh sách tham số và ID
  PresetManager.* Preset có sẵn và preset người dùng
  PluginProcessor.* Chuỗi xử lý, trạng thái, A/B
  PluginEditor.*  Cửa sổ plug-in
Tests/            Test DSP
```
