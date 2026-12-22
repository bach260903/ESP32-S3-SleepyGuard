# 006 T009: bài thử ngáp có nhãn trên board, lượt 1 (2026-12-22 22:20, một người, buổi tối)

Bản `sdkconfig.yawn`, `tools/scenarios/yawn_eval.txt`, đọc bằng `tools/check_yawn_log.py`. Log chỉ có số.

**Ngáp: ĐẠT.** 3/3 cái ngáp được đếm (5,6 s; 1,9 s; 3,6 s), 0 đếm nhầm.

| Bước | Khung có p ≥ 0,6 | Đoạn liên tục dài nhất có p ≥ 0,6 |
|---|---|---|
| Ngậm miệng (7 bước) | 0 % | 0 ms |
| Ngáp (3 bước) | 85 %, 20 %, 47 % | 3.556 ms |
| Đếm số, đọc tên món (2 bước) | 20 %, 10 % | 406 ms |
| Cười (1 bước) | 6 % | 180 ms |

Khi nói có lúc miệng mở đủ để mô hình cho p cao, nhưng chỉ dưới 0,5 s; ngưỡng tối thiểu 1,5 s của `yawn_detect` loại hết.
Cái ngáp thứ hai chỉ dài 1,9 s, gần ngưỡng này.

**Mắt: hai vấn đề.**
- Bước cười: mắt nheo, p(nhắm) 0,85–0,99 trong 1,8 s nên có một BÁO ĐỘNG giả (tắt sau 0,2 s khi mắt mở lại).
- Hiệu chỉnh hỏng cả 3 lần (`separation`): trong bước "nhắm mắt" p(nhắm) vẫn khoảng 0,1, nên dùng ngưỡng mặc định 0,8.
  Không biết chắc người thử có nhắm mắt lúc đó không. Khung nhãn mắt mở có p trung vị 0,29 và 6,8 % khung vượt 0,8.

Kết luận: phần ngáp dùng được cho người này; mô hình mắt cần dữ liệu từ chính camera này (D-024), gồm cả lúc cười.
Giới hạn: một người, một lượt, một điều kiện ánh sáng; SC-003 phần YawDD chưa làm.
