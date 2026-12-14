# Giả lập UART trên máy tính

[Giao thức](../../docs/contracts/uart.md) · [Firmware](../../firmware/README.md)

`smartbin_uart.py` chứa bộ mã hóa khung UART bằng Python và hai bộ giả lập. Phần mã hóa chỉ dùng thư viện chuẩn. Hai bộ giả lập cần `pyserial` và một bộ chuyển USB-UART 3,3 V nối chéo TX/RX, chung GND.

~~~powershell
py -3.12 -m pip install pyserial
# Máy tính đóng vai bo camera: DevKit chạy trọn một lượt khi chưa có ESP32-S3
py -3.12 tools/uart/smartbin_uart.py camera COM5 --label cycle --drop-every 4
# Máy tính đóng vai DevKit: thử riêng bo camera, có timeout 2 giây và một lần thử lại
py -3.12 tools/uart/smartbin_uart.py devkit COM5
~~~

Với vai `camera`, thêm `--api http://127.0.0.1:8000/predict --image item.jpg` để hỏi FastAPI thật thay vì trả nhãn giả.

Test của bộ mã hóa và hai bộ giả lập, không cần cổng serial:

~~~powershell
Set-Location tools/uart
py -3.12 -m unittest -v
~~~

Các khung mẫu trong test này trùng từng byte với test C++ của firmware (`firmware/test/native/test_frame.cpp`) và ví dụ trong tài liệu giao thức.
