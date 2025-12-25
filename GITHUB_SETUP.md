# Hướng dẫn Push Code lên GitHub

## Bước 1: Cài đặt Git

Nếu chưa có Git, cài đặt từ một trong các nguồn sau:

- **Git for Windows**: https://git-scm.com/download/win
- **GitHub Desktop** (dễ dùng hơn): https://desktop.github.com/

## Bước 2: Tạo Repository trên GitHub

1. Đăng nhập vào GitHub: https://github.com
2. Click nút **"New"** hoặc vào: https://github.com/new
3. Đặt tên repository (ví dụ: `smart-irrigation-system`)
4. Chọn **Public** hoặc **Private**
5. **KHÔNG** tích chọn "Initialize with README" (vì đã có code sẵn)
6. Click **"Create repository"**

## Bước 3: Push Code lên GitHub

### Cách 1: Sử dụng Script PowerShell (Khuyến nghị)

Mở PowerShell trong thư mục dự án và chạy:

```powershell
# Nếu chưa init git repository
.\setup-github.ps1

# Sau đó push với URL repository của bạn
.\push-to-github.ps1 https://github.com/USERNAME/REPO_NAME.git
```

### Cách 2: Chạy lệnh thủ công

Mở PowerShell hoặc Git Bash trong thư mục dự án:

```bash
# Khởi tạo git repository (nếu chưa có)
git init

# Thêm tất cả các file
git add .

# Commit
git commit -m "Initial commit: Smart Irrigation System with LoRa and MQTT"

# Đổi tên branch thành main
git branch -M main

# Thêm remote GitHub (thay YOUR_REPO_URL bằng URL repository của bạn)
git remote add origin https://github.com/USERNAME/REPO_NAME.git

# Push lên GitHub
git push -u origin main
```

### Cách 3: Sử dụng GitHub Desktop (Dễ nhất)

1. Cài đặt GitHub Desktop
2. Mở GitHub Desktop
3. File → Add Local Repository → Chọn thư mục dự án
4. Publish repository → Chọn tên và mô tả → Publish

## Lưu ý

- File `.gitignore` đã có sẵn để loại trừ các file không cần thiết
- Nếu cần authenticate, GitHub Desktop sẽ tự động xử lý
- Hoặc sử dụng Personal Access Token nếu dùng command line

