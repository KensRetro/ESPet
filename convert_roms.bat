@echo off
echo ===================================================
echo  Commodore PET / SuperPET ROM Converter for Windows
echo ===================================================
echo.

:: Try standard 'python' first, then the Windows 'py' launcher
python --version >nul 2>&1
if %errorlevel% equ 0 (
    python convert_roms.py
    goto :done
)

py --version >nul 2>&1
if %errorlevel% equ 0 (
    py convert_roms.py
    goto :done
)

echo [ERROR] Python 3 was not found on this PC.
echo Please install Python from https://python.org
echo (Make sure to check "Add Python to PATH" during installation.)

:done
echo.
pause
