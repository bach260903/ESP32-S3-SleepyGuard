# Tasks: Feature 008 – mắt đeo kính, phóng to khuôn mặt, sửa sau đánh giá (D-027, D-028, D-030)

- [x] T001 Lượt chụp có nhãn từ board (có kính, tối): 1.446 ô mắt, trong `build/` trên máy người dùng (D-024).
- [x] T002 Huấn luyện: `spikes/006-yawn/training/train_eye_board.py`: ảnh công khai có vẽ kính và đầu quay, rồi học tiếp với ô
  của board; thử trên lượt chưa thấy; so hai cách cắt ô; bỏ phần đầu mỗi bước vì người thử còn đang đọc màn hình.
- [x] T003 Phóng to khuôn mặt bằng cửa sổ cảm biến (`components/view_frame`, `camera_view.c`), test PC, đo trên board
  (`reports/008-glasses/02-zoom-window.md`). Mặc định tắt.
- [x] T004 Bơm ảnh công khai qua USB (`main/detect_inject.c`, `tools/make_inject_set.py`, `tools/check_inject_log.py`);
  2.048 ảnh với mô hình v2 (`reports/008-glasses/01-inject-public.md`).
- [x] T005 Đánh giá độc lập lần 1 (14 điểm) và lần 2 (5 điểm mới): sửa hết, mỗi điểm có test đỏ trên bản cũ, xanh trên bản
  mới; cố tình cài lỗi vào mã thì test đều bắt được (D-028).
- [x] T006 Mô hình mắt v4 và luật ngưỡng mới vào firmware (D-027); quay đầu tính là rời tư thế (D-030); test PC.
- [x] T007 Board: tự kiểm tra mô hình, 2.048 ảnh công khai với v4 (`reports/008-glasses/03-eye-model-v4.md`).
- [x] T011 Bài đo một lượt cho tất cả: cả v2 và v4 đọc cùng ảnh, mỗi bước nửa thời gian ảnh toàn khung, nửa thời gian phóng to;
  `tools/compare_eye_models.py` chấm từng cách. Chỉ ghi số, không có hình.
- [x] T008 Người dùng, đeo kính, **ban ngày**: một lượt, 2026-12-23 11:36 (`reports/008-glasses/04-day-run.md`). v4 kém v2 khi quay đầu;
  phóng to giúp ít (SC-004 không đủ để bật).
- [x] T012 D-033: v2 và v4 cùng đọc, lấy trung bình; ngưỡng lại là trung điểm; đầu quay mạnh không còn bị coi là hành khách. Test PC, board.
- [ ] T009 Người dùng: ban ngày và không đeo kính.
- [x] T010 Người dùng đồng ý, đã xoá hẳn ngày 2026-12-23: 2.988 ô mắt và miệng của ba lượt chụp (log và `.npz`). Chỉ giữ phần số (D-024).
