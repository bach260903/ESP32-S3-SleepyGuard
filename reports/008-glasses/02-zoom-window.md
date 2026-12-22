# 008-02: Cửa sổ phóng to của cảm biến (2026-12-22 23:54 – 2026-12-23 00:43)

**1. Cửa sổ có nằm đúng chỗ không** (`CONFIG_BRINGUP_VIEW_BENCH`): board đặt 8 cửa sổ ở các góc khác nhau rồi so ảnh thu
được với đúng phần đó của ảnh toàn khung (bản sao xám 80×60, không ảnh nào rời board).

| | Không chạy AI (`z01`) | AI chạy trên từng khung (`z02`) |
|---|---|---|
| Độ khớp ở đúng chỗ (1 = giống hệt) | 0,982–0,995 | 0,982–0,997 |
| Lệch vị trí | 0 ô, riêng cửa sổ thứ 5 lệch 1 ô (4 px) theo chiều dọc | như bên |
| Nếu cảm biến đếm cột hoặc hàng ngược lại (6 cửa sổ lệch tâm) | khớp kém hơn rõ: −0,67 đến 0,94 | như bên |
| Khung vỡ | – | 0/96 khung phóng to, 0/114 khung thường |
| Từ lúc đặt cửa sổ đến khung dùng được đầu tiên | 95–143 ms | |

Phòng tối (độ sáng trung bình 20/255) nên phép đo khung vỡ kém nhạy; độ khớp là bằng chứng chính.

**2. Chuyển động đầu thật** (chạy lại 5 log cũ có vị trí mắt, chỉ là số, qua `components/view_frame`): ở kiểu phóng to 94–99 %
thời gian; khoảng cách hai mắt tăng từ 24–30 px lên 38–48 px; mặt lọt ra ngoài cửa sổ 0–24 khung trong 1.500–3.100 khung có
mặt; lần mất mặt dài nhất do cửa sổ dưới 0,8 giây (ngưỡng KHÔNG THẤY MẶT là 2 giây).

**3. Chạy lâu, ghế trống** (`z03`, 40 phút, bản có phóng to, loa tắt): 0 cảnh báo, 0 lỗi, 5,56 khung/giây khi không có mặt (như
bản thường), vòng lặp còi trễ tối đa 21 ms.

**Chưa đo:** đọc mắt có tốt hơn không với người thật đeo kính (SC-004). Vì vậy phóng to vẫn **tắt** trong bản thường.
