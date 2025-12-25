# 🌱 WSN Gateway Control

Hệ thống giám sát độ ẩm đất thông minh qua MQTT với giao diện web real-time.

## 🚀 Live Demo

**[Deploy lên Netlify](https://app.netlify.com/drop)**

1. Kéo thả file `index.html` và `style.css` vào Netlify
2. Đợi deploy xong
3. Truy cập URL được tạo

## 📱 Tính năng

- ✅ **Kết nối MQTT real-time** với HiveMQ Cloud
- ✅ **Hiển thị dữ liệu** từ 2 node cảm biến độ ẩm đất
- ✅ **Biểu đồ theo dõi** xu hướng độ ẩm theo thời gian
- ✅ **Giao diện đẹp** với Material Design
- ✅ **Responsive** - hoạt động trên mọi thiết bị
- ✅ **Auto-connect** - tự động kết nối khi load trang
- ✅ **Log chi tiết** - theo dõi tất cả hoạt động

## 🔧 Cấu hình MQTT

```
Host: d3885640cb7a4dc789b9e0215fcfaa4b.s1.eu.hivemq.cloud
Port: 8884
Path: /mqtt
Protocol: WSS (WebSocket Secure)
Username: liengiabao
Password: @Lgb010304
```

## 📊 Topics

- `wsn/tbht/n1/state` - Dữ liệu node 1
- `wsn/tbht/n2/state` - Dữ liệu node 2

## 🎨 Giao diện

- **Modern UI** với gradient background
- **Real-time status** indicators
- **Color-coded** sensor values
- **Smooth animations** và transitions
- **Mobile-friendly** responsive design

## 📁 Files

- `index.html` - Web app chính
- `style.css` - CSS styles
- `netlify.toml` - Cấu hình Netlify
- `README.md` - Hướng dẫn này

## 🔗 Deploy

### Netlify (Khuyến nghị)
1. Vào [netlify.com/drop](https://netlify.com/drop)
2. Kéo thả `index.html` và `style.css`
3. Xong!

### GitHub Pages
1. Push code lên GitHub repo
2. Enable GitHub Pages
3. Chọn source: `main` branch

## 🐛 Troubleshooting

### Không kết nối được MQTT
- Kiểm tra internet connection
- Thử refresh trang
- Kiểm tra console log

### Không có dữ liệu
- Kiểm tra ESP32 có gửi đúng topic không
- Kiểm tra MQTT broker status

## 📱 Mobile Support

- Responsive design
- Touch-friendly interface
- Optimized for mobile browsers

---

**Made with ❤️ for WSN Gateway Control**