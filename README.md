# ESP32-S3 – Cảnh báo tài xế ngủ gật

> **Trạng thái:** Feature 001 bring-up OV3660 đã hoàn tất trên
> ESP32-S3 CAM N16R8; bản thường có log xác nhận 125 giây tại
> [`07-final-check.md`](reports/001-camera/07-final-check.md).
> Feature 002 (còi, LED và máy trạng thái cảnh báo, đầu vào giả lập) đã chạy trên board, xem
> [`06-final-check.md`](reports/002-alert/06-final-check.md). Nhận diện mắt đã thử ở spike 003 và
> chưa được ghép vào firmware chính.
> Mọi quyết định nằm trong [`docs/DECISIONS.md`](docs/DECISIONS.md).

## Mục tiêu

Một thiết bị nhỏ đặt trong xe. Camera quan sát khuôn mặt tài xế; nếu mắt
**nhắm liên tục quá X giây** thì thiết bị phát còi cảnh báo.
Toàn bộ xử lý diễn ra **trên thiết bị**, không cần mạng.

Giá trị X dự kiến mặc định là 1,5 giây và sẽ được chỉnh bằng thực nghiệm.

## Lưu ý an toàn

Đây là dự án thử nghiệm, **chỉ hỗ trợ, không thay thế** việc nghỉ ngơi khi
lái xe. Nếu buồn ngủ, hãy dừng xe ở nơi an toàn. Chưa được kiểm chứng để
dùng trên đường thật.

## Phần cứng

| Thành phần | Chi tiết |
|---|---|
| Vi điều khiển | ESP32-S3 module N16R8 (16 MB flash, 8 MB PSRAM octal) |
| Camera | OV3660 |
| Loa cảnh báo | Loa hai dây ở GPIO2, nối tiếp 200 Ω, âm 2 kHz (PWM). Chỉ dùng trên bàn thử; bản trong xe cần mạch đệm cho còi lớn (D-013) |
| LED trạng thái | GPIO3, nối tiếp 200 Ω, mức 1 là sáng |

Board thực tế có khe microSD nhưng feature 001 không dùng. Bảng chân camera
đã chạy trên board. Chân loa và LED đã được xác nhận bằng phép thử có người quan sát
(`reports/002-alert/01-pin-probe-check.md`).

## Chạy feature 001 trên bàn thử

Theo lựa chọn của người dùng, firmware hiện dùng cấu hình khoảng **29,6 FPS**:
QVGA RGB565, toàn vùng cảm biến, binning 2x như bản gốc, PLL SYSCLK khoảng
53,33 MHz, PCLK khoảng 17,78 MHz, HTS 2300/VTS 783. Mức 85,03 FPS là kết quả
thử nghiệm giảm mẫu mạnh hơn, không phải cấu hình dùng thường.
Chưa đánh giá độ chính xác nhận diện mắt. Xem [báo cáo FPS](reports/001-camera/20-fps-result.md).
Bản đo qua COM4 dùng USB Serial/JTAG làm console chính;
với cổng này thêm `--usb-jtag` vào lệnh capture. Mặc định repo vẫn dùng UART.

- ESP-IDF **v5.5.2**, target `esp32s3`; `espressif/esp32-camera` **2.1.9**
  được ghim trong `main/idf_component.yml` và `dependencies.lock`.
- Gắn sẵn FFC khi chưa cấp điện. Dùng cổng **USB-UART/CH343** để nạp và đọc
  Serial 115200 baud; số COM có thể thay đổi.
- Trong terminal đã kích hoạt ESP-IDF v5.5.2, chạy:

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COM5 flash
python tools/capture_serial.py --port COM5 --seconds 125 --output reports/001-camera/local-final.log
./tests/host/run_tests.ps1
```

Thay `COM5` bằng cổng hiện tại. Bản thường phải có
`CONFIG_BRINGUP_FAULT_INJECTION` tắt. Kỳ vọng thứ tự
`BOOT_INFO` → `PSRAM_TEST result=PASS` → `CAMERA_INIT phase=boot` →
`FRAME_REPORT` mỗi khoảng 5 giây. Log chỉ ghi metadata, không ghi ảnh.
Ở cấu hình trước khi tối ưu, QVGA RGB565, XCLK yêu cầu 24 MHz, hai framebuffer
và PSRAM 80 MHz, board đã đo ổn định **14,81 FPS** trong 125 giây
([kết quả đo](reports/001-camera/09-fps-optimization.md)).
Thử CPU 240 MHz cùng PSRAM DMA vẫn cho 14,81 FPS. Yêu cầu XCLK 24 và 26 MHz
đều chọn bộ chia 6 từ nguồn 160 MHz, tức cùng xung danh định khoảng 26,67 MHz;
phép thử này chưa xác định FPS tối đa. Xem
[báo cáo đính chính](reports/001-camera/14-fps-followup.md).
Hướng dẫn kiểm tra và giải thích các trường Serial ở
[`quickstart.md`](specs/001-bringup-ov3660-camera/quickstart.md) và
[`serial.md`](specs/001-bringup-ov3660-camera/contracts/serial.md).

## Cách hoạt động (dự kiến)

```
Camera → phát hiện mặt → cắt vùng mắt → phân loại mắt mở/nhắm
       → bộ đếm thời gian nhắm → máy trạng thái → còi
```

Các trạng thái dự kiến: `TỈNH` → `NGHI NGỜ` (bíp nhẹ) → `BÁO ĐỘNG` (còi lớn),
cùng hai trạng thái đặc biệt `LỖI CAMERA` và `KHÔNG THẤY MẶT`.

## Phạm vi phiên bản 1

- Có: phát hiện nhắm mắt ban ngày, báo động hai mức, xử lý lỗi camera rõ ràng.
- Không có: hoạt động ban đêm (cần camera NoIR và đèn hồng ngoại), lưu ảnh/video,
  kết nối mạng, nguồn 12 V trên xe (giai đoạn đầu cấp nguồn qua USB).

## Lộ trình (mỗi mục là một feature nhỏ trong Spec Kit)

1. Bring-up camera: khởi tạo OV3660, lấy khung hình, báo lỗi rõ ràng.
2. Còi + máy trạng thái với đầu vào giả lập (nút bấm / lệnh Serial).
3. Spike nhận diện mắt mở/nhắm: đo FPS và độ chính xác trên board.
4. Ghép nhận diện vào máy trạng thái và còi.
5. Hiệu chuẩn theo từng người, xử lý "không thấy mặt".
6. Ghi log chuyển trạng thái (Serial, sau đó microSD nếu board hỗ trợ).

## Công cụ

- Framework: ESP-IDF (cài qua tiện ích Espressif IDF cho VS Code).
- Quy trình: Spec Kit (`constitution → specify → clarify → plan → tasks → implement`).

## Cấu trúc thư mục (dự kiến)

```
README.md
docs/DECISIONS.md      # nhật ký quyết định
.specify/              # Spec Kit (constitution, template)
specs/                 # mỗi feature một thư mục
main/, components/     # firmware ESP-IDF và logic thuần
tests/host/            # test PC cho máy trạng thái
reports/001-camera/    # bằng chứng build, cấu hình và Serial trên board
```
