# 011-03: Thử với người ngồi thật, sáng 24/12/2026

Bản `5693855` (D-035), 11:03–11:36, ban ngày. Số liệu: `tools/live_log.py` (từng khung, 25 phút) và máy ghi chuyến (từ lúc bật máy).

## 1. Loa câm vì dây tuột

Người dùng báo "còi hiện tại đang không kêu". Log thì cho thấy máy đã ra lệnh kêu đủ 5 lần. Cắm chặt lại dây loa là nghe được. **Máy không có cách nào tự biết
loa có kêu hay không.** Cách kiểm tra duy nhất là nghe 3 bíp lúc bắt đầu canh; đã ghi vào README.

## 2. Nhắm mắt thật (SC-005): báo đủ 9/9

| Lúc | Mắt trông nhắm tới lúc báo | Số đọc trung bình |
|---|---|---|
| 11:13:14 | 1,55 giây | 0,89 |
| 11:13:26 | **4,08 giây** (chưa chắc) | 0,64 |
| 11:13:34 | 1,55 | 0,95 |
| 11:13:53 | 1,60 | 0,74 |
| 11:14:00 | **4,08** (chưa chắc) | 0,75 |
| 11:15:56 | 1,74 | 0,95 |
| 11:16:45 | 1,56 | 0,88 |
| 11:17:27 | 1,55 | 0,96 |
| 11:17:35 | 1,55 | 0,89 |

Sáu lần đầu là theo lời dặn, ba lần sau có vẻ là người dùng tự thử tiếp khi đã nghe được còi. Mở mắt là còi dừng ở cả 9 lần. Mới thử ban ngày; chưa thử
buổi tối và chưa thử không kính.

## 3. Báo nhầm lúc ngồi bình thường (SC-004): chưa đạt

Ngoài lúc thử, máy canh 17,4 phút và báo động **7 lần**, dồn hết vào 4 phút (11:18–11:22). 13,3 phút còn lại không kêu lần nào.

- 4 lần mặt hạ thấp 0,7–1,1 lần khoảng cách hai mắt, số đọc 0,7–0,97: nhìn xuống, có vẻ là lúc tìm nút RST trên board như được nhờ. Đáng lẽ máy chờ 6,5 giây
  (D-020). Nhưng camera vừa bị xoay mấy lần, máy so với những tư thế nhớ từ trước đó nên coi là ngồi bình thường hoặc gục đầu. Xoay camera xong thì phải
  khởi động lại board; đã ghi vào README.
- 3 lần số đọc 0,80–0,85 trong 2–5 giây khi camera đang nhìn thấp.

## 4. Chỗ đặt camera quyết định nhiều nhất

| Lúc | Mắt trong ảnh (hàng, trên 240) | Mắt mở đọc |
|---|---|---|
| 11:11, trước khi chỉnh | 38 | 0,49 |
| 11:12:32, vừa ngẩng camera lên | 48 | **0,04** |
| 11:19:32, camera lại nhìn thấp | 30 | 0,72 |

## 5. Đã thử trên số liệu, chưa đưa vào firmware

Mức mắt mở lấy ở 50 % thay cho 40 %, mức "chắc" ở 75 % thay cho 60 %: hai buổi ghi cũ còn 0 + 0 lần báo (đang là 1 + 1), ba lượt có nhãn không đổi, lái giả
lập vẫn sót 1 trong 12.703 giấc ngủ. Đổi lại người có mắt nhắm đọc khoảng 0,80 bị báo chậm hơn trung bình 0,5 giây. Với 7 lần báo sáng nay thì chỉ bớt được
một phần, nên chỉnh camera có ích hơn.
