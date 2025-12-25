# Script to push to existing GitHub repository
# Usage: .\push-to-github.ps1 https://github.com/username/repo-name.git

param(
    [Parameter(Mandatory=$true)]
    [string]$RepoUrl
)

Write-Host "Checking Git installation..." -ForegroundColor Yellow

try {
    $gitVersion = git --version
    Write-Host "Git found: $gitVersion" -ForegroundColor Green
} catch {
    Write-Host "ERROR: Git is not installed!" -ForegroundColor Red
    Write-Host "Please install Git from: https://git-scm.com/download/win" -ForegroundColor Yellow
    exit 1
}

Write-Host "`nChecking git repository status..." -ForegroundColor Yellow

if (-not (Test-Path .git)) {
    Write-Host "Initializing git repository..." -ForegroundColor Yellow
    git init
    git add .
    git commit -m "Initial commit: Smart Irrigation System with LoRa and MQTT"
}

Write-Host "`nSetting branch to main..." -ForegroundColor Yellow
git branch -M main

Write-Host "`nAdding remote origin..." -ForegroundColor Yellow
$existingRemote = git remote get-url origin 2>$null
if ($existingRemote) {
    Write-Host "Remote 'origin' already exists: $existingRemote" -ForegroundColor Yellow
    $response = Read-Host "Do you want to update it? (y/n)"
    if ($response -eq 'y' -or $response -eq 'Y') {
        git remote set-url origin $RepoUrl
        Write-Host "Remote updated to: $RepoUrl" -ForegroundColor Green
    }
} else {
    git remote add origin $RepoUrl
    Write-Host "Remote added: $RepoUrl" -ForegroundColor Green
}

Write-Host "`nPushing to GitHub..." -ForegroundColor Yellow
git push -u origin main

if ($LASTEXITCODE -eq 0) {
    Write-Host "`nSuccessfully pushed to GitHub!" -ForegroundColor Green
} else {
    Write-Host "`nPush failed. You may need to:" -ForegroundColor Yellow
    Write-Host "1. Authenticate with GitHub (use GitHub Desktop or configure credentials)" -ForegroundColor White
    Write-Host "2. Check if the repository exists and you have access" -ForegroundColor White
}

