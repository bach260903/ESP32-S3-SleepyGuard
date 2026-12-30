# Nhật ký quyết định

Mỗi quyết định có mã `D-xxx`, trạng thái và ngày. Quyết định mới được thêm ở cuối;
quyết định bị thay thế thì đổi trạng thái thành `Superseded` và trỏ tới mã mới.

Các thư mục `specs/` và `spikes/` được nhắc tới bên dưới chỉ giữ trên máy; phần huấn luyện nằm ở `training/`.

Trạng thái: **Accepted** (đã chấp nhận) · **Open** (chưa chốt, cần kiểm chứng).

---

## D-001 – Phần cứng nền tảng
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Dùng board ESP32-S3 module N16R8 (16 MB flash, 8 MB PSRAM octal)
  và camera OV3660.
- **Board thực tế (xác nhận qua ảnh 2026-11-19):** board ESP32-S3 CAM có chữ in
  "ESP32-S3 WROOM", module ESP32-S3-N16R8, camera OV3660 cắm bằng đầu nối FFC,
  có khe thẻ nhớ (SD Card), hai cổng USB-C (USB-UART và USB-OTG). Nạp code và
  xem log qua cổng USB-UART. Bảng chân chính thức từ người bán vẫn chưa xác
  nhận; bảng chân vận hành bên dưới dựa trên phép thử với firmware thật.
- **Link sản phẩm do người dùng cung cấp:** https://vn.shp.ee/95xYYkgm
  → https://shopee.vn/product/1240998350/54851568148.
  Ngày 2026-11-19: đã xác định URL đích; Shopee chặn truy cập tự động nên
  chưa đọc được nội dung người bán và chưa xác nhận bảng chân.
- **Bảng chân thực nghiệm từ firmware cũ:** cấu hình trong bản sao lưu
  `firmware/main/camera_utils.cpp` và `firmware/sdkconfig` đã chạy trên board
  ESP32-S3 N16R8 + OV3660; `firmware/reports/board_selftest.log` ghi PID
  `0x3660`, khung 240×240 và `SELFTEST cam: PASS`. Đây là bằng chứng vận hành
  của cấu hình, không phải sơ đồ mạch chính thức. Ngày 2026-11-19 đã nạp lại
  firmware cũ trên chính board và đọc COM4: `healthy=1 sensor=OV3660`, FPS 6,2.
  Chi tiết GPIO và log mới ghi trong plan feature 001. Phép thử này dùng
  firmware cũ 240×240, chưa xác nhận firmware mới 320×240.
- **Đo trên board với firmware mới (2026-11-19):** `esp_psram_is_initialized()`
  trả `1`, `esp_psram_get_size()` trả thô **8 388 608 byte**; heap PSRAM còn
  trống **8 386 196 byte**. Flash vật lý báo **16 777 216 byte** (16 MB).
  Bằng chứng trong `reports/001-camera/01-psram-flash.log` và
  `reports/001-camera/02-phase1-check.md`. Probe mới nhận OV3660 PID `0x3660`
  và ba khung RGB565 320×240 hợp lệ trong `02-camera-probe.log`.
- **Luồng camera và phục hồi trên board (2026-11-21):** bản firmware feature 001
  chạy OV3660 320×240 qua USB-UART/CH343; log US1 125 giây và các ca US3 có
  khung hợp lệ thật sau deinit → init. Xem `reports/001-camera/04b-us1-tuned-125s.log`
  và `reports/001-camera/06-us3-check.md`. Bản thường cuối có 24 báo cáo,
  1 796 khung hợp lệ, `invalid=0` trong 125 giây; xem `07-final-check.md`.
- **Hệ quả:** Phải bật PSRAM chế độ octal và cấu hình flash 16 MB. Các chân GPIO
  mà PSRAM octal chiếm (khoảng GPIO35–37) không dùng được cho việc khác. Khi chọn
  chân cho còi, tránh các chân strapping (GPIO0, 3, 45, 46).

## D-002 – Mục tiêu chức năng
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Nếu mắt tài xế nhắm liên tục quá X giây thì phát còi cảnh báo.
  Xử lý hoàn toàn trên thiết bị.

## D-003 – Framework
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** ESP-IDF, cài qua tiện ích Espressif IDF cho VS Code.
- **Phiên bản ghim cho feature 001 (2026-11-19):** ESP-IDF **v5.5.2**,
  target `esp32s3`; component `espressif/esp32-camera` **==2.1.9**.
  `dependencies.lock` đã được lưu. **ESP-IDF v5.5.2 và esp32-camera 2.1.9
  đã xác nhận bằng build và chạy thật (2026-11-19)**; xem
  `reports/001-camera/01-build.txt` và `02-camera-probe.log`. Bản thường sau
  US3 build sạch với fault injection tắt và không có chuỗi scenario trong
  `.elf`/`.map`; xem `reports/001-camera/07-production-build.txt` và
  `07-production-binary-check.txt`. Bản thường được nạp và chạy trên board;
  xem `07-final-check.md`.
  Nguồn: https://github.com/espressif/esp-idf/releases/tag/v5.5.2 và
  https://components.espressif.com/components/espressif/esp32-camera/versions/2.1.9/dependencies.
- **Lý do:** Hỗ trợ camera, PSRAM và các thư viện AI của Espressif tốt nhất; build
  bằng dòng lệnh nên phù hợp với quy trình dùng agent.
- **Hệ quả:** Phải ghim (pin) phiên bản ESP-IDF cụ thể khi bring-up và ghi lại ở đây.
  Người làm chưa có kinh nghiệm vi điều khiển, nên mỗi feature phải nhỏ và có
  hướng dẫn chạy từng bước.

## D-004 – Cách phát hiện nhắm mắt
- **Trạng thái:** Accepted (hướng đi 2026-11-19; mô hình cụ thể 2026-12-14)
- **Quyết định:** Pipeline gồm phát hiện mặt → cắt vùng mắt → phân loại mắt mở/nhắm →
  bộ đếm thời gian nhắm.
- **Open:** Chưa chọn mô hình. Ứng viên: các thư viện ESP-DL / ESP-WHO của Espressif
  hoặc mô hình tự huấn luyện. Cần một spike nghiên cứu với tiêu chí: FPS tối thiểu và
  độ chính xác trên chính board này.
- **Hiệu năng camera ở 320×240 RGB565 (2026-11-20):** cấu hình ban đầu (một
  framebuffer, XCLK 10 MHz, PSRAM 40 MHz) đo 2,36–2,78 FPS. Sau khi tăng lần
  lượt XCLK, số framebuffer và tốc độ PSRAM, cấu hình XCLK 24 MHz, hai
  framebuffer, PSRAM octal 80 MHz đo 14,17–14,81 FPS trong 125 giây,
  `invalid=0`. `grab_mode` vẫn là `CAMERA_GRAB_WHEN_EMPTY`. Log cũ tại
  `reports/001-camera/04-us1-stream-125s.log`; chuỗi thử tại
  `09-fps-optimization.md` và log xác nhận 125 giây tại
  `04b-us1-tuned-125s.log`. Thử thêm buffer thứ ba không tăng FPS đo được;
  giữ hai buffer. Xem `04b-us1-tuned-check.md`.
  FPS này chưa gồm thời gian chạy mô hình.
- **Mô hình đã chọn (2026-12-14, spike 003):**
  - **Phát hiện mặt:** `human_face_detect` 0.5.3 của ESP-DL. MSR+MNP tìm mặt và 5 điểm (2 mắt, mũi,
    2 khóe miệng). Khi đã thấy mặt thì chỉ chạy MNP quanh khung cũ để bám mặt (khoảng 7 ms mỗi khung).
    Mất mặt thì dò lại bằng MSR+MNP, rồi ESPDet-Pico. Cỡ khung mặt chỉ lấy từ bộ dò đầy đủ.
  - **Phân loại mắt:** CNN tự huấn luyện (v2: conv 16-32-64-64, 60.465 tham số, int8 `.espdl` 68 KB,
    5,3 ms mỗi mắt). Đầu vào là ô xám 32×32 quanh mỗi mắt, cạnh bằng 0,80 lần khoảng cách hai mắt, xoay
    theo đường nối hai mắt. Nhắm khi p(nhắm) trung bình hai mắt ≥ 0,80, trễ 0,10. Dữ liệu train: MRL Eye
    và HF closed-open-eyes (công khai), không dùng ảnh người dùng.
  - **Bằng chứng trên board** (`build/face-eye-spike/spike-20261214-1210-full-preset20copy-v2v3.log`,
    người dùng đeo kính): thấy mặt 100%; tách mở/nhắm 99,8% ở ngưỡng 0,80; đúng 97,3% số khung khi chạy
    thử; cảnh báo cả 2 lần nhắm 4 s; 0 lần báo nhầm, kể cả 8 s chớp mắt tự do. Bản v3 lớn hơn
    (136 nghìn tham số) cho kết quả tương đương (99,6%) nhưng chậm gấp 3, nên không dùng.
  - **Giới hạn:** cần mặt gần chính diện. Camera đặt ngang hoặc thấp hơn tầm mắt; cúi đầu nhiều hoặc có
    vật che mặt thì mất mặt. Ban đêm chưa thử (D-010).

## D-005 – Ngưỡng X
- **Trạng thái:** Accepted (giá trị khởi đầu) · 2026-11-19
- **Quyết định:** Mặc định X = 1,5 giây. Mọi ngưỡng đặt ở một nơi cấu hình duy nhất,
  không hard-code rải rác. Giá trị cuối cùng chốt bằng thực nghiệm.
- **Thực nghiệm (2026-12-14, spike 003):** Với X = 1,5 s (nghi ngờ từ 0,5 s, cho phép mắt mở lại tối đa
  300 ms), cả 2 lần nhắm 4 s đều bị báo động, tính cả thời gian phản ứng khoảng 2,7–3,0 s sau tiếng bíp.
  Chớp mắt tự do và lần nhắm 1 s (ngày 09/12) không gây báo động. Giữ X = 1,5 s cho phiên bản 1. Tỷ lệ báo
  nhầm mỗi giờ cần đo khi ngồi trong xe.
- **Bổ sung bởi D-035 (2026-12-24):** 1,5 giây là cho mắt nhắm rõ. Số đọc lưng chừng thì phải kéo dài 4 giây.

## D-006 – Kiểu báo động
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Hai mức: bíp nhẹ khi nghi ngờ, còi lớn khi vượt X. Còi tắt khi
  mắt mở lại hoặc khi bấm nút.
- **Đã làm (tính năng 002, 2026-12-14):** NGHI NGỜ sau 0,75 s nhắm liên tục: loa và LED bật 100 ms mỗi 1 s.
  BÁO ĐỘNG sau 1,5 s: bật 200 ms, tắt 200 ms. Loa hiện tại có một mức âm lượng, nên "nhẹ" và "lớn" được
  phân biệt bằng nhịp. Mắt mở hoặc ACK tắt còi trong vòng 100 ms; ACK giữ im lặng đến hết đợt nhắm đó.
  ACK hiện là lệnh `ALERT ACK` trên Serial; nút vật lý để sau, khi có chân nút được kiểm chứng. (D-026: nút BOOT.)
  Bằng chứng: `reports/002-alert/03-us1-check.md`.
- **Giới hạn thời gian kêu (người dùng quyết định 2026-12-14):** mỗi đợt nhắm, còi BÁO ĐỘNG kêu tối đa
  1 phút (`ALERT_ALARM_MAX_MS 60000`). Hết 1 phút còi tự im, LED vẫn nháy kiểu báo động và trạng thái
  vẫn là BÁO ĐỘNG. Mắt mở thì tắt hết; lần nhắm sau kêu lại từ đầu. Đo trên board: còi tự im đúng
  60 000 ms sau khi bắt đầu báo động, sau đó không còn tiếng bíp, LED vẫn nháy. Mắt mở thì tắt sau 1 ms.
  Đợt nhắm mới kêu lại bình thường (`reports/002-alert/07-alarm-max-1min.log`).
- **Đánh đổi:** nếu tài xế vẫn ngủ quá 1 phút thì thiết bị chỉ còn LED nháy. Có thể đổi lại bằng cách sửa
  `ALERT_ALARM_MAX_MS` (0 = kêu đến khi mở mắt hoặc ACK) hoặc thêm nhắc lại định kỳ.

## D-007 – Xử lý lỗi camera
- **Trạng thái:** Accepted (nguyên tắc 2026-11-19; mẫu bíp 2026-12-14)
- **Quyết định:** Lỗi camera (khởi tạo thất bại, mất khung hình, hình bất thường)
  không được xử lý trong im lặng. Thiết bị báo cho tài xế bằng mẫu bíp riêng, thử
  khởi tạo lại có giới hạn, và nếu không phục hồi thì tiếp tục báo định kỳ.
- **Phạm vi feature 001 (2026-11-19):** firmware chẩn đoán camera trên bàn thử
  chỉ báo lỗi có mã và định kỳ qua Serial; không phát còi. Mẫu bíp lỗi vẫn là
  yêu cầu của thiết bị cảnh báo hoàn chỉnh và được chốt trong feature còi.
- **Bằng chứng feature 001 (2026-11-21):** mất khung được chốt sau 3 khung lỗi
  liên tiếp hoặc 5 giây không có khung hợp lệ; ngân sách phục hồi là 3 lượt,
  cấp lại sau 60 giây ổn định. Worker cũ không dừng trong 15 giây sau yêu cầu
  dừng thì báo `WORKER_STOP_TIMEOUT`; supervisor vẫn nhận sự kiện muộn nhưng
  không khởi tạo lại. Xem `reports/001-camera/06-us3-check.md`.
- **Khoảng không giám sát được:** ca phục hồi nhanh quan sát khoảng 5 giây để
  phát hiện mất khung cộng khoảng 0,8 giây phục hồi, xấp xỉ **6 giây** không
  có khung hợp lệ mới. Ca worker chậm có thể dài hơn. Feature còi phải coi
  toàn bộ khoảng này là lỗi camera cần báo cho tài xế bằng mẫu bíp riêng;
  không chờ phục hồi xong rồi mới báo.
- **Mẫu lỗi đã chốt (tính năng 002, 2026-12-14):** ba xung 100 ms (loa và LED cùng lúc), lặp mỗi 5 s chừng
  nào lỗi còn, bắt đầu ngay khi bộ giám sát chốt lỗi (`frame_timeout` / `invalid_frames`, hoặc lỗi khởi
  động). Log `ALERT_FAULT code=... last_cause=...` mỗi 5 s. ACK chỉ làm im loa; LED và log vẫn tiếp tục.
  Hết lỗi khi có khung hợp lệ sau phục hồi, và mốc nhắm cũ bị bỏ. Lỗi camera thật trên board: báo ngay ở
  mốc chốt lỗi, phục hồi sau 1,45 s (`reports/002-alert/04-us2-check.md`).

## D-008 – Kiểm thử
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Logic thuần (máy trạng thái, bộ đếm) tách riêng để kiểm thử trên PC.
  Mọi thứ chạm tới camera, còi hoặc thời gian phản hồi phải có bằng chứng chạy trên
  board thật (ESP32-S3 N16R8 + OV3660).

## D-009 – Quyền riêng tư
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Xử lý tại thiết bị. Không lưu ảnh hay video khuôn mặt; không gửi
  dữ liệu ra ngoài. Muốn đổi phải có quyết định mới ở đây.

## D-010 – Điều kiện ánh sáng
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Phiên bản 1 chỉ hỗ trợ ban ngày. OV3660 thường không có tính năng
  hồng ngoại; ban đêm cần camera NoIR và đèn IR, để dành cho phiên bản sau.

## D-011 – Nguồn điện
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Giai đoạn đầu cấp nguồn qua USB. Mạch hạ áp từ 12 V trên xe,
  lọc nhiễu và vấn đề nhiệt để sau.

## D-012 – Giới hạn trách nhiệm
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** README ghi rõ đây là hệ thống hỗ trợ, không thay thế nghỉ ngơi
  khi lái xe, và chưa được kiểm chứng để dùng trên đường thật.

## D-013 – Loại còi
- **Trạng thái:** Accepted (cập nhật theo phần cứng thật 2026-12-14) · 2026-11-19
- **Quyết định ban đầu:** Dùng còi chủ động (active buzzer) dạng module có sẵn mạch đệm,
  điều khiển bằng bật/tắt GPIO theo mẫu thời gian. Không kéo còi trực tiếp từ GPIO
  nếu không có mạch đệm.
- **Phần cứng hiện có (bản thử):** loa 2 dây trở kháng thấp ở GPIO2, nối tiếp điện trở ≥ 200 Ω (dòng
  tối đa khoảng 16 mA ở 3,3 V). Đây là còi thụ động, cần xung PWM: LEDC timer 1, kênh 1, 2 kHz, duty 50%
  (timer 0 và kênh 0 dành cho XCLK camera). LED ở GPIO3 nối tiếp 200 Ω, mức 1 là sáng. Cả hai đã chạy
  trên board (`reports/001-camera/26-speaker-series-test-*`, spike 003). Không bao giờ nối loa trực tiếp
  vào GPIO mà thiếu điện trở.
- **Quyết định:** Bản thử dùng loa qua điện trở và PWM như trên cho các mẫu bíp của D-006 và D-007. Tiếng
  nhỏ, chỉ đủ để thử trên bàn. Mức "còi lớn" của D-006 cho thiết bị dùng trong xe vẫn cần mạch đệm
  (transistor hoặc MOSFET, hoặc module còi có mạch đệm). Phần mềm điều khiển qua một lớp `alert_output`
  để đổi phần cứng còi mà không sửa logic cảnh báo.

## D-014 – Quy trình phát triển
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Dùng Spec Kit. Mỗi feature là một lát cắt nhỏ, kiểm tra được trên
  board. Thứ tự: constitution → specify → clarify → plan → tasks → implement.
  Quyết định kiến trúc mới phải ghi vào file này.

## D-015 – Đường cảnh báo độc lập với tính năng phụ
- **Trạng thái:** Accepted · 2026-11-19
- **Quyết định:** Đường cảnh báo (camera → phát hiện → còi) không được phụ thuộc vào
  tính năng phụ như ghi log hay microSD. Lỗi hoặc vắng mặt của tính năng phụ không
  làm đổi hành vi cảnh báo, và việc ghi log không được chặn hay làm chậm vòng lặp
  phát hiện.

## D-018 – Mất mặt khi đang nhắm mắt
- **Trạng thái:** Accepted · 2026-12-14 (người dùng chọn trong bước clarify của spec 004)
- **Bối cảnh:** Tài xế ngủ gật có thể gục đầu làm camera mất mặt trong lúc thiết bị đang bíp hoặc báo động.
- **Quyết định:** Mất mặt thì chuyển KHÔNG THẤY MẶT và tắt còi như feature 002. Nếu mặt mất trong lúc một
  đợt nhắm đang ở NGHI NGỜ hoặc BÁO ĐỘNG và không thấy lại sau 5 giây (cấu hình được), thiết bị phát một mẫu
  còi và LED riêng, khác mọi mẫu khác, tối đa 1 phút (như D-006), dừng ngay khi thấy lại mặt. Mất mặt khi
  mắt đang mở không gây mẫu này.
- **Hệ quả:** Mở rộng logic cảnh báo của feature 002 trong spec 004 (FR-013, SC-007). Chọn phương án này
  thay vì giữ báo động liên tục khi mất mặt, và thay vì tắt hẳn như feature 002.
- **Sửa bởi D-023 (2026-12-21):** mẫu còi của pha này chỉ còn 2 nhóm "2 bíp dài" (lúc bắt đầu và sau 15 giây),
  sau đó chỉ LED nháy chậm; người rời ghế lái không bị kêu liên hồi.

## D-019 – Ngưỡng mắt theo người lái: hiệu chỉnh hai trạng thái khi khởi động
- **Trạng thái:** Accepted · 2026-12-15 (người dùng chọn sau T011 của spec 004)
- **Bối cảnh:** Đo trên board (2026-12-15, đèn phòng buổi tối): không kính đạt 98,0% ở ngưỡng cố định 0,80,
  nhưng có kính thì mắt nhắm sau tròng kính chỉ đạt p(nhắm) khoảng 0,42, nên ở 0,80 không bắt được lần nhắm
  nào (50%). Spike ban ngày có kính (2026-12-14) lại cần ngưỡng cao vì mắt mở lên tới 0,44. Không có ngưỡng cố
  định nào đạt ≥ 95% trong cả hai điều kiện (0,20: tối có kính 96%, ngày có kính khoảng 92%).
- **Quyết định:** Khi khởi động, lúc xe đang đỗ và đã thấy mặt, thiết bị hiệu chỉnh:
  - 1 bíp dài: mở mắt tự nhiên 5 giây.
  - 2 bíp ngắn: nhắm mắt 2 giây.
  - 3 bíp ngắn: xong, bắt đầu giám sát 1 giây sau.

  Mỗi bước bỏ qua khoảng đầu để kịp phản xạ. Ngưỡng tính theo công thức
  `(median_mở + median_nhắm) / 2`, kẹp trong [0,20; 0,80]; độ trễ 0,10 giữ nguyên. Hiệu chỉnh hỏng (thiếu khung,
  hoặc mở và nhắm chênh nhau dưới 0,15) thì phát tín hiệu lỗi và làm lại; sau 3 lần hỏng thì dùng ngưỡng mặc định
  0,80 và ghi log. Trong lúc hiệu chỉnh không phát báo động. Mốc 0,75 s / 1,5 s (D-005) giữ nguyên.
  Đổi kính hoặc ánh sáng thay đổi nhiều thì hiệu chỉnh lại khi xe đã đỗ: khởi động lại thiết bị, hoặc gõ lệnh
  `CALIBRATE` trên bàn thử.
- **Mô phỏng trên log thật** (loại khung dùng để hiệu chỉnh): tối có kính, ngưỡng 0,218: 96,2%; tối không kính,
  ngưỡng 0,500: 98,1%; ngày có kính (spike), ngưỡng 0,495: ngang ngưỡng 0,80.
- **Hệ quả:** Thêm FR-014 và SC-008 vào spec 004, và các task T014–T018. Đây là độ chính xác theo khung trên dữ liệu
  hiện có của một người thử; chưa đủ để bảo đảm hiệu quả với nhiều người lái ngoài thực tế (D-012).
- **Sửa bởi D-025:** sau 3 lần hỏng thì lấy ngưỡng từ mắt mở. D-027 từng chặn ngưỡng ở "mắt mở + 0,30"; D-033 bỏ, ngưỡng lại là
  trung điểm.
- **Thay bởi D-034 (2026-12-23):** lúc khởi động máy tự canh, không hiệu chỉnh; hai bước này chỉ còn khi giữ nút BOOT.

## D-020 – Không tính "nhắm mắt" khi thân đã rời tư thế lái (cúi xem điện thoại)
- **Trạng thái:** Accepted · 2026-12-16 (người dùng giao chọn phương án tốt nhất)
- **Bối cảnh:** Nhìn xuống làm mắt trông như nhắm. Bước "nhìn xuống bàn phím" trong US1 đạt p(nhắm) 0,87–0,91 và
  báo động ngay ở ngưỡng 0,80. Khi đeo kính, cúi xem điện thoại cho p 0,5–1,0, cao hơn cả mắt nhắm thật (0,4–0,55).
  Vì vậy nâng ngưỡng không giải quyết được: ở 0,50 vẫn báo nhầm khi xem điện thoại mà đã bỏ sót phần lớn các lần
  nhắm thật (log 2026-12-15). Ý của người dùng: đeo dây an toàn thì thân gần như đứng yên; ngủ gật thì đầu gục,
  còn xem điện thoại hay giả vờ thì cả thân di chuyển. Lần thử tư thế 2 cho thấy:
  - Xem điện thoại: mặt dịch xuống 0,9–1,5 lần khoảng cách hai mắt, giữ kích thước, độ cúi (mũi so với đường mắt)
    tăng 1,1–1,3 lần.
  - Giả gục đầu ngủ: độ cúi giảm xuống 0,6–0,8 lần, mặt nhỏ đi rồi mất; mắt khép dần ở tư thế bình thường
    trước khi đầu gục.
  - Khi cố ý nhìn xuống, mắt trông nhắm sớm hơn lúc thân rời tư thế 0,05–0,5 giây (6 lần trong 2 lượt thử),
    và trong suốt lúc nhìn điện thoại (5,6–6,1 giây) mắt luôn trông như nhắm, không có khung nào đọc là mở.
- **Quyết định:**
  - Lúc hiệu chỉnh (D-019), lấy tư thế chuẩn từ các khung mở mắt: khoảng cách hai mắt, tâm hai mắt, độ cúi, độ nghiêng.
  - Mỗi khung có mặt được xếp loại:
    - **RỜI TƯ THẾ:** tâm mặt lệch dọc quá 0,40 hoặc lệch ngang quá 0,60 khoảng cách hai mắt chuẩn, hoặc mặt to hơn
      1,30 lần hay nhỏ hơn 0,50 lần. Giới hạn nhỏ để thấp có chủ ý: đầu gục cũng làm mặt trông nhỏ đi
      (0,52–0,66 lần trong lần thử tư thế).
    - **GỤC ĐẦU:** độ cúi dưới 0,85 lần chuẩn, hoặc đầu nghiêng lệch quá 20°. Đây là dấu hiệu ngủ gật, nên được ưu
      tiên và không bao giờ bị coi là rời tư thế.
    - **BÌNH THƯỜNG:** các trường hợp còn lại.
  - Khi RỜI TƯ THẾ, mắt trông nhắm được **giữ lại tối đa 5 giây** chưa tính là nhắm. Hết 5 giây mà mắt vẫn
    trông nhắm thì tính là một lần nhắm và không bị huỷ nữa, nên cúi nhìn liên tục thì muộn nhất khoảng
    6,5 giây là báo động. Nhìn xuống chỉ làm báo động đến muộn, không bao giờ chặn hẳn.
  - Một lần nhắm còn non (dưới **0,7 giây**, trước tiếng bíp đầu ở 0,75 giây nên không kêu) bị huỷ khi thân
    rời tư thế và nhập vào lần giữ, giữ nguyên thời điểm bắt đầu. Lần nhắm đã kéo dài từ 0,7 giây ở tư thế
    bình thường (mắt nhắm trước rồi đầu mới gục, như khi ngủ) thì vẫn tính tiếp.
  - Lần giữ chỉ kết thúc khi mắt đọc là mở (ở bất kỳ tư thế nào) hoặc khi đổi ngưỡng. Khung lẻ về tư thế bình
    thường không làm lần giữ bắt đầu lại. Mở mắt luôn được ghi nhận.
  - **Sửa sau review độc lập (2026-12-19):** lần giữ hết hạn trên mọi khung (cả khi không đọc được mắt, khi số đọc
    nằm trong vùng trễ, khi mất mặt dưới 2 giây); mất mặt không xoá lần giữ (chỉ quên sau 60 giây không thấy mặt);
    mắt mở trên khung rời tư thế là mở bình thường, không phải huỷ. Thử ngẫu nhiên 200 000 lần: báo động muộn nhất
    6,5 giây sau khung nhắm đọc được đầu tiên, không lần nào bị chặn hẳn (`reports/005-drowsy/01-check.md`).
  - Ngưỡng đặt ở `bringup_config.h`. Hiệu chỉnh không lấy được tư thế chuẩn thì bỏ qua bước này.
- **Chạy lại trên log thật bằng chính mã C** (`tools/replay_eval_log.c`, báo cáo `11-replay-check.md`): lượt thử
  tư thế 2 có báo động ở bước cầm điện thoại trước ngực và trên đùi giảm từ 1 + 1 xuống 0; bước nhắm mắt ngồi
  thẳng và giả ngủ vẫn báo động. Giữ 4 giây thì hai lần báo động xem điện thoại quay lại.
- **Sửa bản nháp đầu (cùng ngày):** bản nháp chặn không giới hạn khi rời tư thế và huỷ lần nhắm dưới 1,3 giây.
  Như vậy một người gục đầu đúng lúc nhắm mắt có thể không bao giờ được báo, và lần nhắm bị huỷ có thể đã kêu
  bíp. Đã thay bằng giới hạn giữ 5 giây và cửa sổ huỷ 0,7 giây.
- **Rủi ro còn lại:**
  - Chỉ liếc mắt xuống mà đầu và thân đứng yên quá 1,5 giây vẫn bị báo động, vì camera không phân biệt được với nhắm
    mắt.
  - Cúi nhìn điện thoại liên tục quá khoảng 6,5 giây sẽ báo động (cố ý, giới hạn an toàn). Đỗ xe xem điện
    thoại lâu thì nên tắt thiết bị.
  - Người gục đầu đúng lúc nhắm mắt (trong 0,7 giây) và đầu bị xếp RỜI TƯ THẾ sẽ được báo muộn tới 5 giây. Nếu
    mặt ra khỏi khung hình trong lúc giữ thì chỉ có trạng thái mất mặt.
  - Ngả hẳn người ra sau có thể bị xếp là GỤC ĐẦU (độ cúi cũng giảm).
  - Người ngủ đổ thân mà đầu không gục và không nghiêng sẽ không được báo. Cần dữ liệu lái xe thật.
  - Hiệu chỉnh phải làm ở đúng tư thế lái.
- **Hệ quả:** Thêm FR-015 và SC-009 vào spec 004 và các task T019–T023. Bản thử có nhãn chạy ngầm đúng đường quyết
  định của firmware thường (log `EVAL_EYE`, `EVAL_ALERT`) và có thêm bước nhìn điện thoại lâu 12 giây, phải báo
  động. Đây là quy tắc từ một người thử, giả lập trên bàn; phải đo lại ban ngày và trên xe.
- **Sửa bởi D-028 và D-030:** tư thế lái được cập nhật theo chuyến đi; quay đầu sang bên cũng tính là RỜI TƯ THẾ.

## D-021 – Đánh giá buồn ngủ theo thống kê trong nhiều phút, khuyên nghỉ theo bậc
- **Trạng thái:** Accepted · 2026-12-19 (người dùng giao "làm mọi thứ, áp dụng góp ý của người đi trước")
- **Bối cảnh:** Một người đi trước góp ý: sản phẩm trên thị trường hay báo nhầm hoặc báo không cần thiết, còn lúc
  cần thì người lái không tỉnh dậy; nên dựa vào quy luật sinh học và hành vi lái, rút ra quy tắc thống kê và nói
  "bạn có dấu hiệu thiếu ngủ, không đủ tỉnh táo, hãy tấp vào nghỉ". Bản tổng hợp nghiên cứu
  (`specs/005-drowsiness-advisory/research.md`): PERCLOS trên vài phút là chỉ số đã kiểm chứng tốt nhất (ngưỡng
  phổ biến 12 % trong 3 phút); chớp mắt dài và ngủ vi mô tăng trước khi gục; gục đầu là dấu hiệu muộn; nghỉ 15 phút
  mỗi 2 giờ; cảnh báo theo bậc hiệu quả hơn; tiếng cảnh báo chỉ làm tỉnh 3–5 phút; báo nhầm làm mất tin tưởng.
- **Quyết định:** thêm `components/drowsy_monitor` chạy sau khi hiệu chỉnh, bên cạnh báo động ngủ vi mô có sẵn:
  - Chỉ tính khung thấy mặt, đọc được mắt, không vỡ và ở tư thế lái (khung cúi xem điện thoại không tính).
  - PERCLOS 180 giây so với **mức riêng của người lái** đo trong 180 giây đầu, để lỗi đọc của camera (ví dụ 14 %
    khi đeo kính) không bị coi là buồn ngủ. Mức riêng trên 25 % thì bỏ quy tắc PERCLOS cho chuyến đó.
  - Bậc 1 "có dấu hiệu buồn ngủ, nên nghỉ": PERCLOS ≥ max(12 %, riêng + 6 điểm), hoặc 3 lần nhắm 0,5–1,5 giây trong
    5 phút, hoặc 1 lần ngủ vi mô trong 15 phút, hoặc lái 2 giờ không nghỉ. Tiếng REST1 (5 bíp nhanh), nhắc lại mỗi
    5 phút.
  - Bậc 2 "không đủ tỉnh táo, tấp vào nghỉ": PERCLOS ≥ max(20 %, riêng + 12 điểm) hoặc 2 lần ngủ vi mô trong
    15 phút. Tiếng REST2 (4 bíp dài) ngay, nhắc lại mỗi 2 phút. Đã lên bậc 2 thì giữ ít nhất bậc 1 tới khi nghỉ.
  - Nghỉ = không thấy mặt 15 phút; thống kê bắt đầu lại.
  - Tiếng khuyên nghỉ không đè lên báo động hay lỗi camera.
  - Báo động ngủ vi mô dày lên sau 3 giây (400 ms kêu / 100 ms nghỉ), để người không mở mắt khó bỏ qua hơn.
- **Đã kiểm tra:** quy tắc "cả hai mắt cùng nhắm" (thay cho trung bình hai mắt) không tốt hơn trên 4 log có nhãn
  (85–88 % so với 89–95 % ở ngưỡng hiệu chỉnh), nên giữ trung bình.
- **Rủi ro còn lại:**
  - Ngưỡng lấy từ tài liệu, chưa chỉnh trên dữ liệu lái thật của thiết bị này (T009).
  - Báo nhầm ngủ vi mô (ánh sáng, kính) cũng được tính và có thể đưa lên bậc 2.
  - Không có tốc độ xe hay giờ trong ngày: đỗ xe vẫn có thể nghe khuyên nghỉ; chưa tính khung giờ 2–6 h và 14–16 h.
  - Loa hiện tại nhỏ (D-013); muốn đánh thức chắc chắn cần mạch đệm và còi to.
- **Hệ quả:** spec, research và tasks ở `specs/005-drowsiness-advisory/`; nhánh `feature/005-drowsiness-advisory`.

## D-022 – Phát hiện ngáp bằng CNN vùng miệng (bỏ giọng nói)
- **Trạng thái:** Accepted · 2026-12-21 (người dùng chọn huấn luyện mô hình miệng). Sửa cùng ngày: người dùng
  bỏ giọng nói ("tiếng thì píp là đủ rồi"), thay bằng quy luật bíp ở D-023.
- **Bối cảnh:** Người dùng muốn thiết bị khuyên dừng xe nghỉ ngơi khi có dấu hiệu buồn ngủ và phát hiện ngáp.
  Ngáp nhiều là dấu hiệu buồn ngủ (mức bằng chứng vừa, D-021). Bộ dò mặt chỉ có 2 điểm khoé miệng, không đo được
  miệng há, nên cần một mô hình cho vùng miệng. Bản giọng nói (câu tiếng Việt phát qua sigma-delta trên GPIO2)
  đã làm và test PC, nhưng người dùng bỏ trước khi thử trên board; mã của nó không được commit.
- **Quyết định:**
  - Ngáp: CNN int8 32×32 (giống mô hình mắt v2) trên vùng miệng cắt từ 5 điểm mốc (tâm dưới khoé miệng 0,25 lần
    khoảng cách hai mắt, cạnh 1,3 lần, xoay theo đường mắt). Huấn luyện trên PC với YawDD (CC BY 4.0, người dùng
    tải) và c3rl/yawning-people (MIT, ảnh tổng hợp, tối đa 25 %); nhãn từng khung đo bằng độ mở môi trong
    MediaPipe; tách người thử khi chia tập.
  - Một cái ngáp: xác suất ≥ 0,6 rồi giữ ≥ 0,4 trong 1,5–8 giây. 3 cái trong 15 phút là lý do bậc 1 của D-021.
    Không có mô hình thì phần ngáp tắt, phần còn lại chạy bình thường.
  - Cập nhật 2026-12-22 (người dùng chốt hai mô hình riêng, mắt và miệng): bản đầu huấn luyện không cần chờ YawDD:
    ngáp từ c3rl/yawning-people (MIT, ảnh tạo sinh, thư mục `images/yawning`), "không ngáp" thêm khoảng 12.000 ô miệng từ
    closed-open-eyes (ODC-BY, ảnh tạo sinh, đã có trên máy). Mọi nguồn đều tách huấn luyện / chọn / kiểm tra theo
    người hoặc theo ảnh. YawDD và ô chụp từ board (D-024) tự được dùng khi có. Vì ảnh tạo sinh không phải người
    thật, bản đầu chỉ được dùng sau bài thử có nhãn trên board; SC-003 vẫn cần YawDD.
  - Lời khuyên vẫn là tiếng bíp (D-023): mọi lý do bậc 1 (buồn ngủ, ngáp, lái 2 giờ) cùng một tiếng; log ghi lý do.
- **Không chọn:** một CNN chung cho mắt và miệng. Hai vùng khác nhau, đưa cả mặt vào thì mất độ phân giải ở mắt,
  và vẫn phải cắt 3 ô. Mô hình to hơn cũng không giúp: CNN mắt v3 (135k tham số) không tốt hơn v2 trên board và
  chậm gấp 3 (D-017). Chỗ thiếu là dữ liệu từ đúng camera này (kính, ánh sáng).
- **Rủi ro còn lại:** ngáp che miệng không được đếm; mắt nheo lúc ngáp có thể bị đọc là nhắm; mô hình cần đo trên
  camera thật.
- **Hệ quả:** spec và tasks ở `specs/006-yawn-beeps/`; nhánh `feature/006-yawn-beeps`.

## D-023 – Quy luật tiếng bíp; rời ghế lái không kêu liên hồi
- **Trạng thái:** Accepted · 2026-12-21 (người dùng: "píp là đủ rồi nhưng hãy làm cho nó có quy luật hơn; rời
  khỏi ghế lái không cần phải kêu liên hồi")
- **Bối cảnh:** Ngày 15/12 người dùng thấy các tiếng bíp khó phân biệt. Mẫu D-018 (500 ms bật / 500 ms tắt,
  tối đa 1 phút) cũng kêu khi tài xế chỉ đứng dậy rời ghế sau một lần nhắm mắt.
- **Quyết định – quy luật:** nhịp nhanh hay kêu liên tục chỉ dành cho mắt đang nhắm; số tiếng bíp là nội dung;
  lời khuyên là nhóm bíp ngắn lặp lại.

  | Tình huống | Âm thanh |
  |---|---|
  | Hiệu chỉnh bước 1: mở mắt | 1 bíp (300 ms) |
  | Hiệu chỉnh bước 2: nhắm mắt | 2 bíp (200 ms, cách 200 ms) |
  | Hiệu chỉnh xong | 3 bíp (200 ms) |
  | Hiệu chỉnh hỏng, làm lại | 1 bíp dài 1 giây |
  | Bậc 1: dấu hiệu buồn ngủ, ngáp nhiều, lái 2 giờ | "bíp-bíp" × 2 nhóm (120 ms, nghỉ 500 ms giữa nhóm), 1,2 s |
  | Bậc 2: không đủ tỉnh táo, tấp vào nghỉ | "bíp-bíp-bíp-bíp" × 3 nhóm (100 ms, nghỉ 400 ms), 2,9 s |
  | Nghi ngờ (nhắm 0,75 s) | 1 bíp ngắn mỗi giây (không đổi) |
  | Báo động (nhắm 1,5 s) | bíp nhanh 200/200 rồi 400/100 sau 3 s, tối đa 1 phút (không đổi) |
  | Mất mặt sau khi nhắm (D-018) | 2 bíp dài (400 ms) lúc 5 s sau khi mất mặt, thêm 1 lần sau 15 s; sau đó chỉ LED nháy chậm |
  | Lỗi camera | 3 xung rất ngắn, lặp lại (không đổi) |

- **Sửa D-018:** pha mất mặt vẫn như cũ (bắt đầu 5 giây sau khi mất, kết thúc khi thấy lại mặt hoặc sau 1 phút),
  nhưng chỉ có 2 nhóm "2 bíp dài" ở giây 0 và 15 của pha, giữa và sau đó chỉ có LED nháy chậm như KHÔNG THẤY MẶT.
  2 bíp dài khác lỗi camera (3 xung ngắn) và khác lời khuyên (bíp ngắn).
- **Ràng buộc đã kiểm tra:** tiếng "nhắm mắt" dài 600 ms, vẫn ngắn hơn thời gian chờ ổn định 900 ms của bước nhắm.
- **Hệ quả:** `alert_logic` có hình dạng nhóm (số bíp, số nhóm, bật, tắt, nghỉ giữa nhóm); test PC đỏ trên bản
  005 (16 lỗi), xanh sau khi sửa, cả ASan/UBSan.


## D-024 – Ngoại lệ D-009: lấy ô mắt và miệng từ camera này để huấn luyện
- **Trạng thái:** Accepted · 2026-12-21 (người dùng: "lấy cả ảnh từ board và cả ảnh từ nguồn có sẵn để train
  cho chính xác")
- **Bối cảnh:** Mô hình mắt to hơn không giúp (D-022); chỗ thiếu là dữ liệu từ đúng camera OV3660 này: kính,
  ánh sáng trong xe, góc đặt camera. Mô hình ngáp mới chỉ học từ YawDD và ảnh tổng hợp.
- **Quyết định:**
  - Bản thử có nhãn kiểu mới `BRINGUP_DETECT_EVAL_CAPTURE` (mặc định tắt, không có trong bản thường): khoảng 4 lần
    mỗi giây gửi qua USB ô xám 48×48 của hai mắt và miệng, dạng dòng chữ base64 `EVAL_CROP`, kèm nhãn của bước
    đang làm. Không gửi cả khuôn mặt. Ô 48×48 là 1,5 lần ô mô hình, cùng tâm và góc xoay: 32×32 ở giữa đúng là
    đầu vào mô hình (lệch tối đa 1 mức xám ở 0,007 % điểm ảnh). Ba mô hình dùng chung một hàm cắt (`crop_gray.hpp`).
  - Lịch khoảng 2 phút: mắt mở và nhắm ở 5 tư thế đầu (thẳng, quay trái, quay phải, cúi, ngửa), rồi miệng: ngậm,
    há to giữ như ngáp, nói, cười. Bỏ 1,5 giây đầu mỗi bước. Nhãn mắt: mở khi O/T/S, nhắm khi C, bỏ khi ngáp
    (mắt hay nheo). Nhãn miệng: ngáp khi Y, không ngáp khi O/C/T/S.
  - Log nằm trong `build/` trên máy người dùng (không vào Git). `tools/crops_from_log.py` đổi log thành tệp `.npz`
    trong `build/board-crops/`. Huấn luyện trộn ảnh có sẵn và ảnh của board: mắt qua
    `training/train_eye_board.bat` (cỡ v2, cùng tốc độ trên board), ngáp qua `train_yawn.bat`
    (tự dùng ảnh board nếu có). Ảnh board chiếm 1/3 (mắt) hoặc 1/4 (ngáp) mỗi lô; chọn mô hình theo cả hai nguồn;
    tách kiểm tra theo lượt chụp (từ 3 lượt) hoặc theo khối 15 giây.
  - Xoá log và `.npz` khi huấn luyện xong. Công cụ AI chỉ đọc số liệu (số ô, tỉ lệ đúng), không xem ảnh.
  - **Đã xoá ngày 2026-12-23** theo yêu cầu của người dùng: 2.988 ô của ba lượt chụp. Muốn huấn luyện thêm thì phải chụp lại.
- **Rủi ro còn lại:** dữ liệu của một người nên mô hình có thể quen người đó; luôn so trên tập công khai và thử
  trên board trước khi thay mô hình đang dùng.

## D-025 – Hiệu chỉnh hỏng thì lấy ngưỡng từ mắt mở của người lái, không dùng 0,80 cố định
- **Trạng thái:** Accepted · 2026-12-22 (người dùng chọn: "làm thứ tự 1 2"); sửa D-019
- **Bối cảnh:** Sau 3 lần hiệu chỉnh hỏng, D-019 dùng 0,80. Với người đeo kính buổi tối, mắt nhắm chỉ đạt p khoảng
  0,4–0,6 nên 0,80 gần như không báo động được. Ngày 22/12 còn thấy một lần hiệu chỉnh được nhận dù "mắt mở" có trung vị
  0,385 và "mắt nhắm" 0,618 (người thử không làm theo tiếng bíp), cho ngưỡng 0,501 vô nghĩa.
- **Quyết định:**
  - Sau 3 lần hỏng: ngưỡng = mức 90 % của p trong bước mở mắt + 0,15, kẹp trong [0,25; 0,80]. Lấy lần thử có mắt mở êm
    nhất (trung vị thấp nhất). Dùng mức 90 % chứ không dùng trung vị để người có mắt mở hay nhảy (kính loá, nói chuyện)
    được ngưỡng cao hơn. Không lần nào đủ khung mắt mở thì dùng ngưỡng mặc định (0,80; từ D-027 là 0,50).
  - Trung vị mắt mở trên 0,35 thì lần hiệu chỉnh đó hỏng (`open_high`).
  - Vẫn phát 1 bíp dài: người lái nên khởi động lại để hiệu chỉnh đủ hai trạng thái.
- **Chạy lại 7 log có nhãn, giả sử hiệu chỉnh hỏng** (một người, đa số có kính; số bước nhắm bắt được / số bước mắt mở bị
  báo động): 0,80 cố định 8/30 và 2/55; trung vị + 0,25: 25/30 và 10/55; **mức 90 % + 0,15: 23/30 và 4/55**.
- **Giới hạn:** các số này chọn trên chính 7 log đó; cần đo lại trên lượt mới. Nhãn theo giờ ra hiệu nên một số "bước
  nhắm" có thể người thử chưa nhắm.
- **Thay bởi D-034 (2026-12-23):** hiệu chỉnh hỏng thì giữ mức đang dùng. Ngưỡng dự phòng chỉ còn trong bản đo có nhãn.

## D-026 – Nút BOOT: nhấn để tắt tiếng, giữ 2 giây để hiệu chỉnh lại
- **Trạng thái:** Accepted · 2026-12-22 (người dùng: "xem có gì hay ho thì thêm vào"); nút thật còn chờ thử với người
- **Bối cảnh:** D-006 để ngỏ nút vật lý tới khi có chân được kiểm chứng. D-019 bắt khởi động lại thiết bị mỗi khi đeo hay
  tháo kính. Board có sẵn nút BOOT nối GPIO0 xuống GND.
- **Quyết định:**
  - Nhấn: ACK (im đến hết đợt đang kêu). Giữ 2 giây: hiệu chỉnh mắt lại. Đọc nút ở tác vụ riêng, 10 ms một lần.
  - Hiệu chỉnh lại kết thúc báo động đang kêu, và **không** bắt đầu chuyến đi mới: thời gian lái, ngủ gật, chớp dài, ngáp
    và bậc 2 được giữ. Nếu không, người đang buồn ngủ chỉ cần giữ nút là xoá hết lời nhắc.
  - Trong lúc hiệu chỉnh, mặt đọc được báo cho phần còi là OPEN: đèn thôi nháy kiểu "không thấy mặt" và tiếng bíp hướng
    dẫn không bị bỏ qua.
  - D-001 khuyên tránh chân strapping cho còi; ở đây GPIO0 chỉ được đọc, có điện trở kéo lên, nên không ảnh hưởng khởi động
    trừ khi người dùng đang giữ nút lúc cấp điện.
- **Hệ quả:** spec 007; lệnh `CALIBRATE` trên bàn thử đi cùng một đường với nút.
- **Sửa bởi D-028 (2026-12-23):** báo động đang kêu im ngay khi nhấn (ACK), và được kết thúc ở tiếng bíp hiệu chỉnh đầu
  tiên; tới lúc đó và giữa các lần thử, ngưỡng cũ vẫn canh.

## D-027 – Mô hình mắt v4 cho người đeo kính; ngưỡng không cao hơn mắt mở quá 0,30
- **Trạng thái:** Accepted · 2026-12-23 (người dùng: "làm thứ tự 1 2 đi, 3 4 không cần"; số liệu và lựa chọn làm trong đêm,
  người dùng xem lại sau); sửa D-004, D-019, D-025. **Sửa cùng ngày bởi D-033** sau lượt đo ban ngày: v2 và v4 cùng đọc, ngưỡng
  lại là trung điểm
- **Bối cảnh:** Hai lượt chụp có nhãn của người dùng (đeo kính, buổi tối, 1.446 ô mắt) cho thấy mô hình v2 đọc mắt mở thành
  nhắm ở 42–47 % số khung khi quay, ngửa, cúi đầu hoặc nói chuyện, dù nhìn thẳng thì tốt.
- **Quyết định:**
  - **Mô hình v4**: cùng mạng, cùng tốc độ với v2, học lại hai bước: ảnh công khai có vẽ thêm gọng kính, loá và đầu quay; rồi
    học tiếp với ô mắt của chính camera này. Bản v2 vẫn nằm trong `components/face_eye/models/` để quay lại khi cần.
  - **Ngưỡng** = trung điểm giữa mắt mở và mắt nhắm như D-019, **nhưng không cao hơn mắt mở quá 0,30** (`CALIB_MAX_RISE`).
    Lúc hiệu chỉnh ai cũng nhìn thẳng nên mắt nhắm đọc 0,95; khi quay đầu mắt nhắm chỉ đọc 0,4–0,6, trung điểm sẽ bỏ sót.
  - Ngưỡng mặc định, chỉ dùng khi không đo được cả mắt mở, là 0,50 thay cho 0,80: với kính, 0,80 bỏ sót 6 trên 10 khung mắt
    nhắm.
  - Giữ cách cắt ô mắt cũ. Cách cắt đi theo chiều cao khuôn mặt (`FACE_EYE_CROP_MAX_GROW`) không tốt hơn trên lượt chưa thấy.
  - Phóng to khuôn mặt bằng cảm biến (`BRINGUP_FACE_ZOOM`) đã chạy đúng trên board nhưng **vẫn tắt** tới khi đo với người
    thật cho thấy tốt hơn.
- **Đo trên lượt chụp mà mô hình chưa thấy** (học với lượt này, thử trên lượt kia; mắt mở đọc nhầm / mắt nhắm đọc nhầm, tính
  theo khung):

  | | Lượt 1 | Lượt 3 | Cả chuỗi quyết định² |
  |---|---|---|---|
  | v2, ngưỡng cũ (đang dùng tới hôm nay) | 42 % / 14 % | 47 % / 23 % | báo nhầm 5/26 bước mắt mở, bắt được 7/15 bước nhắm |
  | **v4¹, ngưỡng mới** | **21 % / 13 %** | **37 % / 20 %** | báo nhầm **2/26**, bắt được 7/15 |

  ¹ Mô hình cùng công thức, bỏ lượt đang thử ra khỏi phần học, trung bình 3 lần học. ² Chạy lại bằng mã thật trên PC; bước nhắm chỉ dài 4 giây nên
  bước nào có người rời tư thế lái (được giữ lại tối đa 5 giây) không kịp kêu.
- **Ảnh công khai:** ngang v2 trên ảnh thường (99,7 % số mắt; mặt có kính khoảng 98 %, v2 khoảng 99 %). Kém hơn khoảng 3
  điểm trên ảnh **hồng ngoại** của người khác (MRL); camera này không chụp hồng ngoại nên chấp nhận, nhưng **nếu sau này
  dùng camera hồng ngoại thì phải học lại**.
- **Đã thử, không dùng:** nối hai khung hay làm mượt p (báo nhầm tăng gấp đôi), chỉnh riêng theo người bằng 64 đặc trưng
  (không đều), ghép hai mô hình (không hơn), bỏ qua mắt ở xa khi quay đầu (không hơn).
- **Rủi ro còn lại:** hai lượt chụp của một người, cùng một cặp kính, cùng buổi tối. Người khác hoặc ban ngày phải đo lại.
  Khi đầu quay nhiều thì mọi mô hình đã thử đều đoán gần như ngẫu nhiên (xem D-030).

## D-028 – Sửa sau đánh giá độc lập: những tình huống người lái ngủ mà máy không báo
- **Trạng thái:** Accepted · 2026-12-23 (làm trong đêm theo yêu cầu "làm từ đầu đến cuối"; người dùng xem lại sau); sửa
  D-019, D-020, D-026
- **Bối cảnh:** Một lượt đánh giá độc lập toàn bộ thay đổi của 006–008 tìm ra 14 điểm, phần lớn dựng lại được bằng mã
  thật trên PC. Nặng nhất: sau hiệu chỉnh, người lái ngồi thấp xuống khoảng 3 cm (hoặc camera bị chạm lệch vài độ) thì cả
  chuyến đi bị coi là RỜI TƯ THẾ: 40 lần nhắm mắt 5 giây trong 20 phút không kêu lần nào.
- **Quyết định:**
  - **Tư thế lái đi theo chuyến đi** (`posture_model` trong `components/posture_gate`): tư thế được giữ 30 giây mà ít nhất
    một nửa số khung đọc là mắt mở thì cũng là tư thế lái. Nhớ tư thế lúc hiệu chỉnh và hai tư thế mới nhất; chỉ RỜI TƯ THẾ
    khi rời tất cả. Liếc gương dưới 3 giây không làm đếm lại. Cúi xem điện thoại không được học: khi đó mắt chỉ đọc là mở ở
    9–20 % số khung, còn người lái rất buồn ngủ vẫn trên 60 %. Người ngồi không yên, không giữ tư thế nào đủ lâu: sau 30
    giây ở ngoài mọi tư thế đã biết mà mắt vẫn mở quá nửa thời gian thì cũng được canh bình thường.
  - **Mặt người khác:** mặt lệch **sang bên** quá 3 lần khoảng cách hai mắt (khoảng 19 cm) so với mọi tư thế đã biết, hoặc
    nhỏ hơn một nửa, thì coi như không có mặt: hành khách ngủ không gây báo động, và người lái rời ghế vẫn là rời ghế.
    Riêng khi mắt người lái đã nhắm quá 0,75 giây lúc rời khung hình thì báo động được giữ, hành khách mở mắt không tắt
    được. Mặt tụt thẳng xuống dưới luôn là người lái (gục xuống). Nếu 20 giây liền chỉ thấy mặt ở chỗ lạ thì coi như
    camera đã bị dịch và đọc mắt bình thường.
  - **Báo động mắt chỉ nghỉ khi đang đo:** hiệu chỉnh lại (giữ nút) thì ngưỡng cũ vẫn canh cho tới tiếng bíp đầu tiên, và
    canh cả giữa hai lần thử. Không bắt đầu được trong 20 giây (mặt chập chờn, không có ai) thì bỏ, giữ ngưỡng cũ và phát
    1 bíp dài. Lần hiệu chỉnh đầu tiên mà thấy mặt chập chờn quá 20 giây thì canh bằng ngưỡng mặc định, không chờ mãi.
    Mất khung lẻ dưới 0,4 giây không làm đếm lại; cần ít nhất 12 khung mở và 5 khung nhắm (trước là 20 và 8).
  - **Độ trễ theo người lái:** mắt được coi là mở lại khi p xuống dưới ngưỡng − min(0,10; nửa khoảng cách tới mức mắt
    mở). Trước đây khi mắt mở 0,30 và nhắm 0,46, một cái chớp mắt làm máy kẹt ở trạng thái nhắm. Khi hai mức gần nhau như
    vậy, cần **hai** khung mở liên tiếp mới tính là mở lại, để một khung đọc nhầm không cắt ngang lần nhắm.
  - **Lỗi camera vĩnh viễn luôn phải nghe được:** đã nhấn nút tắt tiếng một lỗi ngắn, sau đó camera hỏng hẳn
    (`RECOVERY_EXHAUSTED`, `WORKER_STOP_TIMEOUT`) thì còi kêu lại. Nhấn lần nữa mới im.
  - Giữ nút trong lúc lỗi camera không còn gây một lượt hiệu chỉnh bất ngờ khi camera chạy lại.
  - Ngáp: khung không đọc được miệng cũng được tính vào thời gian hụt, nên hai khung há miệng rời nhau không thành một
    cái ngáp. Mô hình ngáp không qua tự kiểm tra thì bị tắt hẳn.
  - `tools/check_production_binary.py` kiểm tra mọi tuỳ chọn chỉ dành cho bàn thử, không chỉ phần tạo lỗi.
- **Đã kiểm tra:** mỗi điểm có bài kiểm tra chạy mã thật của `detect_service.c`: 21 chỗ hỏng trên bản cũ, xanh trên bản
  mới (ASan/UBSan); cố tình cài lỗi vào mã thì bài kiểm tra đều bắt được. Chạy lại 9 log có nhãn với cùng ngưỡng: số lần
  bắt được và báo nhầm giống hệt bản cũ (32/41 và 20/85), tức là không đổi cách xử lý những gì đã đo.
- **Lượt đánh giá thứ hai (01:09)** xác nhận 14 điểm đã sửa và tìm thêm 5 chỗ, đều đã sửa ngay ở trên: tài xế ngồi thấp
  xuống mà rất buồn ngủ thì không đủ 80 % mắt mở để học tư thế, 240 lần nhắm 4 giây trong 1 giờ không kêu (nay kêu 238);
  người gục thẳng xuống bị coi là người khác (nay kêu sau 6,5 giây như trước); hành khách trong hình kéo dài báo động giả
  tới 14 giây (nay 1,4 giây); hai mức gần nhau mà nhiễu thì báo động trễ tới 25 giây (nay khoảng 2 giây); bản phóng to không
  đọc mắt khi mặt chỉ thấy 3 trên 7 khung. Đánh giá viên mô phỏng 98 giờ lái ngẫu nhiên: mọi lần nhắm quá 7 giây đều kêu
  trong 6,5 giây, trừ một lần trong lúc đang hiệu chỉnh.
- **Rủi ro còn lại:**
  - Trong 30 giây đầu ở tư thế mới, lần nhắm vẫn bị giữ lại tối đa 5 giây như D-020.
  - Giữ nút hiệu chỉnh rồi ngủ ngay: báo động kêu giữa các lần thử nhưng bị tiếng bíp của lần thử sau cắt, tới khoảng 32
    giây mới kêu liên tục. Chấp nhận, vì hiệu chỉnh chỉ làm khi xe đỗ.
  - Rời xe mà hành khách ở lại ngủ: sau 20 giây máy đọc mắt hành khách và có thể kêu.
  - Tư thế mới mà mắt mở đọc cao hơn ngưỡng (đầu quay nhiều, kính loá) thì không được học.
  - Người lái đổ người ra khỏi khung hình khi không có ai khác trong hình: vẫn chỉ có 2 nhóm bíp của D-018/D-023. Cần
    người dùng quyết định.

## D-029 – Xem số liệu trực tiếp trên máy tính qua cáp USB
- **Trạng thái:** Accepted · 2026-12-23 (người dùng: "xem có gì hay ho thì thêm vào"); không trái D-009
- **Bối cảnh:** Muốn biết máy đang "nghĩ" gì phải đọc log chữ. Khi đặt camera hoặc đeo kính mới, không có cách nào biết ngay
  máy đọc mắt có rõ không.
- **Quyết định:**
  - Trang `tools/xem_truc_tiep.html`, mở bằng Chrome hoặc Edge trên máy đang cắm board: gương với mắt và miệng vẽ theo số
    máy đọc được, biển trạng thái, độ nhắm mắt trong 60 giây, đánh giá đọc mắt rõ hay không, chỗ ngồi, số liệu chuyến đi.
    Trang chạy ngay trên máy, không cần mạng, không gửi gì đi.
  - Board chỉ gửi **số** qua cáp USB, khoảng 10 lần mỗi giây, và chỉ khi trang hỏi (`LIVE ON`, tự hết sau 60 giây nếu không
    hỏi lại). Không có ảnh, không có gì được lưu. Có trong bản thường vì không khác gì log số đang có.
  - Không ai đọc cổng USB thì việc canh không chậm lại: driver bỏ dòng chữ sau tối đa 50 ms.
  - Trang hạ hai dây DTR, RTS ngay khi mở cổng. Để nguyên như trình duyệt mở ra thì mỗi lần ngắt kết nối board khởi động lại và
    hiệu chỉnh lại từ đầu (đo bằng `tools/page_port_check.py`).
- **Chưa làm:** trang cho điện thoại qua Wi-Fi. Constitution V cấm gửi dữ liệu ra ngoài thiết bị; cần người dùng quyết định.

## D-030 – Quay đầu (nhìn gương, nhìn sang đường) thì chờ như khi rời tư thế lái
- **Trạng thái:** Accepted · 2026-12-23 (làm trong đêm, người dùng xem lại sau); mở rộng D-020
- **Bối cảnh:** Trong hai lượt chụp của D-027, khi đầu quay nhiều thì mắt mở và mắt nhắm sau kính cho số gần như nhau ở mọi mô
  hình (AUC 0,45–0,61; 0,50 là đoán mò). Nhìn gương quá 1,5 giây sẽ báo nhầm. Phần lớn đã được D-020 giữ lại vì mặt lệch sang
  bên, nhưng có bước quay phải mà mặt không lệch đủ.
- **Quyết định:** đo hướng đầu bằng vị trí mũi so với hai mắt (`yaw`). Lệch quá 0,25 so với lúc hiệu chỉnh thì tính là RỜI TƯ
  THẾ: mắt đọc là nhắm được giữ lại tối đa 5 giây rồi mới tính. Đo được: nhìn thẳng thì 9/10 số khung lệch dưới 0,13, quay đầu
  lệch 0,35–0,57. Các luật khác giữ nguyên: đầu gục hoặc nghiêng vẫn là dấu hiệu ngủ gật; mắt đã nhắm quá 0,7 giây rồi đầu mới
  quay thì vẫn kêu sau 1,5 giây; ngồi lâu theo hướng khác với mắt mở thì hướng đó cũng thành tư thế lái (D-028).
- **Đo lại 9 log có nhãn:** số lần nhắm bắt được không đổi (32/41), thời gian báo nhầm 19,4 → 19,0 giây. Lợi ích nhỏ trên log,
  vì các bước quay đầu trong log chỉ dài 4 giây.
- **Rủi ro còn lại:** ngủ đúng lúc đầu đang quay sang bên thì báo động đến sau 6,5 giây thay vì 1,5 giây.

## D-031 – Ghi lại chuyến đi bằng số vào flash của board
- **Trạng thái:** Accepted · 2026-12-23 (làm trong đêm theo "xem có gì hay ho thì thêm vào"; người dùng xem lại sau, tắt được bằng
  `BRINGUP_TRIP_LOG`); không trái D-009 và Constitution V: không có hình, không ra khỏi thiết bị
- **Bối cảnh:** Mọi số đo tới nay đều trên bàn thử có máy tính. Muốn biết trên xe thật máy báo nhầm mấy lần mỗi giờ thì phải có
  cách ghi lại khi chỉ cắm sạc.
- **Quyết định:**
  - Phân vùng `trips` 4 MB trong flash 16 MB có sẵn. Mỗi giây 16 byte (trạng thái, mắt nhắm bao nhiêu phần trăm, vị trí mặt), thêm
    một bản ghi cho mỗi sự kiện. Đủ khoảng 72 giờ, đầy thì ghi đè chuyến cũ nhất. Mỗi ô flash chỉ bị xoá một lần mỗi 72 giờ nên
    không lo mòn.
  - Viết ngay từng giây, byte kiểm tra viết sau cùng: tắt máy xe là mất điện, nhưng chỉ mất tối đa giây đang ghi.
  - Việc canh luôn được ưu tiên: ghi chậm thì bỏ bản ghi, không chờ. Xoá flash làm hai lõi đứng khoảng 50 ms nên làm trước khi
    camera chạy, đủ chỗ cho 3 giờ; lái lâu hơn thì xoá thêm khi không có ai ngồi, hoặc khi thật sự hết chỗ.
  - Đọc lại và xoá bằng trang `tools/xem_truc_tiep.html` qua cáp USB.
- **Đã cân nhắc:** thẻ nhớ (chưa có tài liệu chân của người bán, D-001), Wi-Fi (Constitution V).
- **Rủi ro còn lại:** không có giờ thật, chỉ đếm theo lần bật máy. Ai cầm board và cáp USB đều đọc được số liệu này.

## D-032 – Cái ngáp phải nổi bật khỏi một cái miệng đang ngậm
- **Trạng thái:** Accepted · 2026-12-23 (sửa lỗi thấy trong lượt chạy thử đầu tiên có người ngồi làm việc bình thường); sửa D-022
- **Bối cảnh:** Máy ghi chuyến (D-031) cho thấy trong 21 phút người dùng ngồi làm việc trước camera, máy đếm **55 cái ngáp**. Từ
  phút thứ 5, số đọc miệng nhảy khắp nơi, 0,3–0,9, suốt 15 phút (ăn, nói, chống tay lên cằm, hoặc ngồi thấp và xa: chưa biết).
  Ảnh công khai ở cùng khoảng cách thì đọc đúng 100 %, nên không phải do mặt nhỏ. Ba cái ngáp là đủ để máy khuyên dừng nghỉ.
- **Quyết định:** há miệng 1,5–8 giây chỉ là ngáp khi có thêm hai điều:
  - số đọc trung bình trong lúc đó từ **0,80** trở lên (năm cái ngáp có nhãn: 0,88–0,97; 55 cái nhầm: phần lớn dưới 0,8);
  - trước đó miệng **không há quá 25 %** thời gian, tính trên khoảng 30 giây gần nhất (ngáp có nhãn: nhiều nhất 6 %; 55 cái nhầm:
    khoảng 40–95 %).
  - Miệng ngậm lại chừng một phút thì đếm bình thường trở lại. Trang xem trực tiếp hiện "tạm nghỉ đếm" khi đang ở tình trạng này.
- **Đã kiểm tra:** giữ đủ năm cái ngáp có nhãn; không cái nào trong 55 cái nhầm còn qua được. Mô phỏng 1.600 lượt miệng cử động liên
  tục 15 phút: 0 cái ngáp; 1.600 cái ngáp thật của người vừa lái vừa nói: sót 6.
- **Rủi ro còn lại:** ngáp trong lúc đang ăn hoặc nói liên tục thì không được đếm. Ngáp chỉ là một dấu hiệu phụ; báo động nhắm mắt
  không đổi.

## D-033 – Hai mô hình mắt cùng đọc, lấy trung bình; ngưỡng trở lại mức giữa
- **Trạng thái:** Accepted · 2026-12-23 (sau lượt đo có nhãn đầu tiên ban ngày, đeo kính); **sửa D-027**: bỏ mức chặn "mắt mở + 0,30",
  không dùng một mình v4 nữa
- **Bối cảnh:** Lượt `do_mat_kinh.bat` lúc 11:36 cho v2 và v4 đọc cùng một khung hình. Nhìn thẳng và cúi đầu: cả hai gần như hoàn hảo.
  Quay đầu: v4 đọc nhầm 39 % khung mắt mở, v2 chỉ 7 %. Buổi tối thì ngược lại: nhìn thẳng, v2 nhầm 26–35 %, v4 8–11 %. v4 học từ hai
  lượt chụp buổi tối nên hợp với buổi tối; D-027 đã kết luận quá rộng từ hai lượt đó.
- **Quyết định:**
  - **Mỗi mắt được cả v2 và v4 đọc, lấy trung bình.** Ở mỗi tình huống đã đo, số trung bình gần bằng mô hình tốt hơn; ảnh công khai
    có kính, mắt nhắm: v4 một mình 93 %, trung bình 99 %. Tốn thêm 10 ms mỗi khung (đo trên board với cùng ảnh: 27 → 37 ms); khi thấy
    mặt còn trung bình 14–15 khung mỗi giây, trước là 18–21.
  - **Ngưỡng là trung điểm** giữa mắt mở và mắt nhắm như D-019 (tối cùng ngày D-034 đổi thành 60 % quãng đường). Mức chặn "mắt mở + 0,30" của D-027 làm ngưỡng tụt còn khoảng 0,32, trong
    khi mắt mở lúc quay đầu đọc 0,3–0,6. Chạy lại cả chuỗi quyết định: báo nhầm ban ngày 9,2 giây với bản đêm qua, ngưỡng giữa còn 0 giây
    với v4 và 4,2 giây với trung bình (một lần, xem báo cáo); buổi tối từ 2/26 bước xuống 0/26.
  - **Đầu quay mạnh không phải mặt người khác:** khi quay đầu nhiều, hai mắt sát lại còn một nửa nên 63 khung bị coi là hành khách và
    không được canh. Nay so thêm khoảng cách từ mắt xuống mũi, thứ không đổi khi quay đầu.
  - **Phóng to khuôn mặt vẫn tắt.** Có giúp khi quay đầu nhưng ít, nhìn thẳng thì không khác. Không đáng để mất khung hình rộng.
- **Cái giá:** ngưỡng cao hơn thì buổi tối bắt được 4/15 bước nhắm mắt thay vì 7/15. Ba bước mất thêm: hai lúc quay đầu, một lúc cúi. Con số
  tuyệt đối thấp vì mỗi bước chỉ dài 5 giây, người thử nhắm muộn 1–3 giây, và rời tư thế lái thì được giữ lại tối đa 5 giây (D-020, D-030);
  người ngủ thật nhắm lâu hơn thế. Người dùng đã nhiều lần yêu cầu ưu tiên bớt báo nhầm.
- **Rủi ro còn lại:** vẫn chỉ một người, một cặp kính. Nhắm mắt lúc đầu đang quay mạnh rồi mở ra mà đầu vẫn quay thì còi có thể kêu thêm vài
  giây.

## D-034 – Máy tự bắt đầu canh, không bắt làm theo bíp; ngưỡng đi theo người lái
- **Trạng thái:** Accepted · 2026-12-23 (người dùng: "làm việc tiếp theo"; chọn theo số liệu máy ghi chuyến của chính ngày này); sửa D-019,
  D-025, D-026, D-033
- **Bối cảnh:** Đọc máy ghi chuyến cho cả ngày 23/12: có 5 lần bật máy mà người dùng ngồi trước camera ngoài các lượt đo. **Cả 5 lần hiệu
  chỉnh đều hỏng cả 3 lượt**, vì người đang làm việc không làm theo tiếng bíp. Mỗi lần mất khoảng 35 giây kêu bíp mà không canh, rồi máy lấy
  ngưỡng dự phòng từ 0,29 tới 0,80. Hai lần hỏng nặng: ngưỡng 0,29 kêu 8 lần trong 3 phút; lần kia tư thế gốc lấy lúc đang ngồi xuống nên
  người lái bị coi là hành khách trong phần lớn 100 giây sau đó.
- **Quyết định:**
  - **Tự bắt đầu:** ngồi yên 3 giây mà mắt đọc là mở thì đó là tư thế lái, máy phát 3 bíp và canh. Không ngồi yên, cúi xem điện thoại hoặc
    ngủ từ đầu thì sau 15 giây vẫn canh, tư thế lấy sau. Không còn tiếng bíp nào phải làm theo lúc bật máy.
  - **Ngưỡng đi theo người lái:** máy nhớ các số đọc trong khoảng một phút gần nhất; mức 40 % là "mắt mở của người này, với kính này, ánh sáng
    này". Chớp mắt, liếc đồng hồ và cả người rất buồn ngủ không làm mức đó xê dịch. Trong lúc mắt đang nhắm, số đọc chỉ tính 1/4, nên một phút
    ngủ không biến thành "mở"; ngược lại ánh sáng đổi hẳn thì trong ba phút máy cũng quen lại.
  - **Ngưỡng = mắt mở + 60 % quãng đường tới mắt nhắm** (thay cho điểm giữa). Mắt nhắm lấy là 0,92, mức đo được ở mọi lượt với hai mô hình.
    Mắt đọc rõ thì ngưỡng khoảng 0,57; mắt mở đọc 0,45 (kính loá, nhìn màn hình thấp) thì ngưỡng 0,73.
  - **Hiệu chỉnh hai bước chỉ khi giữ nút BOOT 2 giây.** Đo được thì mức nhắm riêng thay cho 0,92; hỏng 3 lượt thì giữ nguyên mức đang dùng.
  - **Người ngồi gần camera hơn lúc đầu không phải người lạ:** khoảng cách sang bên tính theo khuôn mặt lớn hơn trong hai lần.
- **Số liệu** (`reports/011-auto-start/01-why-and-check.md`): ba lượt có nhãn đọc bằng cả hai mô hình: số bước mắt mở bị báo nhầm không tăng
  (0–1/46), báo nhầm ban ngày 4,2 → 0 giây, bắt được 7/20 như trước. Chuyến ngồi làm việc 20 phút chạy lại: ngưỡng cố định 0,46 kêu 17 lần,
  cách mới 5 lần. Trên board, có người ngồi, buổi tối: tự canh sau 4,3 giây.
- **Cái giá:** ai có mắt nhắm sau kính chỉ đọc khoảng 0,4 (như v2 tối 15/12) thì mức tự động sẽ bỏ sót; bảy lượt cũ chỉ có số của v2 tụt từ
  23/26 xuống 6/26. Với cả hai mô hình chưa gặp lại mức thấp như vậy. Vì thế hướng dẫn dùng có bước **thử nhắm mắt 2 giây khi xe còn đỗ**; không
  kêu thì giữ nút BOOT để hiệu chỉnh.
- **Rủi ro còn lại:** mới một người. Mắt lim dim rất lâu làm ngưỡng nhích lên theo, nhưng không bao giờ quá 0,80.
- **Buổi tối thật đầu tiên vẫn báo nhầm 12 lần trong 16,5 phút** khi người dùng ngả lưng ra sau: xem D-035.

## D-035 – Chưa chắc là nhắm thì chờ lâu hơn
- **Trạng thái:** Accepted · 2026-12-24 (người dùng: "việc ngưỡng thấp quá dẫn đến việc hay báo nhầm", "hãy sử dụng phương án bạn cho là tốt
  nhất tối ưu nhất"); bổ sung D-005, D-020, D-034
- **Bối cảnh:** Ngay sau khi nạp D-034, người dùng ngồi làm việc buổi tối như thường, đeo kính. Máy ghi chuyến: 4 phút đầu yên, sau đó người dùng
  ngả lưng ra sau và máy kêu 12 lần. Số đọc từng khung (`tools/live_log.py`) cho thấy vì sao:
  - Ngồi gần (hai mắt cách nhau từ 32 px trong ảnh), mắt mở đọc 0,04–0,09. Ngả ra xa (dưới 28 px) thì đọc 0,45–0,55, từng mắt nhảy từ 0,2 tới
    0,95 giữa hai khung liền nhau, và hai mắt lệch nhau 0,3–0,4.
  - Không ngưỡng nào tách được từng khung như vậy với mắt nhắm thật. Nhưng **trung bình** thì tách được: trong 15 phút ghi từng khung không có
    1,5 giây nào mắt mở đạt trung bình 0,80, còn cả 5 lần nhắm thật khi nhìn thẳng (ba lượt có nhãn) đạt 0,89–0,99.
- **Quyết định:**
  - Mỗi lần mắt vượt ngưỡng nhắm, máy tính số đọc trung bình của lần đó (của giây gần nhất nếu lâu hơn).
  - **Chắc:** trung bình từ mức "ngưỡng + 60 % quãng đường tới mắt nhắm" trở lên (thường 0,78–0,85). Tính ngay như trước: bíp nhắc ở 0,75 giây,
    báo động ở 1,5 giây.
  - **Chưa chắc:** thấp hơn mức đó. Máy giữ lại 2,5 giây; hết 2,5 giây mà mắt vẫn chưa mở thì tính là nhắm, nên báo động ở **4 giây**. Lần chưa
    chắc mà mắt mở lại thì không kêu gì và không tính vào dấu hiệu buồn ngủ.
  - Bắt đầu như nhắm rồi trung bình tụt xuống trước 1,5 giây thì quay lại "chưa chắc". Còi đã kêu thì không rút lại.
  - Cúi nhìn xuống vẫn giữ tối đa 5 giây như D-020, tính từ lúc mắt bắt đầu trông như nhắm; hai lần chờ không cộng vào nhau.
  - Chỉ số đọc "mở" mới kết thúc một lần chờ, nên luật này làm báo động đến chậm hơn chứ không bao giờ chặn: 600.000 giấc ngủ ngẫu nhiên
    (tư thế, độ chắc, mất mặt ngắn đổi lung tung) đều được báo trong 6,5 giây.
- **Số liệu** (`reports/011-auto-start/02-not-sure.md`): chạy lại hai buổi ngồi thật dài nhất: 11 → 1 và 6 → 1 lần báo, lời khuyên nghỉ 21 → 3.
  Ba lượt có nhãn: báo nhầm 1 → 0/46, bắt được 7 → 6/20 (lần mất: quay đầu sang phải, số đọc 0,75, chỉ nhắm 2,9 giây). Lái giả lập 1.000 giờ:
  12.703 giấc ngủ, sót 1; mắt nhắm đọc từ 0,88 thì báo sau 1,6 giây, từ 0,70 thì 2,9 giây.
- **Cái giá:** người có mắt nhắm chỉ đọc 0,6–0,75 (kính loá, quay đầu) được báo chậm hơn 2,5 giây. Ở 60 km/h đó là thêm khoảng 40 m. Hiệu chỉnh
  bằng nút BOOT đo mức nhắm riêng, khi đó "chắc" được tính theo mức của chính người đó. Với người như vậy, các lần chớp dài dưới 2,5 giây cũng
  không vào lời khuyên nghỉ, và nhắm lưng chừng dưới 3,25 giây rồi đổ ra khỏi khung hình thì không có hai bíp dài của D-018.
- **Vẫn còn:** mắt hạ hẳn mí xuống để nhìn thứ ở thấp trông giống hệt nhắm mắt. Máy vẫn kêu sau 1,5 giây nếu đầu đứng yên, sau 6,5 giây nếu cúi.

---

## Câu hỏi còn mở

- Board đã xác nhận có khe microSD; bảng chân camera và các chân còn trống
  vẫn cần tài liệu chính thức của người bán (D-001).
- ~~Mô hình nhận diện mắt nào đạt FPS và độ chính xác chấp nhận được? (D-004)~~ Đã chốt 2026-12-14.
- Tỷ lệ báo nhầm chấp nhận được mỗi giờ? X = 1,5 s đã chốt cho phiên bản 1 (D-005).
- Mạch đệm và loại còi lớn cho bản dùng trong xe (D-013).
- Người lái đổ người ra khỏi khung hình khi trong xe không còn ai khác: kêu tới khi có người (an toàn hơn, nhưng rời ghế ngay
  sau một cái chớp mắt cũng sẽ kêu lâu) hay giữ 2 nhóm bíp như D-018/D-023?
- Có cho xem trạng thái trên điện thoại qua Wi-Fi không (chỉ số, trong xe, không ra Internet)? Phải sửa Constitution V (D-029).
- ~~Có bật phóng to khuôn mặt bằng cảm biến không? (D-027)~~ Đã đo 2026-12-23: giúp ít, vẫn tắt (D-033).
- ~~Mẫu bíp khi lỗi camera cho thiết bị hoàn chỉnh? (D-007)~~ Đã chốt 2026-12-14.

## D-016 – Ngoại lệ D-009: lấy ảnh vùng mắt để gỡ lỗi (tạm thời)
- **Trạng thái:** Đã đóng 2026-12-14 (log có ảnh đã xóa) · 2026-12-09
- **Quyết định:** Người dùng đồng ý cho một lượt chẩn đoán ngắn của spike 003: board gửi qua USB
  các ô mắt xám 32×32 mà model mắt nhận và một ảnh mặt xám 64×64, khoảng 2 lần mỗi giây trong
  khoảng 30 giây, vào `build/face-eye-spike/spike.log` trên máy của người dùng. Board không lưu ảnh; công cụ AI
  đọc các ảnh này trong phiên gỡ lỗi, ngoài ra không gửi đi nơi nào khác. Dùng để kiểm tra ô cắt mắt có
  nằm đúng trên mắt không.
- **Hệ quả:** Chế độ `SPIKE_APP_MODE_DIAG` chỉ có trong spike, mặc định tắt sau lượt chẩn đoán. Log
  chứa ảnh được xóa khi gỡ lỗi xong. Firmware chính vẫn theo D-009.
- **Đóng (2026-12-14):** Gỡ lỗi xong. Theo yêu cầu của người dùng đã xóa 11 log có ảnh trong
  `build/face-eye-spike/` (diag, size/clock sweep, snapshots, camera tune, từ 09/12 đến 10/12), cùng các bản
  sao và ảnh xem trước trong không gian làm việc của công cụ AI. Đã kiểm tra: không còn log nào chứa ảnh. Các
  log được nhắc ở D-017 vì thế không còn; số liệu tóm tắt vẫn giữ trong D-017. Log của các bài test đầy đủ
  chỉ có số nên được giữ lại.

## D-017 – Clock camera và ảnh vỡ
- **Trạng thái:** Accepted; đã áp dụng cho firmware chính 2026-12-14 · 2026-12-09
- **Phát hiện:** Trên board ESP32-S3 + OV3660 này, XCLK 24 MHz và preset 29,6 FPS hiện tại (XCLK khoảng
  26,7 MHz) cho ra khung ảnh vỡ (sọc ngang, sai bit) ở cả 320×240 lẫn 640×480. Với cấu hình mặc định
  của driver, XCLK 12 MHz và 16 MHz cho ảnh sạch ở 320×240 (6/6 ảnh mẫu, thấy mặt 100%); 640×480 ở
  16–20 MHz vẫn có 1/6 ảnh vỡ. Bằng chứng: `build/face-eye-spike/spike-20261209-1150-clock-sweep.log`,
  `spike-20261209-1154-clock-sweep2.log` (log có ảnh, theo D-016). Kiểm tra `invalid=0` cũ chỉ xét
  thông tin khung nên không phát hiện lỗi này.
- **Hướng đi:** Spike 003 dùng 320×240, XCLK 16 MHz (khoảng 8–9 FPS). Firmware chính cần hạ XCLK;
  tìm thông số cảm biến (binning, PLL nội) để đạt 10–15 FPS mà giữ XCLK thấp.
- **Cập nhật 2026-12-09 tối – đã thử binning/PLL:** Chỉ chụp (không chạy AI), preset binning 2×2 ở
  320×240 cho ảnh sạch, 17,5 FPS (16 MHz) và 21,7 FPS (20 MHz). Nhưng khi chạy cả bộ dò mặt và CNN mắt
  trên từng khung, preset ở 12/16/20 MHz vỡ 95–98% khung (ảnh lệch, xé dòng), và cấu hình mặc định ở
  20 MHz vỡ 85%. Chỉ cấu hình mặc định ở 16 MHz giữ sạch (0 khung vỡ, 7,7–8,9 FPS). Bằng chứng:
  `spike-20261209-1224-camera-tune.log`, `spike-20261209-2217-camera-tune-load.log` và log của lần đo
  22:20 (có ảnh, theo D-016). Bài học: phải đo camera **khi đang chạy AI**, vì đo riêng camera cho kết quả
  sai.
- **Quyết định (2026-12-09, đã thay ở dưới):** Dùng cấu hình mặc định của driver, 320×240, XCLK 16 MHz
  (khoảng 8 FPS).
- **Cập nhật 2026-12-10/14 – nguyên nhân thật và cách sửa:** Driver esp32-camera 2.1.9 với
  `CONFIG_CAMERA_PSRAM_DMA=y` cho DMA ghi thẳng vào khung ảnh trong PSRAM. Khi ESP-DL đọc/ghi PSRAM liên
  tục, DMA bị mất dữ liệu và không báo lỗi, nên ảnh bị xé hoặc lệch. Tắt chế độ này
  (`cam_set_psram_mode(false)` trước `esp_camera_init`, gọi là "copy mode") thì DMA ghi vào bộ đệm trong
  SRAM, task camera chép sang PSRAM. Khung tràn được phát hiện (`FB-OVF`, `FB-SIZE`) và bị bỏ, không lọt
  ảnh hỏng. Đo có tải AI: ở copy mode, cả 6 cấu hình (mặc định 16/20 MHz, preset 16/20/26,7 MHz) đều
  0% khung vỡ (`spike-20261210-1951-camera-copymode-noface.log`). Test đầy đủ ngày 2026-12-14 (đeo
  kính): preset 20 MHz ở copy mode đạt **13,5 FPS** (tính cả model mắt chạy kèm để so sánh), thấy mặt
  100%, 0% khung vỡ; mặc định 16 MHz chỉ đạt 8,8 FPS. CNN v2 tách mở/nhắm 99,8% ở ngưỡng 0,80; cảnh báo
  đúng cả 2 lần nhắm 4 s, không báo nhầm, kể cả khi chớp mắt tự do
  (`spike-20261214-1210-full-preset20copy-v2v3.log`).
- **Quyết định (2026-12-14):** 320×240 RGB565, preset binning/PLL hiện có, XCLK 20 MHz, **tắt PSRAM DMA
  (copy mode)**. Cấu hình mặc định 16 MHz có PSRAM DMA làm phương án dự phòng; spike 003 đo cả hai ở pha 1
  và tự chọn. Firmware chính cần áp dụng: `CONFIG_CAMERA_PSRAM_DMA=n` (hoặc `cam_set_psram_mode(false)`),
  XCLK 20 MHz, và một bước kiểm tra khung vỡ khi chạy có tải.
- **Đã áp dụng (2026-12-14):** Firmware chính dùng XCLK 20 MHz (bộ chia 8) và tắt PSRAM DMA. Đo 125 s:
  22,2 FPS, 2685 khung hợp lệ, 0 khung lỗi, không có FB-OVF, `FINAL_LOG PASS`
  (`reports/001-camera/30-d017-copy20-check.md`). Phần kiểm tra khi có tải AI làm ở tính năng nhận diện.
