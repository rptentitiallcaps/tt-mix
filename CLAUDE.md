# Bếp Anh Trung (trước là TT Mix): hướng dẫn cho Claude

Người dùng là đạo diễn, rapper ở Việt Nam, không viết code. Claude viết toàn bộ code; người dùng nghe thử trên Windows. Trả lời tiếng Việt, ngắn, không emoji, hỏi xác nhận trước khi làm việc ngoài phạm vi đã giao.

Đặc tả là nguồn sự thật: https://claude.ai/artifact/75st5ZHn415YZZJNPhNRrZ (lộ trình, module, quyết định đã chốt).

## Quy tắc kỹ thuật

- Audio thread (`processBlock` và mọi thứ trong `Source/dsp/`): không cấp phát bộ nhớ, không khóa, không I/O. Cấp phát trong `prepare`.
- Ngoại lệ có kiểm soát: khi host báo xuất offline (`isNonRealtime`) và processBlock không chạy trên message thread, Bếp Anh Trung 2 được chờ tối đa 5 s cho kit nạp xong (`KitModel::outstandingLoads`). Phát thời gian thực không bao giờ chờ.
- Code DSP nằm trong `Source/dsp/`, không include header UI, để test được trong `TTMixTests`.
- Mỗi module DSP mới phải có test trong `Tests/DspTests.cpp`.
- Tham số mới khai báo trong `ModuleInfo` của module (Parameters.cpp tạo `ParameterID{id, 1}`); không đổi ID đã phát hành (làm hỏng project cũ của người dùng).
- Thông số thay đổi phải được làm mượt (không click khi vặn knob).
- Độ trễ báo cho DAW phải cố định, kể cả khi bypass hay tắt module. Chỉ được đổi khi thêm/gỡ module có look-ahead khỏi chuỗi.
- Module mới: kế thừa `ModuleDsp`, khai báo `ModuleInfo` trong `Source/dsp`, thêm vào `ModuleRegistry.cpp`; key và ID tham số không đổi sau khi phát hành.
- Chữ tiếng Việt trong code C++: dùng `juce::String::fromUTF8` với escape UTF-8.
- Chỉ lấy chức năng từ plug-in thương mại; không chép giao diện, tên, preset.
- Tên hiển thị "Bếp Anh Trung" (file và DAW: "Bep Anh Trung"). Không đổi PLUGIN_CODE, PLUGIN_MANUFACTURER_CODE, tên target CMake hay tag state "TTMixState": project cũ cần chúng.
- Font giao diện: Be Vietnam Pro (OFL, nhúng từ Resources/Fonts qua BinaryData). Dùng `hudFont (size, bold)`; bold = SemiBold cho chữ nổi bật. Không dùng font hệ thống.
- Preset module: pack nằm trong `Source/dsp/ModulePresets.cpp` (test kiểm ID, khoảng giá trị). Module mới cần ít nhất 3 preset.
- Giao diện v2: mỗi module là một thiết bị (Source/ui/Device): họ màu theo key, màn hình DeviceScreen vẽ từ tham số. Module mới cần thêm vào familyOf và một nhánh vẽ trong DeviceScreen::drawModule.

## Bếp Anh Trung 2 (sampler, VSTi)

- Kế hoạch đã duyệt (Claude Doc): https://claude.ai/artifact/TxxUKcJDzyvkpPdw3ggKJn. Mockup: thư mục dự án bep-anh-trung-2/.
- Target CMake `BepAnhTrung2`, PLUGIN_CODE `Bat2`, tag state `BepAnhTrung2State`, file/DAW "Bep Anh Trung 2". Không đổi sau khi phát hành.
- Code ở `Source/sampler/`; DSP sampler ở `Source/sampler/dsp/` (không include UI, test trong `TTMixTests`).
- Lõi chung: `BepCoreDsp` (Source/dsp) và `BepCoreUi` (LookAndFeel + font) là thư viện INTERFACE, mỗi plug-in tự biên dịch.
- Đầu ra: 1 stereo chính + 15 stereo phụ (khai báo từ đầu, không đổi).
- Sample đọc trực tiếp từ folder pack trên máy (stream từ ổ), kit chỉ lưu đường dẫn. Audio thread không đọc đĩa.
- UI: chỉ ghi tên nút, tên knob, giá trị; không có dòng hướng dẫn cố định (tooltip một dòng nếu cần).

## Kiểm tra trước khi đẩy

1. `cmake --build build` không có warning mới từ `Source/`.
2. `TTMixTests` đạt toàn bộ.
3. GitHub Actions (Windows) xanh, gồm pluginval strictness 10 cho cả 2 plug-in.
