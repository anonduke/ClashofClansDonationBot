"""
=====================================================
Clash of Clans Donation Bot - Python Controller (Final Auto-Troop Click)
=====================================================
Automates donations by clicking the detected 'Donate'
button and then clicking all troop slot coordinates.
=====================================================
"""

import subprocess
import json
import time
import sys
import os
from pathlib import Path
from typing import Optional, Dict, Any, List
import threading
import logging
from datetime import datetime

try:
    import pygetwindow as gw
    import win32gui
    import win32con
except ImportError as e:
    print(f"[ERROR] Missing module: {e}")
    print("Install it using: pip install pywin32 pygetwindow")
    sys.exit(1)

# =====================================================
# LOGGING
# =====================================================

logging.basicConfig(
    level=logging.INFO,
    format='[%(levelname)s][%(asctime)s] %(message)s',
    datefmt='%Y-%m-%d %H:%M:%S'
)
logger = logging.getLogger(__name__)

# =====================================================
# WINDOW HANDLER
# =====================================================

class WindowDetector:
    EMULATOR_NAMES = [
        "Clash of Clans - FasaluRahmanfrkp",
        "BlueStacks", "LDPlayer", "NoxPlayer",
        "MEmu", "Google Play Games", "Clash of Clans"
    ]

    @staticmethod
    def find_emulator_window() -> Optional[int]:
        try:
            windows = gw.getAllWindows()
            for win in windows:
                for name in WindowDetector.EMULATOR_NAMES:
                    if name.lower() in win.title.lower() and win.visible:
                        hwnd = win32gui.FindWindow(None, win.title)
                        logger.info(f"Found window: '{win.title}' (HWND: {hwnd})")
                        return hwnd
        except Exception as e:
            logger.error(f"Window detection error: {e}")
        return None

    @staticmethod
    def bring_to_foreground(hwnd: int) -> bool:
        try:
            win32gui.ShowWindow(hwnd, win32con.SW_RESTORE)
            win32gui.SetForegroundWindow(hwnd)
            time.sleep(0.5)
            logger.info("Window brought to foreground")
            return True
        except Exception as e:
            logger.error(f"Failed to bring window forward: {e}")
            return False

# =====================================================
# C++ ENGINE WRAPPER
# =====================================================

class CPPEngine:
    def __init__(self, exe_path: str):
        self.exe_path = exe_path
        self.process: Optional[subprocess.Popen] = None
        self.running = False

    def start(self) -> bool:
        if not os.path.exists(self.exe_path):
            logger.error(f"C++ engine not found: {self.exe_path}")
            return False
        try:
            abs_path = str(Path(self.exe_path).absolute())
            self.process = subprocess.Popen(
                [abs_path],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                bufsize=1,
                universal_newlines=True,
                cwd=os.path.dirname(abs_path)
            )
            time.sleep(2)
            if self.process.poll() is not None:
                logger.error("C++ engine failed to start")
                return False
            threading.Thread(target=self._stderr_thread, daemon=True).start()
            self.running = True
            return True
        except Exception as e:
            logger.error(f"Engine start error: {e}")
            return False

    def _stderr_thread(self):
        if not self.process or not self.process.stderr:
            return
        for line in iter(self.process.stderr.readline, ''):
            if line.strip():
                print(f"[C++] {line.strip()}")

    def send(self, cmd: Dict[str, Any]) -> Dict[str, Any]:
        if not self.running or not self.process:
            return {"error": "Engine not running"}
        try:
            payload = json.dumps(cmd) + "\n"
            self.process.stdin.write(payload)
            self.process.stdin.flush()
            line = self.process.stdout.readline().strip()
            return json.loads(line) if line.startswith("{") else {"error": "No JSON response"}
        except Exception as e:
            return {"error": str(e)}

    def stop(self):
        if not self.process:
            return
        try:
            self.send({"action": "exit"})
            time.sleep(0.5)
            self.process.terminate()
            self.process.wait(timeout=2)
        except Exception:
            pass
        self.running = False
        logger.info("C++ engine stopped")

# =====================================================
# BOT CONTROLLER
# =====================================================

class DonationBotController:
    def __init__(self, cpp_exe: str, template_path: str):
        self.cpp_engine = CPPEngine(cpp_exe)
        self.template_path = template_path
        self.hwnd: Optional[int] = None
        self.running = False
        self.stats = {"donations": 0, "detections": 0, "errors": 0, "start_time": None}

        # === Troop Coordinates ===
        self.troop_coords = [
            (736, 325), (822, 322), (897, 315), (965, 318), (1025, 319), (1100, 323), (1172, 326),
            (769, 401), (813, 409), (891, 404), (961, 409), (1043, 409), (1106, 406), (1191, 411),
            (755, 533), (818, 537), (884, 537), (970, 545), (1047, 541), (1104, 546), (1168, 541)
        ]

    def initialize(self) -> bool:
        logger.info("=" * 60)
        logger.info("Clash of Clans Donation Bot - Initializing")
        logger.info("=" * 60)
        if not os.path.exists(self.template_path):
            logger.error(f"Template not found: {self.template_path}")
            return False

        self.hwnd = WindowDetector.find_emulator_window()
        if not self.hwnd:
            logger.error("No emulator window found")
            return False
        WindowDetector.bring_to_foreground(self.hwnd)
        if not self.cpp_engine.start():
            return False

        response = self.cpp_engine.send({
            "action": "init",
            "hwnd": self.hwnd,
            "template": str(Path(self.template_path).absolute())
        })
        if "error" in response:
            logger.error(f"Initialization error: {response['error']}")
            return False

        self.stats["start_time"] = datetime.now()
        logger.info("✓ Initialization complete!")
        return True

    def perform_donation(self, button_x: int, button_y: int) -> bool:
        logger.info("Clicking donation button...")
        click_resp = self.cpp_engine.send({"action": "click", "x": button_x, "y": button_y})
        if "error" in click_resp:
            logger.error(click_resp["error"])
            return False

        logger.info("Waiting for donation window...")
        time.sleep(1.0)

        # Click all troop coordinates
        logger.info(f"Clicking {len(self.troop_coords)} troop slots...")
        for x, y in self.troop_coords:
            resp = self.cpp_engine.send({"action": "click", "x": x, "y": y})
            if "error" in resp:
                logger.error(f"Click failed at ({x},{y}) -> {resp['error']}")
            time.sleep(0.15)

        logger.info("✓ Donation complete")
        self.stats["donations"] += 1
        return True

    def detect_and_donate(self):
        result = self.cpp_engine.send({"action": "capture"})
        if not result or "error" in result or not result.get("found"):
            return False
        self.stats["detections"] += 1
        logger.info(f"✓ Button detected at ({result['x']},{result['y']}) conf={result.get('confidence', 0):.2f}")
        return self.perform_donation(result["x"], result["y"])

    def run(self, interval: float = 3.0):
        if not self.initialize():
            return
        self.running = True
        logger.info(f"Bot running — scan every {interval:.1f}s")
        try:
            while self.running:
                self.detect_and_donate()
                time.sleep(interval)
        except KeyboardInterrupt:
            logger.info("User stopped bot")
        finally:
            self.cpp_engine.stop()
            logger.info("Shutdown complete")

# =====================================================
# MAIN
# =====================================================

def main():
    CPP_EXE = "cpp_core/donation_core.exe"
    TEMPLATE = "assets/donate_button.png"
    bot = DonationBotController(CPP_EXE, TEMPLATE)
    bot.run(interval=3.0)

if __name__ == "__main__":
    main()
