# 02 – T003/T004: nền tảng (cấu hình, component, build, test cũ)

Ngày: 2026-12-14.

- **T003:** ngưỡng nằm ở một chỗ, `main/bringup_config.h`: `ALERT_SUSPECT_MS 750`, `ALERT_ALARM_MS 1500`,
  `ALERT_FAULT_REPEAT_MS 5000`, `ALERT_TICK_MS 20` (≤ 50), cùng âm 2 kHz, độ ưu tiên task và độ sâu hàng
  đợi. Kiểu dữ liệu và API thuần ở `components/alert_logic/include/alert_logic.h` theo `data-model.md`
  (`alert_observation_t`: kind, at_ms, source; `alert_state_t`: phase, closed_since_ms, muted_episode,
  entered_ms, fault_code, last_cause). Chân ở `main/board_pins.h`.
- **T004:** nối `components/alert_logic/CMakeLists.txt`, `components/board_io/CMakeLists.txt`
  (`alert_output.c`, LEDC và GPIO), `main/CMakeLists.txt` (`alert_service.c`), `tests/host/CMakeLists.txt`
  và `tests/host/run_tests.ps1` (thêm `test_alert_logic`).
- Build ESP-IDF 5.5.2: thành công, 0 cảnh báo (`02-foundation-build-build.txt`).
- Test PC, cùng lệnh với `run_tests.ps1` (gcc trên Linux, cờ `-std=c11 -Wall -Wextra -Werror`):

```
# T004/T018 host tests (same commands as tests/host/run_tests.ps1), gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, 2026-12-14
HOST_SMOKE PASS
test_smoke PASS
HOST_LOGIC_COMPILE PASS
STARTUP_FAULTS PASS
test_startup_faults PASS
RECOVERY_LOGIC PASS
test_recovery_logic PASS
DEADLINE_DECISION PASS
test_deadline_decision PASS
GROUP_PASS us1_thresholds
GROUP_PASS us1_episode_open
GROUP_PASS us1_ack
GROUP_PASS us1_time
GROUP_PASS us1_patterns
GROUP_PASS us2_fault
GROUP_PASS us3_no_face
ALERT_LOGIC_TESTS PASS failures=0
exit=0
```

Test cũ của tính năng 001 vẫn xanh. Lưu ý: `run_tests.ps1` trên Windows dùng MSYS2 gcc; lần chạy này dùng gcc
13.3 trên Linux với cùng nguồn và cùng cờ.
