@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo ============================================
echo  token-burner 离线自检（不联网，不花钱）
echo ============================================
python burn.py --provider fake --mode fork --rounds 8 --max-tokens 512 --show-reply
echo.
echo 离线跑完。要真烧，先配 key 再双击 真烧-DeepSeek.bat
pause
