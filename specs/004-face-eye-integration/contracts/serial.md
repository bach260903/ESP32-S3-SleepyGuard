# Serial contract: feature 004

Console 115200, USB Serial/JTAG. Text lines only; no image bytes in any mode (D-009).

## Bản thường

Các dòng của feature 001 và 002 giữ nguyên nghĩa. Thêm:

- `DETECT_READY face_model=<ok|fail> eye_model=<ok|fail> selftest=<PASS|FAIL> load_ms=<ms>` một lần khi khởi động.
- `DETECT_REPORT frames=<n> analyzed=<n> face_pct=<%> eye_ok_pct=<%> broken=<n> fps=<f> ms_mean=<f> ms_max=<f> at_ms=<ms>`
  mỗi 5 s (cùng cửa sổ với `FRAME_REPORT`).
- `EYE_DECISION obs=<OPEN|CLOSED|NO_FACE|CAMERA_FAULT|CAMERA_RECOVERED> p=<0..1> face=<0|1> at_ms=<ms> [code=<code>]`
  khi `eye_decision` gửi một quan sát cho bộ cảnh báo.
- `ALERT_STATE ... source=CAMERA` như feature 002, với quan sát mắt từ camera.

## Chế độ thử có nhãn (`CONFIG_BRINGUP_DETECT_EVAL`)

- `EVAL_CUE label=<O|C|B> t=<ms> beeps=<n> text="<hướng dẫn>"` khi đổi nhãn (loa: 1 bíp mở, 2 bíp nhắm, 3 bíp
  thông báo).
- `EVAL_FRAME t=<ms> lab=<O|C|B> face=<0|1> eye_ok=<0|1> p=<0..1> pl=<0..1> pr=<0..1> broken=<0|1> ms=<f> d=<px>`
  mỗi khung.
- `EVAL_DONE` khi hết lịch.

Lệnh giả lập của feature 002 vẫn hoạt động ở bản thường khi bật `CONFIG_BRINGUP_ALERT_MOCK_INPUT`. Lệnh giả lập
mắt không thắng được quan sát camera mới hơn và không xóa lỗi camera thật.
