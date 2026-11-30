# Hướng dẫn dùng Bếp Anh Trung

## Giao diện thiết bị

Mỗi module là một máy riêng: mặt máy sơn màu theo nhóm (Dynamics than chì, Tone đỏ, Space xanh men, Pitch tím, Rhythm vàng, Master nhôm), màn hình kính hiện module đang làm gì (đường nén, nhịp echo, đường cong nhịp, vòng tròn giọng bè...). Rê chuột lên mặt máy để xem mô tả ngắn. Kéo knob lên xuống, nháy đúp để về mặc định.

## Chuỗi module

- Dải ô phía trên là chuỗi xử lý, tín hiệu chạy từ trái sang phải.
- Bấm **+** để thêm module (chia theo nhóm). Module mới được chèn trước Limiter/Dither để khâu an toàn luôn ở cuối.
- Kéo một ô thả lên ô khác để đổi thứ tự. Nút **x** gỡ module khỏi chuỗi. Công tắc trong ô bật/tắt module (tắt thì tín hiệu đi thẳng, không click).
- Undo/Redo áp dụng cho cả thay đổi chuỗi.
- **Độ trễ**: Limiter (1,5 ms), De-noise (~21 ms), Pitch Correction, Formant Shift, Harmony (mỗi module ~43 ms) có look-ahead. DAW tự bù. Độ trễ không đổi khi bật/tắt hay bypass; chỉ đổi khi thêm/gỡ các module này khỏi chuỗi. Khi thu âm trực tiếp, nên gỡ các module có độ trễ.

## Chế độ Dẫn đường

Dành cho người không rành quy tắc mix. Mọi gợi ý dựa trên luật mix phổ biến, không phải AI.

| Công cụ | Ở đâu | Dùng thế nào |
| --- | --- | --- |
| Sắp xếp | Nút bên phải dải module | Module đặt sai thứ tự hiện viền cam và chữ "! THỨ TỰ" (rê chuột để xem lý do). Bấm Sắp xếp để xếp lại: sửa lỗi, cao độ, EQ, nén, màu tiếng, không gian, Limiter, Dither. Thêm module mới bằng + cũng tự vào đúng chỗ. |
| Đèn mức vào | Dưới núm Input | Xanh là tốt. Vàng "nhỏ" thì tăng Input, đỏ "quá to" thì giảm Input. |
| Cân âm lượng | Cuối cột bên phải | Bật để nghe trước và sau ở cùng độ to, tránh bị tai lừa là to hơn thì hay hơn. Tắt khi xuất bài. Không lưu vào project. |
| Tần số | Nút TẦN SỐ trên cùng | Phổ tần chia 7 vùng: Trầm, Ấm, Đục, Rõ lời, Chói, Xì, Sáng. So với mức thường gặp theo vai trò kênh (Vocal, Instrument, Bus, Master). Vùng cam, đỏ là đang thừa; bấm vào để EQ tự đặt điểm cắt, rồi chỉnh tiếp trong EQ. Ở vai trò Master: chọn thể loại (Pop, Cinematic, Hip-hop/Trap, EDM/House, Rock/Metal, Ballad/Acoustic) ở góc phải, sai lệch 3 dB đã báo, vùng xám là thiếu và bấm vào để EQ bù nhẹ. Ở Bus và Master còn kiểm tra trầm có mono không, gộp mono có mất tiếng không, có lệch pha không (quan trọng khi phát loa ngoài trời, sân khấu, club). |
| Gợi ý cân bằng | OVERVIEW, cột cuối | Lấy vocal chính làm mốc, so độ to từng kênh với mức thường gặp. Đặt tên kênh trong DAW có chữ kick, 808, snare, hat, pad, adlib... để gợi ý chính xác hơn. |

Mức thường gặp chỉ là điểm xuất phát. Tai anh vẫn là người quyết định cuối.

## Vai trò và preset

Ô preset trên thanh đầu đi theo module đang chọn. Bấm vào module nào, ô preset hiện pack của module đó ở trên (nút < > chuyển qua lại trong pack), phần dưới là preset cả chuỗi theo vai trò.

- Preset module: chỉ đổi thông số của module đó, không đụng tới module khác. Mỗi module có sẵn 3 đến 7 preset, cộng "Mặc định".
- Master cho loa ngoài trời, sân khấu: preset "Master - Loa ngoài trời, sân khấu" (trầm mono dưới 150 Hz, độ rộng 100%, dải 3 kHz nhỉnh lên cho tiếng đi xa, side dải cao bớt 1 dB).
- Preset cả chuỗi: nạp cả chuỗi module lẫn mọi thông số. Chọn vai trò (Vocal, Bus, Master) hoặc loại nhạc cụ (Kick, Snare, Hi-hat, 808, Bass, Guitar, Piano, Kèn đồng, Sáo, nhạc cụ dân gian...) trong ô đầu tiên để lọc. Loại nhạc cụ cũng đổi cách chấm bản đồ tần số và gợi ý cân bằng.
- Nút Lưu: chọn "Lưu cho <module>" để lưu preset riêng của module, hoặc "Lưu cả chuỗi". Preset của anh nằm trong Documents/Bep Anh Trung/Presets (preset module ở thư mục Modules).

| Vai trò | Preset có sẵn |
| --- | --- |
| Vocal | Rap cơ bản, Hook sáng, Auto-Tune cứng, Dân gian giữ luyến láy, Bè 4 giọng, Adlib mỏng, Điện thoại, Robot vocoder, Giọng dày (formant), Khử ồn phòng |
| Nhạc cụ | Kick (chắc, trap sâu, rock), Snare/Clap (giòn, phòng to, clap rộng), Hi-hat (sạch, nhún theo nhịp), Percussion, 808 (dày, distortion, sạch mono, bám nốt), Bass (tròn, rõ nốt), Guitar điện (clean, rock, metal), Guitar mộc, Piano/Keys, Synth lead, Pad, Dây, Kèn đồng (trumpet, jazz, sax), Sáo, Đàn tranh, Đàn bầu, Đàn nguyệt/tỳ bà, FX/Sample, Beat gọn, Trống đập mạnh |
| Bus | Bus trống keo dính, Bus beat nhường vocal, Bus nhạc cụ OTT nhẹ |
| Master | An toàn, Lớn (streaming), Theo bài tham chiếu |

## Sắp xếp chuỗi

Bấm "Sắp xếp" để vào chế độ sắp xếp: chuỗi tự xếp theo thứ tự chuẩn, khung chuỗi có viền cam, anh kéo module để chỉnh thêm. Bấm "Lưu thứ tự" (cùng nút đó) để lưu và thoát, hoặc "Hủy" để trả lại thứ tự cũ.

## Ghi chú từng module

| Module | Ghi chú |
| --- | --- |
| Pitch Correction | Chọn Key và Scale đúng bài. Natural: Speed càng lớn càng tự nhiên. Hard: kiểu Auto-Tune giật nốt. Ornament: chỉ kéo cao độ trung bình về nốt, giữ nguyên luyến láy, rung. Scale "Pentatonic" là ngũ cung. Bật MIDI rồi gửi nốt MIDI vào plug-in để ép đúng nốt. |
| Harmony | Interval tính theo bậc trong thang âm (2 = quãng 3, 4 = quãng 5, -7 = quãng 8 dưới). Mode Semitones: số nửa cung cố định. Mode MIDI: mỗi giọng hát nốt MIDI đang giữ (giọng 1 = nốt thấp nhất). |
| Vocoder | Giọng điều khiển tiếng synth. Carrier Pitch: synth tự theo cao độ giọng (Chord chọn hợp âm). MIDI: chơi nốt từ keyboard. Sidechain: dùng track synth gửi vào ngõ sidechain. Noise: giọng thì thầm. Sibilance giữ phụ âm s, x cho rõ lời. |
| Formant Shift | Formant âm: giọng dày, tối; dương: giọng mỏng. Pitch đổi cao độ, giữ formant. |
| Throw Delay | Auto: delay chỉ nghe khi ngừng hát (vang từ cuối câu). Throw: bật bằng automation đúng chữ cần ném. |
| Rhythm Duck | Tempo: nén theo phách của DAW. Sidechain: bật sidechain trong DAW, đưa kick vào. |
| Glue Comp | Ext SC dùng tín hiệu sidechain thay tín hiệu track. |
| Unmask | Đặt trên beat/bus. Cần một Bếp Anh Trung khác ở vai trò Vocal trong cùng project. Beat tự giảm đúng dải vocal đang dùng. |
| Reference Match | Bấm "Nạp bài tham chiếu" (WAV, AIFF, FLAC, MP3). Đường trắng là bài tham chiếu, xanh là track, cột cam là EQ đang áp. Amount quyết định mức áp. |
| De-noise | Tự học nền ồn, không cần bấm học. Reduction là mức giảm tối đa. |
| Dither | Đặt cuối chuỗi master khi xuất file 16 bit. |
| Mix Overview | Nút OVERVIEW: xem loudness, peak mọi Bếp Anh Trung trong project. Tên track lấy từ DAW (nếu DAW hỗ trợ). |
