# Complete script to setup and push to GitHub
# Usage: .\setup-and-push.ps1 YOUR_GITHUB_REPO_URL
# Example: .\setup-and-push.ps1 https://github.com/username/smart-irrigation.git

param(
    [Parameter(Mandatory=$false)]
    [string]$RepoUrl = ""
)

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Smart Irrigation System - GitHub Setup" -ForegroundColor Cyan
Write-Host "========================================`n" -ForegroundColor Cyan

# Step 1: Check Git installation
Write-Host "[1/5] Checking Git installation..." -ForegroundColor Yellow
try {
    $gitVersion = git --version 2>&1
    if ($LASTEXITCODE -eq 0) {
        Write-Host "  ✓ Git found: $gitVersion" -ForegroundColor Green
    } else {
        throw "Git not found"
    }
} catch {
    Write-Host "  ✗ Git is not installed or not in PATH!" -ForegroundColor Red
    Write-Host "`nPlease install Git first:" -ForegroundColor Yellow
    Write-Host "  1. Download from: https://git-scm.com/download/win" -ForegroundColor White
    Write-Host "  2. Install with default settings" -ForegroundColor White
    Write-Host "  3. Restart PowerShell/terminal" -ForegroundColor White
    Write-Host "  4. Run this script again`n" -ForegroundColor White
    exit 1
}

# Step 2: Initialize git repository (if not already)
Write-Host "`n[2/5] Checking git repository..." -ForegroundColor Yellow
if (-not (Test-Path .git)) {
    Write-Host "  → Initializing git repository..." -ForegroundColor Cyan
    git init | Out-Null
    Write-Host "  ✓ Repository initialized" -ForegroundColor Green
} else {
    Write-Host "  ✓ Git repository already exists" -ForegroundColor Green
}

# Step 3: Add all files
Write-Host "`n[3/5] Adding files to git..." -ForegroundColor Yellow
git add . 2>&1 | Out-Null
$status = git status --short 2>&1
if ($status) {
    Write-Host "  ✓ Files staged" -ForegroundColor Green
} else {
    Write-Host "  → No changes to commit" -ForegroundColor Cyan
}

# Step 4: Commit
Write-Host "`n[4/5] Creating commit..." -ForegroundColor Yellow
$hasCommit = $true
try {
    $lastCommit = git log -1 --oneline 2>&1
    if ($LASTEXITCODE -ne 0) {
        $hasCommit = $false
    }
} catch {
    $hasCommit = $false
}

if (-not $hasCommit -or $status) {
    git commit -m "Initial commit: Smart Irrigation System with LoRa and MQTT" 2>&1 | Out-Null
    Write-Host "  ✓ Commit created" -ForegroundColor Green
} else {
    Write-Host "  → Already committed (latest: $lastCommit)" -ForegroundColor Cyan
}

# Step 5: Setup remote and push
Write-Host "`n[5/5] Setting up GitHub remote..." -ForegroundColor Yellow

if ([string]::IsNullOrWhiteSpace($RepoUrl)) {
    Write-Host "`nNo repository URL provided." -ForegroundColor Yellow
    Write-Host "Please create a repository on GitHub first:" -ForegroundColor White
    Write-Host "  1. Go to: https://github.com/new" -ForegroundColor Cyan
    Write-Host "  2. Enter repository name" -ForegroundColor White
    Write-Host "  3. Click 'Create repository'" -ForegroundColor White
    Write-Host "  4. Copy the repository URL" -ForegroundColor White
    Write-Host "`nThen run this script again with the URL:" -ForegroundColor Yellow
    Write-Host "  .\setup-and-push.ps1 https://github.com/USERNAME/REPO_NAME.git`n" -ForegroundColor Cyan
    
    # Set branch to main anyway
    git branch -M main 2>&1 | Out-Null
    
    exit 0
}

# Check existing remote
$existingRemote = ""
try {
    $existingRemote = git remote get-url origin 2>&1
    if ($LASTEXITCODE -eq 0 -and $existingRemote) {
        Write-Host "  → Remote 'origin' exists: $existingRemote" -ForegroundColor Cyan
        $update = Read-Host "  Update to new URL? (y/n)"
        if ($update -eq 'y' -or $update -eq 'Y') {
            git remote set-url origin $RepoUrl 2>&1 | Out-Null
            Write-Host "  ✓ Remote updated" -ForegroundColor Green
        } else {
            Write-Host "  → Keeping existing remote" -ForegroundColor Cyan
            $RepoUrl = $existingRemote
        }
    }
} catch {
    # No remote exists, add it
    git remote add origin $RepoUrl 2>&1 | Out-Null
    Write-Host "  ✓ Remote added: $RepoUrl" -ForegroundColor Green
}

# Set branch to main
Write-Host "`nSetting branch to 'main'..." -ForegroundColor Yellow
git branch -M main 2>&1 | Out-Null
Write-Host "  ✓ Branch set to 'main'" -ForegroundColor Green

# Push to GitHub
Write-Host "`nPushing to GitHub..." -ForegroundColor Yellow
Write-Host "  (You may need to authenticate)" -ForegroundColor Cyan

try {
    git push -u origin main 2>&1 | ForEach-Object {
        if ($_ -match "error|fatal") {
            Write-Host "  ✗ $_" -ForegroundColor Red
        } else {
            Write-Host "  $_" -ForegroundColor Gray
        }
    }
    
    if ($LASTEXITCODE -eq 0) {
        Write-Host "`n========================================" -ForegroundColor Green
        Write-Host "  ✓ Successfully pushed to GitHub!" -ForegroundColor Green
        Write-Host "  Repository: $RepoUrl" -ForegroundColor Cyan
        Write-Host "========================================`n" -ForegroundColor Green
    } else {
        Write-Host "`nPush failed. Common issues:" -ForegroundColor Yellow
        Write-Host "  1. Authentication required:" -ForegroundColor White
        Write-Host "     - Use GitHub Desktop, or" -ForegroundColor Gray
        Write-Host "     - Use Personal Access Token, or" -ForegroundColor Gray
        Write-Host "     - Use GitHub CLI (gh auth login)" -ForegroundColor Gray
        Write-Host "  2. Repository doesn't exist or no access" -ForegroundColor White
        Write-Host "  3. Need to pull first (git pull origin main --allow-unrelated-histories)" -ForegroundColor White
    }
} catch {
    Write-Host "  ✗ Error: $_" -ForegroundColor Red
}

