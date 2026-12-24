# Feature 011: Tự bắt đầu canh, ngưỡng đi theo người lái, chưa chắc thì chờ (D-034, D-035)

**Nhánh:** `feature/011-auto-start` (tách từ `feature/010-trip-log`) · **Ngày:** 2026-12-23
**Yêu cầu của người dùng:** "làm việc tiếp theo"; trước đó: "việc ngưỡng thấp quá dẫn đến việc hay báo nhầm". Máy ghi chuyến của cùng ngày cho
thấy 5/5 lần bật máy ngoài các lượt đo đều hiệu chỉnh hỏng, vì không ai làm theo tiếng bíp.

## Câu chuyện người dùng

- **US1 – Lên xe là chạy (P1):** cấp điện, ngồi vào lái, nghe 3 bíp là máy đang canh. Không phải nhớ hay làm theo gì.
- **US2 – Ít báo nhầm trong đời thường (P1):** kính loá, trời tối, ngồi nhìn thấp thì máy tự nới ngưỡng; điều kiện tốt lại thì máy tự siết lại.
- **US3 – Vẫn hiệu chỉnh kỹ được (P2):** thử nhắm mắt mà còi không kêu thì giữ nút BOOT 2 giây, làm theo bíp như trước.

## Yêu cầu

- **FR-001:** Người lái ngồi yên (mắt không rời chỗ quá 0,35 khoảng cách hai mắt) 3 giây với mắt đọc là mở thì máy bắt đầu canh, lấy đó làm
  tư thế lái, và phát 3 bíp đúng một lần cho mỗi lần cấp điện.
- **FR-002:** Không có 3 giây như vậy trong 15 giây có đọc được mắt thì máy vẫn canh. Tư thế lái được lấy ngay khi có.
- **FR-003:** Mức mắt mở là mức 40 % của các số đọc với trọng số quên dần, hằng số 60 giây. Số đọc trong lúc mắt đang nhắm tính 1/4. Mặt người khác
  và lúc đang hiệu chỉnh không tính.
- **FR-004:** Ngưỡng = mắt mở + 0,60 × (mắt nhắm − mắt mở), kẹp trong [0,20; 0,80]. Mắt nhắm là 0,92 hoặc mức đo được khi hiệu chỉnh. Đổi
  ngưỡng không làm mất một lần nhắm đang tính.
- **FR-005:** Giữ nút BOOT: hiệu chỉnh hai bước như D-019. Hỏng 3 lượt hoặc không bắt đầu được trong 20 giây thì phát 1 bíp dài và giữ mức đang dùng.
- **FR-006:** Khuôn mặt lệch sang bên được so theo khuôn mặt lớn hơn trong hai lần, nên người lái ngồi lên gần camera hơn vẫn là người lái.
- **FR-007:** Log `EYE_LEVEL` và máy ghi chuyến ghi ngưỡng lúc bắt đầu và mỗi khi nó đổi từ 0,05 trở lên.
- **FR-008 (D-035):** Mắt vượt ngưỡng nhắm mà số đọc trung bình của lần đó (giây gần nhất) chưa tới "ngưỡng + 0,60 × (mắt nhắm − ngưỡng)" là
  **chưa chắc**: giữ lại 2,5 giây rồi mới tính là nhắm, báo động ở 4 giây. Từ mức đó trở lên thì tính ngay, báo động ở 1,5 giây.
- **FR-009 (D-035):** Chỉ số đọc "mở" mới kết thúc một lần chờ. Thời gian chờ của D-020 (cúi) và D-035 cùng tính từ lúc mắt bắt đầu trông như
  nhắm. Mắt không mở thì báo động muộn nhất sau 6,5 giây, bất kể tư thế và số đọc đổi thế nào. Còi đã kêu thì không rút lại.
- **FR-010 (D-035):** Lần chưa chắc mà mắt mở lại thì không kêu, không tính vào chớp dài, ngủ gật hay PERCLOS. Trang xem trực tiếp nói rõ máy đang chờ.

## Tiêu chí thành công

- **SC-001:** Mọi FR có test PC; cố tình cài lỗi vào mã thì test đều đỏ.
- **SC-002:** Chạy lại các lượt có nhãn đọc bằng hai mô hình: số lần nhắm bắt được không giảm, thời gian báo nhầm không tăng.
- **SC-003:** Board, có người ngồi, không làm theo bíp nào: bắt đầu canh trong 10 giây.
- **SC-004 (cần người):** một buổi ngồi làm việc bình thường từ 20 phút: ít hơn 3 lần báo nhầm mỗi giờ, không tính lúc cúi nhìn thấp quá 6,5 giây.
  *D-034 không đạt: 12 lần trong 16,5 phút (23/12). D-035: 7 lần trong 17,4 phút, chưa đạt; xem `reports/011-auto-start/03-morning-test.md`.*
- **SC-005 (cần người):** thử nhắm mắt 2 giây: còi kêu, có kính và không kính, ngày và tối.

## Ngoài phạm vi

- Tự đo mức mắt nhắm từ những lần chớp mắt.
