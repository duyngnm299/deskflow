# Cửa sổ xem màn hình trong Deskflow cho macOS và Windows

**Đề xuất:** thêm lệnh **Xem màn hình** trong Deskflow. Lệnh mở một cửa sổ Qt chỉ xem, thuộc chính ứng dụng. Trình duyệt trong phương án Deskreen trước đây là cách thử luồng hình trước khi sửa fork. Với trải nghiệm tích hợp, hai máy chạy bản fork và trao đổi ảnh trực tiếp trên LAN.

## Trải nghiệm

1. Ở máy được điều khiển, người dùng bật chia sẻ màn hình chính cho máy xem đã xác thực. Nếu hệ điều hành yêu cầu quyền ghi màn hình, xin quyền tại máy phát và hiển thị cách cấp lại khi bị từ chối.
2. Ở máy điều khiển, chọn máy đang kết nối trong menu **Xem → Xem màn hình**. Nếu chỉ có một máy thì mở thẳng. Cửa sổ mang tên máy nguồn và nhãn **Chỉ xem**, có thể di chuyển, co giãn và đặt cạnh ứng dụng khác. Mở lại cùng máy đưa cửa sổ hiện có lên trước.
3. Khi chuyển chuột sang máy nguồn bằng Deskflow, preview tiếp tục hiện hình và con trỏ ngay cả khi cửa sổ mất focus. Click trong ảnh khi input đang ở máy xem không gửi click sang máy nguồn. Khi đóng cửa sổ, dừng thu và truyền hình, phiên chuột/phím vẫn tiếp tục.
4. Khi máy nguồn khóa, ngắt kết nối hoặc thu hồi quyền, xóa ảnh cũ và hiện trạng thái bằng chữ. Máy nguồn hiển thị tên máy đang xem và có thao tác dừng chia sẻ.

| Máy điều khiển → máy được điều khiển | Cửa sổ xem | Nơi chụp màn hình |
|---|---|---|
| Mac → Windows | Deskflow trên Mac | Deskflow trên Windows |
| Mac → Mac | Deskflow trên Mac A | Deskflow trên Mac B |
| Windows → Mac | Deskflow trên Windows | Deskflow trên Mac |
| Windows → Windows | Deskflow trên Windows A | Deskflow trên Windows B |

## Kế hoạch triển khai

- **Bước 1 · Chứng minh đường hình trên Mac → Windows.** Thử chụp màn hình chính bằng Qt Gui, thu vừa khung 1280 × 720, giữ tỉ lệ và mã hóa JPEG ở 10 khung/giây. Đây là cấu hình thử cho desktop. GUI vẽ ảnh bằng Qt Widgets. Phép thử đầu tiên là đọc chữ và quan sát con trỏ khi di chuột trên nền tĩnh. Qt ghi rõ `QScreen::grabWindow` thường bỏ con trỏ và ảnh HiDPI có thể chứa nhiều pixel hơn kích thước logic. Nếu thiếu con trỏ, lấy tọa độ/hiển thị ở nguồn và ghép đúng một lần, kể cả trên màn hình Retina hoặc ở DPI 150%. [QScreen](https://doc.qt.io/qt-6/qscreen.html#grabWindow) · [QImageWriter](https://doc.qt.io/qt-6/qimagewriter.html) · [Windows GetCursorInfo](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getcursorinfo)
- **Bước 2 · Gắn với phiên Deskflow.** Tận dụng tín hiệu danh sách máy đã kết nối trong GUI. Core hiện chỉ chuyển tên máy qua IPC. Để mở một lần bấm, bổ sung thông tin về khả năng preview và thiết lập kênh ảnh cho đúng peer. Xác minh phiên, chứng thư của hai đầu và quyền xem do máy nguồn cấp trước khi chụp. Dùng kênh ảnh TLS riêng để JPEG không xếp hàng trên socket input. Đặt giới hạn kích thước ảnh, mã hóa/giải mã ngoài luồng UI, chỉ giữ ảnh mới nhất đang chờ và dừng khi phiên đóng. Client Deskflow cũ vẫn dùng input bình thường; chỉ thương lượng preview khi cả hai đầu đã xác nhận hỗ trợ. [IPC của server](../../src/lib/server/Server.cpp) · [MainWindow](../../src/lib/gui/MainWindow.cpp) · [SecureSocket](../../src/lib/net/SecureSocket.cpp) · [Giao thức hiện có](protocol_reference.md)
- **Bước 3 · Kiểm tra nguồn macOS và viewer Windows.** Tái sử dụng UI, định dạng ảnh, quyền xem và đường truyền cho cả bốn chiều. Xác minh quyền capture của đúng tiến trình ở macOS. Nếu cách chụp bằng Qt không đạt yêu cầu về quyền, con trỏ hoặc CPU trên một nền tảng, đổi riêng phần chụp ở nguồn đó sang ScreenCaptureKit trên macOS hoặc Windows Graphics Capture trên Windows. macOS chỉ làm máy xem thì riêng tính năng preview không cần quyền ghi màn hình. [Apple ScreenCaptureKit](https://developer.apple.com/documentation/screencapturekit) · [Windows Graphics Capture](https://learn.microsoft.com/en-us/windows/uwp/audio-video-camera/screen-capture) · [Yêu cầu Qt của fork](../../CMakeLists.txt)

## Tiêu chí nghiệm thu

Chạy cùng bài thử cho từng dòng trong bảng, với phiên desktop đã đăng nhập và màn hình vật lý đang hoạt động. Đo trên mạng thường dùng, cùng độ phân giải và workload khi bật/tắt preview. Các ngưỡng dưới đây là mục tiêu thiết kế, chưa phải kết quả benchmark.

| Đo gì | Cách đo và mốc quyết định |
|---|---|
| Độ trễ hình | Cho máy phát đổi số/màu, dùng điện thoại quay cả màn hình nguồn và cửa sổ preview cùng lúc. Lấy ít nhất 30 lần thay đổi. Mục tiêu p95 ≤ 150 ms cho desktop. Cách này tránh sai số do đồng hồ hai máy lệch nhau. |
| Ảnh hưởng tới Deskflow | Quay thao tác nhấn phím trên máy điều khiển và chữ hiện trên màn hình vật lý của máy nguồn, so p95 bật/tắt preview. Mục tiêu tăng ≤ 20 ms, không có input lặp hoặc mất. Nên quay 120/240 fps để phân giải được chênh lệch này. |
| CPU, GPU và mạng | Ghi Task Manager ở Windows, Activity Monitor ở Mac và lưu lượng nhận trong ba cảnh 60 giây: đứng yên, gõ, cuộn. So sánh mức sử dụng của Deskflow ở từng máy khi bật và tắt preview. Khi đứng yên, lưu lượng ảnh phải giảm rõ so với khi cuộn. Khi đóng, traffic hình và tải do phiên preview phải trở về mức nền. |
| Dùng hằng ngày | Chữ terminal đọc được ở kích thước cửa sổ thường dùng. Con trỏ theo đúng cả khi mất focus. Đóng/mở nhiều lần, khóa/mở khóa máy nguồn, sleep/wake, rút mạng, đổi DPI và kiểm tra tiếp tục dùng Deskflow khi chỉ đường hình gặp lỗi. |

Nếu ảnh chữ quá nhỏ, thử kích thước hiển thị hoặc độ phân giải lớn hơn. Nếu cuộn liên tục làm CPU hoặc lưu lượng vượt khả năng của cặp máy, đo phương án video nén liên khung có tăng tốc phần cứng trước khi chọn codec. Đổi cách nén vẫn giữ nguyên cửa sổ Deskflow và thao tác của người dùng.

## Các phương án đã đối chiếu

| Phương án | Phù hợp khi | Đánh đổi cho trường hợp này |
|---|---|---|
| **RFB chỉ xem** | Desktop, terminal, ứng dụng văn phòng. Sau ảnh đầu, viewer có thể yêu cầu cập nhật tăng dần, server có thể chỉ gửi vùng thay đổi. LibVNCClient đã xử lý giải mã. | Cần dịch vụ VNC trên máy nguồn. Cuộn toàn trang hoặc phát video có thể làm gần cả khung hình thay đổi. [RFC 6143 §7.5.3](https://www.rfc-editor.org/rfc/rfc6143#section-7.5.3) · [LibVNCClient](https://github.com/LibVNC/libvncserver/tree/LibVNCServer-0.9.15) |
| Qt chụp rồi nén JPEG định kỳ | Muốn tự phân phối cả hai đầu trong Deskflow và chỉ xem vài ảnh mỗi giây. | Phải tự viết vòng chụp, nén, truyền, xác thực, xử lý tải và con trỏ. Qt ghi nhận `grabWindow` thường bỏ con trỏ. Qt Multimedia thêm backend FFmpeg và API giới hạn FPS của `QScreenCapture` chỉ có từ 6.12. [QScreen](https://doc.qt.io/qt-6/qscreen.html#grabWindow) · [QScreenCapture](https://doc.qt.io/qt-6/qscreencapture.html) |
| Sunshine + Moonlight | Màn hình chuyển động liên tục, phát video hoặc cần tốc độ khung hình cao. Sunshine hỗ trợ encode phần cứng với GPU phù hợp, Moonlight hỗ trợ decode phần cứng trên Mac. | Cần ghép cặp và cấu hình input/mouse capture để dùng song song với Deskflow. Đây là phương án đáng đo nếu RFB không đạt yêu cầu khi cuộn hoặc xem chuyển động. [Sunshine](https://github.com/LizardByte/Sunshine) · [Moonlight](https://github.com/moonlight-stream/moonlight-qt) |
| Deskreen CE + trình duyệt | Muốn thử mirror ngay, có thể xác nhận trên Windows và chọn màn hình mỗi khi thiết lập phiên. Viewer chỉ cần trình duyệt. | Quy trình Allow → chọn nguồn → xác nhận bất tiện nếu màn hình Windows ở ngoài tầm mắt. [Deskreen CE](https://github.com/pavlobu/deskreen/tree/v3.2.16) · [Hướng dẫn kết nối](https://deskreen.com/howto/) |

## Trạng thái triển khai (bản đầu)

- Code: [ScreenPreview.h](../../src/lib/gui/ScreenPreview.h) · [ScreenPreview.cpp](../../src/lib/gui/ScreenPreview.cpp), nối vào [MainWindow](../../src/lib/gui/MainWindow.cpp). Test: [ScreenPreviewTests](../../src/unittests/gui/ScreenPreviewTests.cpp).
- Máy được điều khiển (client): **View → Share Screen with Server** (cũng có trong tray), lưu ở `client/shareScreen`, mặc định tắt. Khi có người xem, tray báo một thông báo.
- Máy điều khiển (server): **View → View Screen → tên máy**. Mỗi máy một cửa sổ, đóng là dừng truyền.
- Kênh hình: client chủ động kết nối tới server ở **port core + 1** (mặc định 24801), TLS khi TLS bật. Client chỉ gửi hình khi fingerprint server có trong `trusted-servers`. Server chỉ nhận nguồn có tên trùng một client đang kết nối Deskflow.
- Hình: màn hình chính, thu vừa 1280×720, JPEG q75, 10 fps, bỏ khung trùng và bỏ khung khi khung trước chưa gửi xong. Con trỏ được vẽ ở nguồn.
- Giới hạn đã biết: chưa kiểm chứng chứng thư của client ở kênh hình (Schannel không hỗ trợ QueryPeer); chụp/nén/giải nén chạy trên luồng UI; chỉ màn hình chính.
