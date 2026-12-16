@echo off
chcp 65001 >nul
cd /d "%~dp0"

rem 把下面这行换成你自己的 key，或者先 set DEEPSEEK_API_KEY=sk-xxx 再运行
if "%DEEPSEEK_API_KEY%"=="" (
  echo 没找到 DEEPSEEK_API_KEY。
  echo 先执行:  set DEEPSEEK_API_KEY=sk-你的key
  pause
  exit /b 2
)

echo 开烧。Ctrl+C 随时停，会打印累计报表。
python burn.py ^
  --provider deepseek ^
  --mode pyramid ^
  --rounds 0 ^
  --budget 20000000 ^
  --max-tokens 8192 ^
  --stuff 4 ^
  --sleep 1 ^
  --max-prompt 400000 ^
  --temperature 1.0 ^
  --price-in 0.27 ^
  --price-out 1.10 ^
  --report report.json ^
  --jsonl burn.jsonl
pause
