# Data model: nhận diện mặt và mắt

Mọi thời gian là mili giây đơn điệu. Không trường nào chứa byte ảnh.

## FrameAnalysis (camera worker → supervisor, mỗi khung)

| Field | Type / constraint | Meaning |
| --- | --- | --- |
| `analyzed` | boolean | Bộ phân tích đã chạy trên khung này |
| `broken` | boolean | Khung vỡ (nhảy độ sáng theo hàng hoặc sai khác lớn với khung trước) |
| `face` | boolean | Có mặt với đủ điểm mắt |
| `eye_ok` | boolean | Đọc được cả hai mắt (đủ lớn, không lóa quá mức) |
| `p_closed` | 0..1 | p(nhắm) trung bình hai mắt; chỉ có nghĩa khi `eye_ok` |
| `eye_dist_px` | số dương | Khoảng cách hai mắt (để kiểm tra khoảng cách ngồi) |
| `ms` | số dương | Thời gian phân tích khung |

## EyeDecisionConfig (một nơi: `bringup_config.h`)

| Field | Default | Meaning |
| --- | --- | --- |
| `closed_thr` | 0,80 | p(nhắm) từ đây trở lên là NHẮM |
| `hyst` | 0,10 | Mở lại khi p < closed_thr − hyst |
| `face_lost_ms` | 2000 | Mất mặt liên tục bằng chừng này thì KHÔNG THẤY MẶT |
| `broken_run_fault` | 5 | Số khung vỡ liên tiếp để báo LỖI CAMERA `FRAME_GARBLED` |
| `broken_clear_ms` | 1000 | Hết khung vỡ bằng chừng này thì báo phục hồi |

## EyeDecisionState

| Field | Meaning |
| --- | --- |
| `eye` | UNKNOWN, OPEN hoặc CLOSED (trạng thái đã gửi gần nhất) |
| `face_seen_ms` | Lần cuối thấy mặt |
| `no_face_sent` | Đã gửi KHÔNG THẤY MẶT cho đợt mất mặt này |
| `broken_run`, `garbled_fault`, `clean_since_ms` | Theo dõi khung vỡ |

Đầu ra mỗi khung: không có gì, hoặc một quan sát `alert_obs_kind_t` của feature 002 (OPEN, CLOSED, NO_FACE,
CAMERA_FAULT kèm `FRAME_GARBLED`, CAMERA_RECOVERED). Chỉ gửi khi trạng thái đổi.

## AlertConfig / AlertState (feature 002, mở rộng cho D-018)

| Field | Default | Meaning |
| --- | --- | --- |
| `AlertConfig.face_lost_alarm_ms` | 5000 | Mất mặt sau đợt nhắm đang báo bằng chừng này thì phát mẫu riêng (0 = tắt) |
| `AlertState.lost_during_alert` | — | KHÔNG THẤY MẶT bắt đầu khi đang NGHI NGỜ hoặc BÁO ĐỘNG |

Mẫu "mất mặt sau khi nhắm": loa và LED bật 500 ms, tắt 500 ms, tối đa `alarm_max_ms` (1 phút). Quan sát MỞ,
NHẮM, lỗi camera hay phục hồi đều kết thúc mẫu này.
