# Research: nhận diện mặt và mắt trong firmware chính

## R1 — Mô hình
- **Decision**: ESP-DL `human_face_detect` 0.5.3. MSR+MNP tìm mặt và 5 điểm; khi đã thấy mặt thì chỉ chạy MNP
  quanh khung cũ; ESPDet-Pico 224 làm dự phòng khi MSR+MNP trượt. CNN mắt v2 (60 nghìn tham số, int8, 5,3 ms
  mỗi mắt).
- **Rationale**: Đo trên chính board (spike 003, 14/12): thấy mặt 100%, tách mở/nhắm 99,8%, cảnh báo đúng cả
  hai lần nhắm, 0 báo nhầm. v3 không tốt hơn mà chậm gấp ba (D-004).
- **Alternatives**: PFLD 68 điểm (khoảng 519 ms, khoảng 3 FPS); tự train bộ tìm mặt; một CNN cho cả mặt và mắt.
  Cả ba đều chậm hơn hoặc thiếu dữ liệu.

## R2 — Chỗ chạy AI
- **Decision**: Trong camera worker, trước `esp_camera_fb_return`, qua một con trỏ hàm do `main` đăng ký.
- **Rationale**: Tránh chép 150 KB mỗi khung. Giữ `board_io` không phụ thuộc ESP-DL. Supervisor đã có sẵn đường
  sự kiện từng khung.
- **Alternatives**: task phân tích riêng nhận framebuffer qua hàng đợi (phức tạp khi phục hồi camera, giữ
  framebuffer lâu hơn); chép khung sang bộ đệm riêng (tốn bộ nhớ).

## R3 — Camera khi có tải
- **Decision**: Copy mode (PSRAM DMA tắt), XCLK 20 MHz, preset binning hiện có; kiểm khung vỡ trên mọi khung.
- **Rationale**: D-017: PSRAM DMA làm vỡ 85–98% khung khi AI chạy; copy mode là 0%.

## R4 — Quyết định mắt và mất mặt
- **Decision**: Ngưỡng 0,80, trễ 0,10, trung bình hai mắt; mất mặt dưới 2 s giữ trạng thái cũ; từ 2 s trở lên thì
  KHÔNG THẤY MẶT; sau đợt nhắm đang báo, 5 s mất mặt thì phát mẫu riêng (D-018).
- **Rationale**: Phát lại log spike bằng logic thật: ngưỡng 0,5–0,8 cho cùng kết quả cảnh báo, 0 báo nhầm; 0,9
  bỏ lỡ cảnh báo. 0,80 bớt báo nhầm khi nhìn xuống (spike 09/12).

## R5 — Tối ưu build
- **Decision**: Lấy cấu hình đã đo của spike: data cache 64 KB / 8 way / dòng 64 B, `COMPILER_OPTIMIZATION_PERF`,
  `SPIRAM_RODATA`, mô hình mặt trong flash rodata, bảng phân vùng app 6 MB.
- **Rationale**: Bench 07/12: nhanh hơn 26–38% cho cùng mô hình.
- **Risk**: `SPIRAM_RODATA` thêm lưu lượng PSRAM. Spike đã chạy cấu hình này cùng copy mode, 0% khung vỡ.

## R6 — Đo độ chính xác
- **Decision**: Chế độ thử có nhãn trong firmware. Loa phát tín hiệu theo lịch, log từng khung (chỉ số). PC
  chấm: tỉ lệ thấy mặt, FPS, độ chính xác cân bằng theo nhãn, ngưỡng tốt nhất.
- **Rationale**: Cách đã dùng ở spike. Không cần lưu ảnh (D-009); không đụng đường cảnh báo.
