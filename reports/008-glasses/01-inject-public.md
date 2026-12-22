# 008-01: Hơn 2.000 ảnh công khai chạy qua board, không cần người (2026-12-23, 00:46–00:58)

**Bản thử:** `CONFIG_BRINGUP_DETECT_INJECT`, mô hình mắt v2 và mô hình ngáp đang dùng. PC gửi từng ảnh qua USB, board chạy
đúng bộ dò mặt, cách cắt ô và mô hình của firmware thường rồi trả về số. 2.048/2.048 ảnh, 0 lần phải gửi lại, 0 cảnh báo,
0,34 giây mỗi ảnh. Log: `01-inject-v2.log` (chỉ có số).

**Ảnh:** khuôn mặt do máy tạo ra, có nhãn công khai, chỉ lấy phần chưa mô hình nào được học: closed-open-eyes (ODC-BY) và
yawning-people (MIT). `tools/make_inject_set.py` đặt mỗi ảnh vào cảnh như cảm biến nhìn thấy (độ nhoè ống kính, ánh sáng,
nhiễu), rồi cắt thành hai kiểu nhìn của cùng một khoảnh khắc: **toàn khung** và **phóng to** 1,6 lần (D-027).

| Ảnh | Mặt cách bao xa¹ | Ánh sáng | Thấy mặt: toàn khung / phóng to | Đọc đúng mắt mở | Đọc đúng mắt nhắm |
|---|---|---|---|---|---|
| Không kính (240 ảnh) | 27 px | thường | 96,6 % / 97,4 % | 100 % / 100 % | 100 % / 100 % |
| Không kính (240) | 27 px | tối | 96,2 % / 93,3 % | 100 % / 100 % | 99,2 % / 99,1 % |
| Không kính (240) | 20 px | thường | 97,5 % / 97,5 % | 100 % / 100 % | 100 % / 100 % |
| Có kính (62) | 27 px | thường | 100 % / 96,7 % | 97,5 % / 97,4 % | 100 % / 95,0 % |
| Có kính (62) | 27 px | tối | 91,8 % / 98,4 % | 97,5 % / 97,6 % | 100 % / 100 % |
| Có kính (62) | 20 px | thường | 98,4 % / 96,8 % | 97,6 % / 97,5 % | 94,7 % / 100 % |
| Ngáp và không ngáp (118) | 27 px | thường | 87,9 % / 94,8 % | không ngáp: 98,2 % / 96,4 % | đang ngáp: 95,6 % / 96,3 % |

¹ Khoảng cách hai mắt trong ảnh toàn khung. Người dùng ngồi thử đo được 24–30 px.

**Kết luận**

- Cả chuỗi trên board (tìm mặt → cắt mắt → đọc mắt) chạy đúng trên mặt lạ: thấy mặt 95,7 % (980/1.024) ở toàn khung,
  96,1 % (984/1.024) khi phóng to; trong số đó đọc mắt đúng 97–100 %. SC-003 đạt, trừ kính trong tối (91,8 % thấy mặt).
- Ảnh này **quá dễ** để thấy lợi ích của phóng to cho mắt: đã gần 100 % ở cả hai kiểu. Lợi ích duy nhất thấy được: mặt đang
  há to miệng được tìm thấy nhiều hơn (87,9 % → 94,8 %). Chỗ yếu thật (kính của người dùng, đèn buổi tối, quay đầu) phải đo
  với người thật.
- Bài này dùng làm phép thử lại mỗi khi đổi mô hình hoặc cách cắt ô: khoảng 12 phút, không cần ai.

**Chạy lại:** `python tools/make_inject_set.py --out build/board-run/inj/set1`, dựng bản `BRINGUP_DETECT_INJECT`, chạy
`tools/scenarios/inject_set1.txt`, rồi `python tools/check_inject_log.py <log> build/board-run/inj/set1.json`.
