# Feature 008: Mắt đeo kính, phóng to khuôn mặt, và sửa sau đánh giá độc lập (D-027, D-028, D-030, D-033)

**Nhánh:** `feature/008-glasses-eyes` (tách từ `feature/007-boot-button`) · **Ngày:** 2026-12-23
**Yêu cầu của người dùng:** "mình đang đeo kính nên không biết có thể làm cách nào để cho model mắt tốt hơn với người đeo
kính"; "làm thứ tự 1 2 đi, 3 4 không cần"; "ok giờ làm gì tiếp theo, xong lượt mắt kính nữa là thôi, xem có gì hay ho thì
thêm vào"; "bạn hãy làm từ đầu đến cuối, nếu cần đến tôi thì bỏ qua mai sẽ làm tiếp".

## Câu chuyện người dùng

- **US1 – Đeo kính vẫn được canh đúng (P1):** người đeo kính, buổi tối, quay đầu nhẹ vẫn được đọc mắt đúng như lúc nhìn
  thẳng.
- **US2 – Không có khoảng mù (P1):** đổi tư thế ngồi, mặt lúc thấy lúc không, có người ngồi cạnh, bấm nút lúc không nên
  bấm: người lái ngủ thì máy vẫn kêu.
- **US3 – Đo được khi không có ai (P2):** kiểm tra cả chuỗi nhận diện trên board bằng ảnh công khai, chạy được ban đêm.

## Yêu cầu

- **FR-001:** Mô hình mắt mới chỉ thay mô hình đang dùng khi tốt hơn trên lượt chụp nó chưa thấy và không kém hơn quá
  1 điểm phần trăm trên ảnh công khai (như SC-004 của spec 006).
- **FR-002:** Ô cắt mắt có thể đi theo chiều cao khuôn mặt khi đầu quay (`FACE_EYE_CROP_MAX_GROW`), vì quay đầu chỉ làm
  ngắn khoảng cách hai mắt.
- **FR-003 – Phóng to khuôn mặt** (`CONFIG_BRINGUP_FACE_ZOOM`, mặc định **tắt**): khi mặt đứng yên 0,4 giây, cảm biến chỉ
  đọc cửa sổ 1280×960 quanh mặt, mỗi mắt có thêm 1,6 lần điểm ảnh. Không tốn thêm thời gian tính, không đổi tốc độ khung.
  Mất mặt 0,5 giây thì trở lại toàn khung hình, nên góc nhìn không bị thu hẹp mãi (người dùng yêu cầu toàn góc nhìn ngày
  24/11). Chỉ phóng to mặt ở chỗ người lái. Vị trí mặt trong log luôn tính theo toàn khung hình.
- **FR-004:** Mắt luôn được đọc trong tối đa 1,5 giây kể từ khi thấy mặt, dù phóng to được hay không: báo động không bao
  giờ phụ thuộc vào việc phóng to.
- **FR-005 – Bơm ảnh qua USB** (`CONFIG_BRINGUP_DETECT_INJECT`, chỉ để thử): PC gửi ảnh công khai, board trả về số. Không
  bao giờ có ảnh của người dùng.
- **FR-006:** Các sửa đổi của D-028: tư thế lái theo chuyến đi, mặt người khác, hiệu chỉnh có giới hạn thời gian, độ trễ
  theo người lái, lỗi camera vĩnh viễn luôn nghe được.
- **FR-008 (D-033, thay luật của D-027):** Mỗi mắt được cả hai mô hình v2 và v4 đọc trên cùng ô ảnh, lấy trung bình; ngưỡng riêng là
  trung điểm giữa mắt mở và mắt nhắm lúc hiệu chỉnh. Thiếu một mô hình hoặc một mô hình tự kiểm tra sai thì báo lỗi như thiếu cả hai.
- **FR-010 (D-033):** Đầu người lái quay mạnh không được coi là mặt người khác: cỡ mặt so theo khoảng cách hai mắt **và** khoảng cách từ mắt
  xuống mũi, lấy số lớn hơn.
- **FR-009:** Quay đầu quá 0,25 so với lúc hiệu chỉnh thì mắt đọc là nhắm được giữ lại tối đa 5 giây như khi rời tư thế lái
  (D-030).
- **FR-007:** Lịch đo có nhãn không bắt đọc màn hình trong lúc đo: chỉ đọc ở bước chuẩn bị (3 bíp), lúc đo chỉ nghe bíp.

## Tiêu chí thành công

- **SC-001:** Mọi điểm của lượt đánh giá có bài kiểm tra đỏ trên bản cũ và xanh trên bản mới.
- **SC-002:** Board: cửa sổ phóng to nằm đúng chỗ, không khung nào vỡ khi AI đang chạy; chạy liên tục nhiều giờ không cảnh
  báo.
- **SC-003:** Ảnh công khai qua board: thấy mặt và đọc mắt đúng từ 95 % trở lên ở khoảng cách dùng thật.
- **SC-004 (cần người):** cùng một người, cùng kính, cùng ánh sáng: bản có phóng to đọc mắt khi quay đầu tốt hơn bản không
  phóng to (`tools/scenarios/poses_eval.txt`). Chỉ bật mặc định khi đạt. **Kết quả 2026-12-23:** sai trung bình gần như nhau, không bật
  (`reports/008-glasses/04-day-run.md`).

## Ngoài phạm vi

- Đổi chỗ đặt camera, đèn hồng ngoại: người dùng không cần.
