# Hướng dẫn dùng TT Mix

## Chuỗi module

- Dải ô phía trên là chuỗi xử lý, tín hiệu chạy từ trái sang phải.
- Bấm **+** để thêm module (chia theo nhóm). Module mới được chèn trước Limiter/Dither để khâu an toàn luôn ở cuối.
- Kéo một ô thả lên ô khác để đổi thứ tự. Nút **x** gỡ module khỏi chuỗi. Công tắc trong ô bật/tắt module (tắt thì tín hiệu đi thẳng, không click).
- Undo/Redo áp dụng cho cả thay đổi chuỗi.
- **Độ trễ**: Limiter (1,5 ms), De-noise (~21 ms), Pitch Correction, Formant Shift, Harmony (mỗi module ~43 ms) có look-ahead. DAW tự bù. Độ trễ không đổi khi bật/tắt hay bypass; chỉ đổi khi thêm/gỡ các module này khỏi chuỗi. Khi thu âm trực tiếp, nên gỡ các module có độ trễ.

## Vai trò và preset

Chọn vai trò (Vocal, Nhạc cụ, Bus, Master) để lọc preset. Preset nạp cả giá trị lẫn chuỗi module.

| Vai trò | Preset có sẵn |
| --- | --- |
| Vocal | Rap cơ bản, Hook sáng, Auto-Tune cứng, Dân gian giữ luyến láy, Bè 4 giọng, Adlib mỏng, Điện thoại, Giọng dày (formant), Khử ồn phòng |
| Nhạc cụ | 808 dày, 808 distortion, Beat gọn, Trống đập mạnh, Guitar rock, Guitar metal, Synth pump house |
| Bus | Bus trống keo dính, Bus beat nhường vocal, Bus nhạc cụ OTT nhẹ |
| Master | An toàn, Lớn (streaming), So bài tham chiếu |

## Ghi chú từng module

| Module | Ghi chú |
| --- | --- |
| Pitch Correction | Chọn Key và Scale đúng bài. Natural: Speed càng lớn càng tự nhiên. Hard: kiểu Auto-Tune giật nốt. Ornament: chỉ kéo cao độ trung bình về nốt, giữ nguyên luyến láy, rung. Scale "Pentatonic" là ngũ cung. Bật MIDI rồi gửi nốt MIDI vào plug-in để ép đúng nốt. |
| Harmony | Interval tính theo bậc trong điệu (2 = quãng 3, 4 = quãng 5, -7 = quãng 8 dưới). Mode Semitones: số nửa cung cố định. Mode MIDI: mỗi giọng hát nốt MIDI đang giữ (giọng 1 = nốt thấp nhất). |
| Formant Shift | Formant âm: giọng dày, tối; dương: giọng mỏng. Pitch đổi cao độ, giữ formant. |
| Throw Delay | Auto: delay chỉ nghe khi ngừng hát (vang từ cuối câu). Throw: bật bằng automation đúng chữ cần ném. |
| Rhythm Duck | Tempo: nén theo phách của DAW. Sidechain: bật sidechain trong DAW, đưa kick vào. |
| Glue Comp | Ext SC dùng tín hiệu sidechain thay tín hiệu track. |
| Unmask | Đặt trên beat/bus. Cần một TT Mix khác ở vai trò Vocal trong cùng project. Beat tự giảm đúng dải vocal đang dùng. |
| Reference Match | Bấm "Nạp bài tham chiếu" (WAV, AIFF, FLAC, MP3). Đường trắng là bài tham chiếu, xanh là track, cột cam là EQ đang áp. Amount quyết định mức áp. |
| De-noise | Tự học nền ồn, không cần bấm học. Reduction là mức giảm tối đa. |
| Dither | Đặt cuối chuỗi master khi xuất file 16 bit. |
| Mix Overview | Nút OVERVIEW: xem loudness, peak mọi TT Mix trong project. Tên track lấy từ DAW (nếu DAW hỗ trợ). |
