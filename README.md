# ESP32-S3 – Cảnh báo tài xế ngủ gật

Thiết bị nhỏ đặt trước mặt người lái. Camera nhìn mắt và miệng, mạch ESP32-S3 tự phân tích bằng AI: nhắm mắt quá 1,5 giây
thì còi kêu; có dấu hiệu buồn ngủ dần thì khuyên dừng xe nghỉ. Mọi thứ chạy **ngay trên mạch**: không cần mạng, không lưu
và không gửi hình ảnh.

> **Trạng thái (2026-12-29):** đủ chức năng trên bàn thử với một người dùng. Chưa thử trên xe đang chạy, chưa thử với nhiều
> người. Mọi quyết định và lý do nằm trong [`docs/DECISIONS.md`](docs/DECISIONS.md).

## An toàn

Đây là dự án thử nghiệm, **chỉ hỗ trợ, không thay thế** việc nghỉ ngơi khi lái xe. Buồn ngủ thì dừng xe ở nơi an toàn. Loa
đang dùng là loa nhỏ trên bàn thử; bản dùng trong xe cần mạch đệm và còi lớn (D-013).

## Cách dùng

1. Đặt camera cách mặt 40–50 cm, gần ngang mắt, đủ sáng để thấy rõ mặt. Xa hơn nữa mà đeo kính thì máy đọc mắt kém hẳn. Mở
   `tools/xem_truc_tiep.html` một lần để xem đã đặt đúng chỗ chưa: mắt nên nằm khoảng giữa khung hình, không sát mép trên. Gá camera
   cho chắc. Lỡ xoay nó khi máy đang chạy thì rút cáp cắm lại, vì máy còn nhớ tư thế cũ.
2. Cấp điện, ngồi vào lái như bình thường. **Không phải làm gì thêm:** khi bạn ngồi yên nhìn đường khoảng 3 giây, máy kêu **3 bíp**
   là bắt đầu canh. Sau đó máy tự chỉnh theo mắt của bạn và ánh sáng. **Không nghe 3 bíp thì đừng dựa vào máy:** máy không tự biết loa
   có kêu hay không. Không nghe thì kiểm tra dây loa (GPIO2 và GND).
3. Thử ngay khi xe còn đỗ: nhắm hẳn mắt, còi phải kêu sau khoảng 2 giây, mở mắt là im. Nếu phải chờ tới 4 giây hoặc không kêu thì đặt
   camera gần lại, rồi hiệu chỉnh kỹ một lần: **giữ nút BOOT 2 giây** và làm theo tiếng bíp.

   | Nghe | Làm |
   |---|---|
   | 1 bíp | Mở mắt bình thường, nhìn như khi lái |
   | 2 bíp | Nhắm hẳn mắt cho tới khi nghe 3 bíp |
   | 3 bíp | Xong. Máy canh tiếp sau 1 giây |
   | 1 bíp dài 1 giây | Chưa đo được, máy tự làm lại (tối đa 3 lần, sau đó giữ mức đang dùng) |

   Máy vẫn nhớ đã lái bao lâu và đã buồn ngủ mấy lần.

### Các tiếng bíp và đèn

| Chuyện gì | Loa | Đèn |
|---|---|---|
| Bắt đầu canh (một lần, sau khi cấp điện) | 3 bíp | nháy theo |
| Đang canh, mọi thứ bình thường | im | sáng đều |
| Mắt nhắm 0,75 giây | 1 bíp ngắn mỗi giây | nháy theo |
| Mắt nhắm 1,5 giây | bíp nhanh, dày hơn sau 3 giây; tối đa 1 phút, im ngay khi mở mắt | nháy theo |
| Mắt như nhắm mà chưa chắc (lim dim, kính loá) | im trong 3 giây đầu, sau đó như hai dòng trên: báo động ở giây thứ 4 | sáng đều |
| Dấu hiệu buồn ngủ, ngáp nhiều, hoặc lái 2 giờ | "bíp-bíp" hai lần | nháy theo |
| Không đủ tỉnh táo, nên tấp vào nghỉ | "bíp-bíp-bíp-bíp" ba lần | nháy theo |
| Không thấy mặt (rời ghế) | im | nháy chậm |
| Mất mặt ngay sau khi vừa nhắm mắt | 2 bíp dài, thêm một lần sau 15 giây | nháy chậm |
| Camera hỏng | 3 tiếng rất ngắn, 5 giây một lần | nháy theo |

### Nút BOOT

- **Nhấn:** tắt tiếng đang kêu. Lần nhắm mắt sau vẫn kêu bình thường.
- **Giữ 2 giây:** hiệu chỉnh kỹ theo tiếng bíp (bình thường không cần).
- Đừng giữ nút lúc cắm điện: board sẽ vào chế độ nạp chương trình và không chạy.

## Máy quyết định thế nào

```
Camera 320×240 → tìm mặt và 5 điểm mốc (ESP-DL) → cắt hai mắt và miệng → 3 mạng CNN int8 (mắt nhắm? hai mô hình, lấy trung bình; đang ngáp?)
→ ngưỡng riêng của người lái, tư thế lái → máy trạng thái còi và đèn
                                         → thống kê nhiều phút: tỉ lệ nhắm mắt, chớp dài, ngáp, giờ lái → lời khuyên nghỉ
```

- **Ngưỡng riêng** đi theo bạn suốt chuyến: máy nhớ mắt mở của bạn đọc bao nhiêu trong khoảng một phút gần nhất (kính, ánh sáng, chỗ
  ngồi) và đặt ngưỡng ở 60 % quãng đường từ đó tới mắt nhắm. Không cần làm theo bíp (D-034).
- **Chưa chắc thì chờ:** mắt nhắm thật đọc gần kịch trần. Số đọc lưng chừng có thể là mắt lim dim sau kính, nên phải kéo dài 4 giây
  mới báo động (D-035).
- **Cúi xem điện thoại, nhìn gương** làm mắt trông như nhắm, nên khi cả người rời tư thế lái hoặc đầu quay sang bên, máy chờ
  thêm tối đa 5 giây rồi mới tính (D-020, D-030). Ngồi lâu ở tư thế mới với mắt mở thì tư thế đó cũng thành tư thế lái (D-028).
- **Người ngồi bên cạnh** không gây báo động và cũng không tắt được báo động của bạn (D-028).
- **Buồn ngủ dần** được so với chính bạn lúc đầu chuyến đi, không so với người khác (D-021).

## Mô hình và kết quả

Ba mạng CNN cùng kiến trúc: hai mạng cho mắt (cùng đọc từng mắt rồi lấy trung bình), một mạng cho miệng. Mỗi mạng nhận ô xám 32×32, có 4 lớp
tích chập 3×3 và 60.465 tham số; nén về int8 còn khoảng 70 KB, mỗi lần chạy 5,3 ms. Mỗi ảnh chạy 5 lần, cả máy đạt 14–15 ảnh mỗi giây.
Bộ tìm mặt là mạng có sẵn của Espressif.

| Đo trên | Kết quả |
|---|---|
| 876 ảnh mặt do máy tạo, chưa từng học, đo trên board | F1 99,3 % |
| Một người đeo kính, ban ngày, nhìn thẳng | độ chính xác cân bằng 98,4 % |
| 4 người lạ (ảnh hồng ngoại), từng mạng mắt | khoảng 91 % |
| 2 người lạ đeo kính, từng mạng mắt | 65–74 % |
| Nhắm mắt thử, ban ngày, nhìn thẳng | báo đủ 9 trên 9 lần |
| Ba lượt khó hơn: buổi tối, quay đầu nhiều, mỗi lần nhắm 4–5 giây | báo 6 trên 20 lần |

Số đo và cách đo nằm trong `reports/008-glasses` và `reports/011-auto-start`.

**Dữ liệu huấn luyện** (không nằm trong repo): MRL Eye (http://mrl.cs.vsb.cz/eyedataset.html), [closed-open-eyes](https://huggingface.co/datasets/MichalMlodawski/closed-open-eyes)
(ODC-BY), [yawning-people](https://huggingface.co/datasets/c3rl/yawning-people) (MIT), và 1.446 ô mắt tự chụp đã xoá sau khi học xong. Script: `spikes/003-face-eye/training`, `spikes/006-yawn/training`.

## Giới hạn đã biết

- **Đeo kính, quay đầu nhiều:** máy đọc mắt kém hẳn, nhất là buổi tối, nên báo động ở tư thế đó đến chậm hơn (tối đa 6,5 giây). Nhìn
  thẳng ban ngày thì đọc đúng khoảng 99 %.
- Một trong hai mô hình mắt học thêm từ một người đeo kính; người khác dùng thì nên đo trước bằng `tools/do_mat_kinh.bat`.
- Hạ mí mắt nhìn xuống mà đầu không cúi thì camera thấy giống nhắm mắt: kêu sau 1,5 đến 4 giây. Cười híp mắt cũng có thể gây kêu nhầm.
- Đeo kính mà ngồi xa hơn khoảng 55 cm, buổi tối: mắt mở đọc lưng chừng. Luật "chưa chắc thì chờ" bớt được phần lớn báo nhầm ở chỗ đó,
  nhưng nhắm mắt thật cũng được báo chậm hơn. Đặt camera gần lại là tốt nhất.
- Trời tối hẳn thì camera này không thấy mặt: cần camera hồng ngoại và đèn hồng ngoại.
- Ngáp che miệng, hoặc ngáp trong lúc đang ăn hay nói liên tục, thì không đếm được (D-032).
- Người lái đổ hẳn ra khỏi khung hình: chỉ có 2 nhóm bíp dài, vì máy không phân biệt được với rời ghế.
- Camera bị lệch khi xe đang chạy: lệch ít thì máy quen lại sau khoảng 30 giây; lệch nhiều thì dễ báo nhầm; mất hẳn mặt thì còi im, chỉ
  có đèn nháy chậm. Tấp vào chỗ an toàn, chỉnh lại camera rồi rút cáp cắm lại.
- Báo nhầm chưa đạt mục tiêu dưới 3 lần mỗi giờ.

## Xem trực tiếp trên máy tính

Cắm board vào máy tính bằng cáp USB, mở `tools/xem_truc_tiep.html` bằng Chrome hoặc Edge, bấm **Kết nối board**. Trang cho
thấy mắt và miệng như máy đang đọc, máy đọc có rõ không, ngồi đã đúng chỗ chưa, và số liệu của chuyến đi. Board chỉ gửi số qua
cáp, không có hình; trang không cần mạng và không gửi gì đi. Chưa có board thì bấm **Xem thử không cần board**. (D-029)

Dùng nó khi đặt camera hoặc đổi kính: chỉnh tới khi trang báo "Rõ".

**Chuyến đã ghi:** board tự ghi lại mỗi chuyến bằng số (mỗi giây một dòng, khoảng 72 giờ gần nhất), kể cả khi chỉ cắm sạc trên
xe. Về nhà cắm vào máy tính, bấm **Chuyến đã ghi** để xem lại từng lần báo động, lưu ra tệp CSV hoặc xoá hết. (D-031)
Hoặc bấm đúp `tools/doc_chuyen_di.bat`: đọc mọi chuyến và in bản tóm tắt, không làm board khởi động lại.

## Phần cứng

| Thành phần | Chi tiết |
|---|---|
| Vi điều khiển | ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM octal) |
| Camera | OV3660, 320×240 RGB565, XCLK 20 MHz |
| Loa | Loa hai dây giữa GPIO2 và GND, âm 2 kHz. Mạch thử hiện chưa có điện trở ở nhánh này |
| Đèn | GPIO3 → điện trở 200 Ω → LED → GND |
| Nút | Nút BOOT có sẵn trên board (GPIO0) |

**Nên thêm một điện trở 200 Ω hoặc một transistor cho loa.** Nối loa thẳng vào chân thì không có gì giới hạn dòng, trái với D-013.

## Dựng, nạp, kiểm tra

ESP-IDF **v5.5.2**, target `esp32s3`. Cổng USB gốc của board (USB Serial/JTAG) dùng để nạp và xem log.

```powershell
idf.py build
idf.py -p COM4 flash
python tools/capture_serial.py --port COM4 --seconds 125 --output build/board-run/log.txt --usb-jtag
./tests/host/run_tests.ps1                                    # bài kiểm tra trên PC
python tools/check_production_binary.py build/ov3660_bringup.elf build/ov3660_bringup.map sdkconfig
```

Mở `tools/board_run.bat` thì cửa sổ đó tự dựng, nạp và ghi log mỗi khi có tệp `build/board-run/go.flag`.
Log chỉ ghi số, không có hình.

**Đo máy đọc mắt bạn đúng bao nhiêu, một lần bấm:** bấm đúp `tools/do_mat_kinh.bat`, ngồi trước camera và làm theo tiếng bíp khoảng 3
phút. Máy tự nạp bản đo, chấm từng mô hình mắt và cả hai cùng đọc, có và không phóng to, rồi tự nạp lại bản thường. Nên làm lại khi
đổi kính hoặc đổi người lái.

| Bản dành cho bàn thử (`idf.py menuconfig` → Camera bring-up diagnostics) | Dùng để |
|---|---|
| `BRINGUP_DETECT_EVAL` + lịch EYES, POSTURE, YAWN, POSES | Đo có nhãn: board phát bíp hướng dẫn, ghi số từng khung |
| `BRINGUP_DETECT_EVAL_CAPTURE` | Lấy ô mắt và miệng để huấn luyện (có gửi ảnh qua USB, chỉ khi người dùng đồng ý, D-024) |
| `BRINGUP_DETECT_INJECT` | Bơm ảnh công khai từ PC vào board để đo cả chuỗi nhận diện, không cần ai ngồi trước camera |
| `BRINGUP_FACE_ZOOM` | Cảm biến tự phóng to vùng mặt 1,6 lần (D-027); đã đo, giúp ít nên vẫn tắt (D-033) |
| `BRINGUP_SILENT_BENCH` | Không kêu loa, để thử ban đêm. Không bao giờ dùng trong xe |
| `BRINGUP_TRIP_LOG` (bật sẵn) | Ghi chuyến đi bằng số vào flash; tắt nếu không muốn ghi |

## Thư mục

```
main/              khởi động, giám sát camera, dịch vụ nhận diện, còi, nút
components/        logic thuần C (có bài kiểm tra trên PC), camera, nhận diện mặt và mắt, mô hình .espdl
tests/host/        bài kiểm tra trên PC, gồm cả chuỗi khung hình → còi với mã thật
tools/             trang xem trực tiếp, chạy board, kịch bản, kiểm tra và chạy lại log
spikes/            thử nghiệm và script huấn luyện mô hình
specs/             mỗi tính năng một thư mục (Spec Kit)
reports/           báo cáo đo trên board (log gốc chỉ giữ trên máy, không đưa lên git)
docs/DECISIONS.md  nhật ký quyết định
constitution.md    nguyên tắc của dự án
```
