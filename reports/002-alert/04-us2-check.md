# 04 – T009–T012: US2 lỗi camera (board)

Ngày: 2026-12-14.

## Test PC
- Đỏ: `04-us2-red.txt` (logic US1 có, nhánh lỗi chưa có: nhóm us2_fault rớt 13 assertion). Xanh:
  `05-us3-red.txt` (us2_fault PASS) và `05-us3-green.txt`.

## Board, lỗi giả lập (`05-us2-us3.log`, kịch bản `tools/scenarios/us2_us3.txt`)
- `CAMERA RECOVERED` khi không có lỗi: bị từ chối (`no_camera_fault`).
- `CAMERA FAULT`: chuyển LỖI CAMERA, mẫu lỗi (3 xung 100 ms, còi và LED) bắt đầu 0 ms sau khi chốt lỗi;
  `ALERT_FAULT code=MOCK_FAULT last_cause=bench_command` cách nhau 5009, 5000, 5000 ms (yêu cầu 5000 ± 200).
- `ALERT ACK` khi lỗi: `muted=1`, còi im, LED vẫn nháy 3 lần và log `ALERT_FAULT` vẫn lặp.
- `EYE OPEN`, `EYE CLOSED` khi lỗi: được nhận nhưng không đổi trạng thái, không tạo báo động ngủ gật.
- `CAMERA RECOVERED` khi đã có khung hợp lệ: về TỈNH. Đợt nhắm sau đó đếm từ mốc mới (756 ms, 1516 ms),
  không dùng mốc nhắm cũ.

## Board, lỗi camera thật (`04-us2-real-fault.log`, sdkconfig `04-us2-real-fault-sdkconfig.txt`)
- Build có `CONFIG_BRINGUP_FAULT_SCENARIO_NO_FRAMES`, worker 1, 10 s sau khung đầu. Camera ngừng gửi khung
  ở 10,8 s; bộ giám sát chốt `frame_timeout` ở 15,787 s. Ở đúng mốc đó:
  `ALERT_STATE from=AWAKE to=CAMERA_FAULT ... source=CAMERA` và
  `ALERT_FAULT code=CAMERA_RECOVERING last_cause=frame_timeout`. Mẫu lỗi bắt đầu sau 0 ms.
- Worker 2 khởi động lại; khung hợp lệ đầu tiên ở 17,240 s → `CAMERA_FAULT → AWAKE reason=camera_recovered`.
  Không reboot (một lần khởi động duy nhất).
- Lần lỗi thật này chỉ kéo dài 1,45 s nên chưa tới chu kỳ lặp 5 s. Chu kỳ 5 s và ACK khi lỗi đã kiểm ở
  phần lỗi giả lập phía trên, và trên PC (test us2_fault: lặp tới 61,7 s).
- Đã nạp lại bản thường (fault injection tắt) cho các bài sau.
- Quan sát: người dùng xác nhận 2026-12-14 20:22: LED và loa đúng như bảng kịch bản.
