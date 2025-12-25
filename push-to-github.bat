@echo off
echo ========================================
echo  Push to GitHub - Smart Irrigation System
echo ========================================
echo.

REM Check if Git is installed
git --version >nul 2>&1
if errorlevel 1 (
    echo ERROR: Git is not installed!
    echo.
    echo Please install Git first:
    echo 1. Download from: https://git-scm.com/download/win
    echo 2. Install with default settings
    echo 3. Restart this command prompt
    echo 4. Run this script again
    pause
    exit /b 1
)

echo [1/7] Initializing git repository...
git init
if errorlevel 1 goto :error

echo.
echo [2/7] Adding all files...
git add .
if errorlevel 1 goto :error

echo.
echo [3/7] Creating initial commit...
git commit -m "first commit"
if errorlevel 1 goto :error

echo.
echo [4/7] Setting branch to main...
git branch -M main
if errorlevel 1 goto :error

echo.
echo [5/7] Adding remote origin...
git remote add origin https://github.com/Elsa9999/Do-an-cuoi-ky-TBvHTTD.git
if errorlevel 1 (
    echo Remote already exists, updating...
    git remote set-url origin https://github.com/Elsa9999/Do-an-cuoi-ky-TBvHTTD.git
)

echo.
echo [6/7] Pushing to GitHub...
echo (You may need to authenticate)
git push -u origin main
if errorlevel 1 goto :push_error

echo.
echo ========================================
echo  Successfully pushed to GitHub!
echo  Repository: https://github.com/Elsa9999/Do-an-cuoi-ky-TBvHTTD
echo ========================================
pause
exit /b 0

:push_error
echo.
echo Push failed. Common issues:
echo 1. Authentication required - use Personal Access Token
echo 2. Repository doesn't exist or no access
echo 3. Need to pull first (if repo has README)
echo.
pause
exit /b 1

:error
echo.
echo Error occurred. Please check the messages above.
pause
exit /b 1

