# Bếp Anh Trung

Plug-in mixing all-in-one (VST3, Windows) của tai thủng studio. Mỗi instance chọn một vai trò (Vocal, Nhạc cụ, Bus, Master) và chạy một chuỗi module: thêm, gỡ, kéo thả thứ tự, bật tắt từng module.

Đặc tả đầy đủ: [Khung tổng thể plug-in mixing all-in-one](https://claude.ai/artifact/75st5ZHn415YZZJNPhNRrZ).

## Trạng thái: đủ khung chức năng (giai đoạn 1 đến 5), chờ nghe thử

AI Assistant (giai đoạn 6) và TT Sampler làm sau.

| Nhóm | Module |
| --- | --- |
| Cơ bản | EQ 8 band, Compressor, Limiter look-ahead |
| Vocal | Gate, De-esser, Breath Control, Doubler, De-noise |
| Cao độ | Pitch Correction (Natural, Hard, Ornament giữ luyến láy; ngũ cung; nốt MIDI), Formant Shift, Harmony 8 giọng (mặc định 4), Vocoder, Tracking EQ |
| Màu tiếng | Saturation (Tape, Tube, Hard, Fuzz), Amp Sim, Telephone / lo-fi |
| Không gian | Delay (theo nhịp, ping-pong, duck), Reverb |
| FX sáng tạo | Throw Delay, Rhythm Duck (theo nhịp hoặc sidechain), Rhythm Filter |
| Dynamics | Transient Shaper, Parallel Compression |
| Bus / Master | Glue Comp, Multiband (lên + xuống), M/S EQ, Stereo Imager, Unmask (liên kết track vocal), Reference Match, Dither |
| Chung | Loudness LUFS, Mix Overview mọi track, A/B, undo/redo (cả thay đổi chuỗi), preset theo vai trò, bypass giữ độ trễ |

Hướng dẫn dùng từng module: [docs/HUONG-DAN.md](docs/HUONG-DAN.md).

## Tải và cài

Mỗi lần đẩy code, GitHub Actions build bản Windows. Vào tab **Actions**, mở lần chạy mới nhất, tải `BepAnhTrung-Windows`. Hướng dẫn cài: [docs/CAI-DAT.md](docs/CAI-DAT.md).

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
  dsp/              Xử lý âm thanh, không phụ thuộc UI
    ModuleApi.h       Giao diện chung của module (tham số, process, độ trễ)
    ModuleRegistry.cpp  Danh sách mọi module
    *Modules.cpp      Các module theo nhóm; Pitch.* là bộ dò cao độ và PSOLA
  ui/               Giao diện HUD (LookAndFeel, widget, panel tự sinh, EQ, Reference Match, Mix Overview)
  InstanceHub.*     Liên kết các instance trong cùng project (Unmask, Mix Overview)
  Parameters.*      Tạo tham số từ danh sách module
  PresetManager.*   Preset có sẵn và preset người dùng
  PluginProcessor.* Chuỗi xử lý, trạng thái, A/B
  PluginEditor.*    Cửa sổ plug-in
Tests/              Test DSP
```

Thêm module mới: viết class kế thừa `ModuleDsp`, khai báo `ModuleInfo` (key, tham số với ID cố định), thêm vào `ModuleRegistry.cpp` và `CMakeLists.txt`, viết test trong `Tests/DspTests.cpp`. Giao diện tự sinh từ danh sách tham số.
