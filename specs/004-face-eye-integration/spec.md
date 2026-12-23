# Feature Specification: Nhận diện mặt và mắt trên thiết bị, nối vào cảnh báo

**Feature Branch**: `feature/004-face-eye-integration`

**Created**: 2026-12-14

**Status**: Draft

**Input**: Đưa pipeline đã chứng minh ở spike 003 (tìm mặt, phân loại mắt mở/nhắm) vào firmware chính, thay đầu vào giả lập của feature 002 bằng quan sát thật từ camera. Giữ camera không vỡ khung khi AI chạy (D-017), không lưu ảnh (D-009), báo lỗi tường minh (D-007).

## Clarifications

### Session 2026-12-14

- Q: Khi tài xế đang nhắm mắt (đã bíp) mà gục đầu làm camera mất mặt, thiết bị làm gì? → A: Chuyển KHÔNG THẤY MẶT và tắt còi như feature 002. Nếu mất mặt kéo dài 5 giây (cấu hình được) sau một đợt nhắm đang báo, thiết bị kêu một mẫu riêng, khác NGHI NGỜ, BÁO ĐỘNG và LỖI CAMERA, cho đến khi thấy lại mặt; mẫu này cũng kêu tối đa 1 phút (D-006, D-018).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Cảnh báo ngủ gật từ camera thật (Priority: P1)

Tài xế ngồi trước thiết bị, camera đặt ngang hoặc thấp hơn tầm mắt. Thiết bị tự tìm mặt, nhận ra mắt mở hay nhắm và đưa kết quả vào bộ cảnh báo của feature 002. Khi mắt nhắm liên tục, thiết bị bíp nhẹ rồi báo động; khi mở mắt thì im.

**Why this priority**: Đây là chức năng chính của thiết bị (D-002). Các phần khác chỉ hỗ trợ nó.

**Independent Test**: Người thử (có thể đeo kính) ngồi trước board và làm theo một lịch nhắm/mở có báo trước: mở mắt nhìn camera, hai lần nhắm 4 giây cách nhau 14 giây, 8 giây chớp mắt tự do, rồi 60 giây mở mắt. Đối chiếu log trạng thái và quan sát còi/LED.

**Acceptance Scenarios**:

1. **Given** người thử mở mắt nhìn camera, **When** họ nhắm mắt liên tục 4 giây, **Then** thiết bị chuyển NGHI NGỜ rồi BÁO ĐỘNG; mốc báo động không trễ quá 0,5 giây so với 1,5 giây tính từ lúc mắt thật sự nhắm.
2. **Given** đang báo động, **When** người thử mở mắt, **Then** còi tắt theo hành vi của feature 002 (trong 100 ms sau khi quan sát mắt mở được đưa vào).
3. **Given** người thử mở mắt và chớp mắt tự nhiên, **When** chạy 60 giây, **Then** không có báo động.
4. **Given** người thử đeo kính cận, **When** chạy lịch trên, **Then** kết quả đạt cùng tiêu chí như không đeo kính.

---

### User Story 2 - Không thấy mặt, khung vỡ và lỗi bộ nhận diện (Priority: P2)

Khi không thấy mặt, khi khung ảnh bị vỡ, hay khi mô hình không nạp được, thiết bị không được đoán mò mắt mở/nhắm. Mỗi tình huống có trạng thái riêng hoặc báo lỗi tường minh như feature 002.

**Why this priority**: Spike 003 cho thấy ảnh vỡ khi AI chạy làm mọi phép phân loại sai (D-017). Mất mặt và lỗi mô hình phải được báo, không im lặng (D-007).

**Independent Test**: Che camera hoặc rời khỏi khung hình; build có giả lập khung vỡ và giả lập lỗi nạp mô hình; đối chiếu log và mẫu còi/LED.

**Acceptance Scenarios**:

1. **Given** đang thấy mặt, **When** không còn mặt trong khung hình quá 2 giây, **Then** thiết bị gửi KHÔNG THẤY MẶT cho bộ cảnh báo; khi mặt quay lại, việc đếm nhắm bắt đầu lại từ quan sát mới.
2. **Given** camera đang chạy, **When** một khung bị phát hiện là vỡ, **Then** khung đó không được dùng để quyết định mắt mở/nhắm; nếu khung vỡ kéo dài theo ngưỡng cấu hình, thiết bị báo LỖI CAMERA với mã và nguyên nhân.
3. **Given** thiết bị khởi động, **When** mô hình mặt hoặc mắt không nạp được hoặc tự kiểm tra thất bại, **Then** thiết bị báo lỗi tường minh với mẫu lỗi của feature 002 và không báo "tỉnh" giả.

---

### User Story 3 - Đo đạc trên bàn thử, không lưu ảnh (Priority: P3)

Người phát triển chạy một chế độ thử có nhãn (có tín hiệu báo trước khi nhắm và mở) để đo tốc độ, tỉ lệ thấy mặt và độ chính xác mắt mở/nhắm, chỉ bằng số liệu trong log.

**Why this priority**: Cần số liệu để chốt ngưỡng (D-005) và so sánh mô hình, nhưng không làm thay đổi đường cảnh báo.

**Independent Test**: Chạy chế độ thử có nhãn và một công cụ chấm log trên PC; kiểm tra log không chứa byte ảnh.

**Acceptance Scenarios**:

1. **Given** chế độ thử có nhãn, **When** chạy xong lịch, **Then** log có tốc độ khung, tỉ lệ thấy mặt, phân bố điểm mắt theo nhãn và độ chính xác cân bằng ở ngưỡng hiện tại.
2. **Given** bất kỳ chế độ nào, **When** kiểm tra log và bộ nhớ ngoài, **Then** không có ảnh hay vùng ảnh mặt nào được lưu hoặc gửi đi.

### Edge Cases

- Mặt bị che một phần (tay, điện thoại) hoặc cúi đầu nhiều: không thấy mặt hoặc độ tin thấp phải được xử lý như KHÔNG THẤY MẶT, không phải mắt mở.
- Tài xế đang nhắm mắt thì gục đầu làm mất mặt: chuyển KHÔNG THẤY MẶT, tắt còi; nếu không thấy lại mặt trong 5 giây thì kêu mẫu "mất mặt sau khi nhắm" riêng (FR-013).
- Kính phản sáng làm một mắt không đọc được: dùng mắt còn lại hoặc coi là không chắc chắn, không tự suy ra mắt nhắm.
- Hai khuôn mặt trong khung (hành khách): chọn mặt lớn nhất, gần tâm nhất.
- Ánh sáng thay đổi nhanh (đi qua bóng cây): không tạo chuỗi quan sát nhắm giả đủ dài để báo động.
- Camera đặt sai góc (chỉ thấy trần): thiết bị ở KHÔNG THẤY MẶT, không báo động, có log để chỉnh góc.
- Bộ nhận diện chậm bất thường (một khung quá lâu): không chặn bộ cảnh báo và không làm camera mất khung.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: Hệ thống MUST tìm mặt tài xế và các điểm mắt trên mỗi khung được xử lý, hoàn toàn trên thiết bị (D-002).
- **FR-002**: Hệ thống MUST phân loại mỗi mắt là mở hay nhắm và kết hợp hai mắt thành một quan sát mắt mở/nhắm cho mỗi khung; ngưỡng quyết định và độ trễ (hysteresis) đặt tại một nơi cấu hình (D-005).
- **FR-003**: Hệ thống MUST đưa quan sát MỞ, NHẮM và KHÔNG THẤY MẶT vào bộ cảnh báo feature 002 theo cùng hợp đồng quan sát; bộ cảnh báo giữ nguyên các mốc 0,75 s / 1,5 s, giới hạn còi 1 phút và hành vi tắt còi.
- **FR-004**: Hệ thống MUST coi mặt không thấy liên tục quá 2 giây là KHÔNG THẤY MẶT; mất mặt ngắn hơn không được tính là mở hay nhắm.
- **FR-005**: Hệ thống MUST phát hiện khung ảnh vỡ khi AI đang chạy, bỏ khung vỡ khỏi quyết định, và báo LỖI CAMERA khi khung vỡ kéo dài theo ngưỡng cấu hình (D-007, D-017).
- **FR-006**: Hệ thống MUST báo lỗi tường minh khi mô hình không nạp được hoặc tự kiểm tra thất bại, dùng mẫu lỗi của feature 002 với mã riêng.
- **FR-007**: Hệ thống MUST xử lý ít nhất 10 khung/giây khi có mặt trong khung hình, và việc nhận diện MUST NOT chặn bộ cảnh báo hay làm camera mất khung (D-015).
- **FR-008**: Hệ thống MUST NOT lưu hoặc gửi ảnh, vùng ảnh hay video khuôn mặt; log chỉ chứa số liệu (D-009). Chế độ chẩn đoán có ảnh của spike (D-016, đã đóng) MUST NOT có trong firmware chính.
- **FR-009**: Hệ thống MUST có chế độ thử có nhãn trên bàn, ghi tốc độ, tỉ lệ thấy mặt và độ chính xác mắt theo nhãn; chế độ này tắt trong bản thường.
- **FR-010**: Mô hình mặt và mắt MUST được ghim phiên bản và nhúng trong firmware; mô hình mắt chỉ được huấn luyện từ dữ liệu công khai, không dùng ảnh người dùng.
- **FR-011**: Đầu vào giả lập của feature 002 MUST vẫn dùng được ở chế độ bàn thử và MUST NOT ghi đè lỗi camera thật.
- **FR-013**: Khi mặt mất trong lúc một đợt nhắm đang ở NGHI NGỜ hoặc BÁO ĐỘNG, hệ thống MUST chuyển KHÔNG THẤY MẶT và tắt còi ngay. Nếu mặt vẫn mất sau một khoảng cấu hình (mặc định 5 giây), hệ thống MUST phát một mẫu còi và LED riêng, khác mọi mẫu khác, tối đa 1 phút, và dừng ngay khi thấy lại mặt. Mất mặt khi mắt đang mở không gây mẫu này (D-018).
- **FR-014** *(từ D-034, 2026-12-23: chỉ khi giữ nút BOOT hoặc có lệnh trên bàn thử; lúc khởi động máy tự canh, xem spec 011)*: Khi khởi động (và khi có lệnh hiệu chỉnh trên bàn thử), sau khi thấy mặt, hệ thống MUST hiệu chỉnh ngưỡng mắt theo người lái (D-019):
  - 1 bíp dài, mở mắt 5 giây.
  - 2 bíp, nhắm mắt 2 giây.
  - 3 bíp, xong.

  Ngưỡng là trung bình của median p(nhắm) khi mở và khi nhắm, kẹp trong [0,20; 0,80]. Hiệu chỉnh hỏng MUST phát tín hiệu lỗi và làm lại, tối đa 3 lần, rồi dùng 0,80. Trong lúc hiệu chỉnh hệ thống MUST NOT phát báo động; giám sát bắt đầu 1 giây sau 3 bíp.
- **FR-015**: Hệ thống MUST lấy tư thế chuẩn khi hiệu chỉnh và xếp mỗi khung có mặt thành BÌNH THƯỜNG, RỜI TƯ THẾ hoặc GỤC ĐẦU (D-020). Khi RỜI TƯ THẾ, mắt trông nhắm MUST được giữ lại tối đa 5 giây rồi tính là nhắm (không bao giờ chặn hẳn báo động), và một lần nhắm chưa tới 0,7 giây MUST bị huỷ vào lần giữ đó; lần nhắm đã kéo dài từ 0,7 giây vẫn tính tiếp; GỤC ĐẦU MUST NOT làm huỷ. Mở mắt luôn được ghi nhận.
- **FR-012**: Phạm vi: ban ngày, nguồn USB, bàn thử (D-010, D-011, D-012). Cảnh báo sớm PERCLOS, phát hiện gật đầu và ngáp không thuộc feature này.

### Key Entities

- **Quan sát khuôn mặt**: có mặt hay không, vị trí mặt, các điểm mắt/mũi/miệng, độ tin, thời điểm.
- **Quan sát mắt**: điểm nhắm của mỗi mắt, kết quả kết hợp (mở/nhắm/không chắc), khung có hợp lệ không.
- **Tình trạng khung**: hợp lệ hay vỡ, chuỗi khung vỡ liên tiếp.
- **Cấu hình nhận diện**: ngưỡng mắt, hysteresis, thời gian chờ mất mặt, ngưỡng khung vỡ.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: Khi người thử nhìn camera, thiết bị thấy mặt ở ít nhất 98% số khung, xử lý ít nhất 10 khung/giây, và 0% khung vỡ được dùng để quyết định.
- **SC-002**: Trong chế độ thử có nhãn (người thử đeo kính và không đeo kính), độ chính xác cân bằng mắt mở/nhắm ở ngưỡng cấu hình đạt ít nhất 95%.
- **SC-003**: Theo lịch thử của US1, 100% lần nhắm 4 giây gây báo động, mốc báo động không quá 3,5 giây sau tín hiệu nhắm (gồm thời gian phản ứng); 0 lần báo động trong 8 giây chớp mắt tự do và 60 giây mở mắt.
- **SC-004**: Chạy 125 giây mở mắt nhìn camera: 0 báo động, báo cáo camera không có khung lỗi, bộ cảnh báo không bị trễ quá 60 ms.
- **SC-005**: Rời khung hình: KHÔNG THẤY MẶT trong vòng 2,5 giây; quay lại: thấy mặt và trạng thái tỉnh trong vòng 1 giây.
- **SC-007**: Nhắm mắt đến BÁO ĐỘNG rồi rời khỏi khung hình: còi tắt trong 100 ms sau quan sát KHÔNG THẤY MẶT; mẫu "mất mặt sau khi nhắm" bắt đầu 5 giây ± 0,1 giây sau đó và dừng trong 100 ms khi thấy lại mặt; rời khung khi mắt mở không gây mẫu này.
- **SC-008**: Hiệu chỉnh trên board cho ngưỡng nằm giữa mức mở và mức nhắm đo được; với ngưỡng đó, chế độ thử có nhãn đạt SC-002 cả khi đeo kính và không đeo kính. Logic hiệu chỉnh có test PC cho các trường hợp thiếu khung, chênh lệch nhỏ, mất mặt giữa chừng và hết lượt thử.
- **SC-009**: Trong bài thử tư thế: các bước liếc điện thoại trước ngực, trên đùi và chồm người không gây báo động; bước nhắm mắt ngồi thẳng, giả gục đầu ngủ và nhìn điện thoại liên tục 12 giây vẫn gây báo động. Logic tư thế có test PC cho từng tiêu chí, các ngoại lệ gục đầu, mốc huỷ 0,7 giây và giới hạn giữ 5 giây.
- **SC-006**: Giả lập lỗi nạp mô hình và chuỗi khung vỡ: mẫu lỗi bắt đầu trong 100 ms sau khi chốt lỗi, có mã và nguyên nhân trong log.

## Assumptions

- Pipeline và số liệu của spike 003 là điểm xuất phát: bộ tìm mặt ESP-DL MSR+MNP có bám mặt, CNN mắt v2 (ngưỡng 0,80, trễ 0,10), copy mode camera 20 MHz (D-004, D-017).
- Camera đặt ngang hoặc thấp hơn tầm mắt, mặt gần chính diện, cách 40–60 cm; người thử không cầm vật che mặt.
- Ngưỡng 0,80 và thời gian chờ mất mặt 2 giây là giá trị khởi đầu, chốt lại bằng chế độ thử có nhãn.
- Feature 002 đã hoàn thành và là đích của quan sát; nút tắt còi vật lý vẫn để sau.
- Chưa thử khi lái xe; không dùng trên đường thật (D-012).
