# Hướng dẫn Push Code lên GitHub (Cách 2: Command Line)

## Bước 1: Cài đặt Git

### Nếu chưa có Git:

1. **Tải Git for Windows:**
   - Truy cập: https://git-scm.com/download/win
   - Tải file `.exe` và cài đặt
   - Chọn **"Use Git from the Windows Command Prompt"** trong quá trình cài đặt

2. **Hoặc dùng winget (Windows 10/11):**
   ```powershell
   winget install --id Git.Git -e --source winget
   ```

3. **Khởi động lại PowerShell/Terminal** sau khi cài đặt

4. **Kiểm tra Git đã cài đặt:**
   ```powershell
   git --version
   ```
   Nếu hiển thị version (ví dụ: `git version 2.40.0`) thì đã cài thành công!

## Bước 2: Tạo Repository trên GitHub

1. Đăng nhập GitHub: https://github.com
2. Click nút **"+"** góc trên phải → **"New repository"**
3. Điền thông tin:
   - **Repository name:** `smart-irrigation-system` (hoặc tên bạn muốn)
   - **Description:** `Distributed Smart Irrigation System using LoRa and MQTT`
   - Chọn **Public** hoặc **Private**
   - **KHÔNG** tích chọn "Add a README file"
   - **KHÔNG** chọn .gitignore (đã có sẵn)
   - **KHÔNG** chọn license (đã có sẵn)
4. Click **"Create repository"**
5. **Copy URL repository** (ví dụ: `https://github.com/username/smart-irrigation-system.git`)

## Bước 3: Push Code lên GitHub

Mở **PowerShell** trong thư mục dự án (`d:\tbvhttd`) và chạy:

```powershell
# Thay YOUR_REPO_URL bằng URL repository bạn vừa tạo
.\setup-and-push.ps1 https://github.com/USERNAME/REPO_NAME.git
```

**Ví dụ:**
```powershell
.\setup-and-push.ps1 https://github.com/liengiabao/smart-irrigation-system.git
```

### Hoặc làm thủ công từng bước:

```powershell
# 1. Khởi tạo git repository
git init

# 2. Thêm tất cả file
git add .

# 3. Tạo commit
git commit -m "Initial commit: Smart Irrigation System with LoRa and MQTT"

# 4. Đổi tên branch thành main
git branch -M main

# 5. Thêm remote GitHub (thay URL bằng repository của bạn)
git remote add origin https://github.com/USERNAME/REPO_NAME.git

# 6. Push lên GitHub
git push -u origin main
```

## Bước 4: Xác thực với GitHub

Nếu được yêu cầu xác thực, bạn có thể:

### Cách 1: Dùng Personal Access Token (Khuyến nghị)
1. GitHub → Settings → Developer settings → Personal access tokens → Tokens (classic)
2. Generate new token (classic)
3. Chọn quyền: `repo` (tất cả)
4. Copy token
5. Khi push, dùng token làm password (username là GitHub username của bạn)

### Cách 2: Dùng GitHub CLI
```powershell
# Cài GitHub CLI
winget install --id GitHub.cli

# Đăng nhập
gh auth login

# Sau đó push lại
git push -u origin main
```

### Cách 3: Dùng GitHub Desktop (đơn giản nhất)
1. Cài GitHub Desktop: https://desktop.github.com/
2. Đăng nhập GitHub Desktop
3. File → Options → Git → Use GitHub Desktop for authentication
4. Push lại từ PowerShell

## Xử lý lỗi thường gặp

### Lỗi: "fatal: remote origin already exists"
```powershell
# Xóa remote cũ
git remote remove origin

# Thêm lại
git remote add origin https://github.com/USERNAME/REPO_NAME.git
```

### Lỗi: "failed to push some refs"
```powershell
# Pull trước (nếu repo có README)
git pull origin main --allow-unrelated-histories

# Sau đó push lại
git push -u origin main
```

### Lỗi: Authentication failed
- Dùng Personal Access Token thay vì password
- Hoặc dùng GitHub Desktop để xác thực

## Kiểm tra kết quả

Sau khi push thành công, truy cập:
```
https://github.com/USERNAME/REPO_NAME
```

Bạn sẽ thấy tất cả các file đã được upload!

