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
- [x] T011 Bài đo một lượt cho tất cả: bản đo chạy cả v2 và v4 trên cùng ảnh (`BRINGUP_EYE_COMPARE`), mỗi bước nửa thời gian
  ảnh toàn khung, nửa thời gian phóng to; `tools/compare_eye_models.py` chấm cả bốn cách. Chỉ ghi số, không có hình.
- [ ] T008 Người dùng, đeo kính: `poses_eval.txt` **một lượt**, khoảng 3 phút, để biết v4 có hơn v2 không và quyết định bật phóng
  to (SC-004).
- [ ] T009 Người dùng: ban ngày và không đeo kính.
- [ ] T010 Xoá log có ô mắt và tệp `.npz` khi người dùng đồng ý không huấn luyện thêm (D-024).
