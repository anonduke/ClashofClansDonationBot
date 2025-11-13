"""
=====================================================
Clash of Clans Donation Bot - Python Controller
=====================================================
Orchestrates C++ engine, window detection, and
donation automation with full error handling.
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
    import psutil
except ImportError as e:
    print(f"[ERROR] Missing required module: {e}")
    print("Install with: pip install pywin32 pygetwindow psutil")
    sys.exit(1)

# =====================================================
# LOGGING CONFIGURATION
# =====================================================

logging.basicConfig(
    level=logging.INFO,
    format='[%(levelname)s][%(asctime)s] %(message)s',
    datefmt='%Y-%m-%d %H:%M:%S'
)
logger = logging.getLogger(__name__)

# =====================================================
# WINDOW DETECTOR
# =====================================================

class WindowDetector:
    """Detects and manages emulator windows"""
    
    EMULATOR_NAMES = [
        "Clash of Clans - FasaluRahmanfrkp",
        "LDPlayer",
        "BlueStacks",
        "Google Play Games",
        "NoxPlayer",
        "MEmu",
        "Clash of Clans"
    ]
    
    @staticmethod
    def find_emulator_window() -> Optional[int]:
        """Find the emulator window and return its HWND"""
        logger.info("Searching for emulator window...")
        
        try:
            # Get all windows
            windows = gw.getAllWindows()
            
            for window in windows:
                for emulator in WindowDetector.EMULATOR_NAMES:
                    if emulator.lower() in window.title.lower() and window.visible:
                        hwnd = win32gui.FindWindow(None, window.title)
                        logger.info(f"Found window: '{window.title}' (HWND: {hwnd})")
                        return hwnd
            
            logger.error("No emulator window found")
            return None
            
        except Exception as e:
            logger.error(f"Window detection error: {e}")
            return None
    
    @staticmethod
    def bring_to_foreground(hwnd: int) -> bool:
        """Bring window to foreground"""
        try:
            win32gui.ShowWindow(hwnd, win32con.SW_RESTORE)
            win32gui.SetForegroundWindow(hwnd)
            time.sleep(0.5)
            logger.info("Window brought to foreground")
            return True
        except Exception as e:
            logger.error(f"Failed to bring window to foreground: {e}")
            return False

# =====================================================
# C++ ENGINE INTERFACE
# =====================================================

class CPPEngine:
    """Manages communication with C++ core engine"""
    
    def __init__(self, exe_path: str):
        self.exe_path = exe_path
        self.process: Optional[subprocess.Popen] = None
        self.running = False
        self.command_timeout = 10.0
        self.stderr_thread: Optional[threading.Thread] = None
        
    def start(self) -> bool:
        """Start the C++ engine subprocess"""
        if not os.path.exists(self.exe_path):
            logger.error(f"C++ engine not found: {self.exe_path}")
            return False
        
        try:
            logger.info(f"Starting C++ engine: {self.exe_path}")
            self.process = subprocess.Popen(
                [self.exe_path],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                bufsize=1,
                universal_newlines=True
            )
            
            # Start stderr monitoring thread
            self.stderr_thread = threading.Thread(target=self._monitor_stderr, daemon=True)
            self.stderr_thread.start()
            
            self.running = True
            logger.info("C++ engine started successfully")
            time.sleep(1)  # Give it time to initialize
            return True
            
        except Exception as e:
            logger.error(f"Failed to start C++ engine: {e}")
            return False
    
    def _monitor_stderr(self):
        """Monitor stderr output from C++ engine"""
        if not self.process or not self.process.stderr:
            return
        
        try:
            for line in iter(self.process.stderr.readline, ''):
                if line:
                    print(f"[C++] {line.rstrip()}")
        except Exception as e:
            logger.error(f"Error monitoring stderr: {e}")
    
    def send_command(self, command: Dict[str, Any]) -> Optional[Dict[str, Any]]:
        """Send command to C++ engine and receive response"""
        if not self.running or not self.process:
            logger.error("C++ engine not running")
            return {"error": "Engine not running"}
        
        try:
            # Send command
            cmd_json = json.dumps(command) + '\n'
            self.process.stdin.write(cmd_json)
            self.process.stdin.flush()
            
            # Read response with timeout
            start_time = time.time()
            while time.time() - start_time < self.command_timeout:
                if self.process.poll() is not None:
                    logger.error("C++ engine terminated unexpectedly")
                    self.running = False
                    return {"error": "Engine terminated"}
                
                line = self.process.stdout.readline()
                if line:
                    try:
                        response = json.loads(line.strip())
                        return response
                    except json.JSONDecodeError as e:
                        logger.error(f"Invalid JSON response: {line}")
                        continue
            
            logger.error("Command timeout")
            return {"error": "Command timeout"}
            
        except Exception as e:
            logger.error(f"Command error: {e}")
            return {"error": str(e)}
    
    def stop(self):
        """Stop the C++ engine"""
        if self.process:
            logger.info("Stopping C++ engine...")
            try:
                self.send_command({"action": "exit"})
                time.sleep(0.5)
                self.process.terminate()
                self.process.wait(timeout=5)
            except Exception as e:
                logger.error(f"Error stopping engine: {e}")
                self.process.kill()
            
            self.running = False
            logger.info("C++ engine stopped")

# =====================================================
# DONATION BOT CONTROLLER
# =====================================================

class DonationBotController:
    """Main controller for the donation bot"""
    
    def __init__(self, cpp_exe: str, template_path: str, troop_coords: List[tuple]):
        self.cpp_engine = CPPEngine(cpp_exe)
        self.template_path = template_path
        self.troop_coords = troop_coords
        self.hwnd: Optional[int] = None
        self.running = False
        self.stats = {
            "donations": 0,
            "detections": 0,
            "errors": 0,
            "start_time": None
        }
    
    def initialize(self) -> bool:
        """Initialize the bot"""
        logger.info("=" * 60)
        logger.info("Clash of Clans Donation Bot - Initializing")
        logger.info("=" * 60)
        
        # Check template exists
        if not os.path.exists(self.template_path):
            logger.error(f"Template not found: {self.template_path}")
            return False
        
        # Find emulator window
        self.hwnd = WindowDetector.find_emulator_window()
        if not self.hwnd:
            logger.error("Please start your emulator and ensure Clash of Clans is visible")
            return False
        
        # Bring to foreground
        WindowDetector.bring_to_foreground(self.hwnd)
        
        # Start C++ engine
        if not self.cpp_engine.start():
            return False
        
        # Initialize engine
        logger.info("Initializing C++ engine...")
        response = self.cpp_engine.send_command({
            "action": "init",
            "hwnd": self.hwnd,
            "template": str(Path(self.template_path).absolute())
        })
        
        if not response or "error" in response:
            logger.error(f"Engine initialization failed: {response}")
            return False
        
        logger.info("Initialization complete!")
        self.stats["start_time"] = datetime.now()
        return True
    
    def detect_donate_button(self) -> Optional[Dict[str, Any]]:
        """Detect the donation button"""
        response = self.cpp_engine.send_command({"action": "capture"})
        
        if not response or "error" in response:
            logger.error(f"Detection error: {response}")
            self.stats["errors"] += 1
            return None
        
        if response.get("found"):
            self.stats["detections"] += 1
            logger.info(f"✓ Button detected at ({response['x']}, {response['y']}) "
                       f"confidence: {response['confidence']:.2f}")
        
        return response
    
    def perform_donation(self, button_x: int, button_y: int) -> bool:
        """Perform the donation sequence"""
        try:
            # Click donation button
            logger.info("Clicking donation button...")
            response = self.cpp_engine.send_command({
                "action": "click",
                "x": button_x,
                "y": button_y
            })
            
            if not response or "error" in response:
                logger.error(f"Button click failed: {response}")
                return False
            
            time.sleep(0.5)
            
            # Click troop coordinates
            logger.info(f"Donating troops ({len(self.troop_coords)} clicks)...")
            coords_json = [{"x": x, "y": y} for x, y in self.troop_coords]
            response = self.cpp_engine.send_command({
                "action": "click_sequence",
                "coords": coords_json
            })
            
            if not response or "error" in response:
                logger.error(f"Troop donation failed: {response}")
                return False
            
            self.stats["donations"] += 1
            logger.info(f"✓ Donation complete! Total donations: {self.stats['donations']}")
            return True
            
        except Exception as e:
            logger.error(f"Donation error: {e}")
            self.stats["errors"] += 1
            return False
    
    def print_statistics(self):
        """Print current statistics"""
        if self.stats["start_time"]:
            elapsed = (datetime.now() - self.stats["start_time"]).total_seconds()
            hours = int(elapsed // 3600)
            minutes = int((elapsed % 3600) // 60)
            
            logger.info("=" * 60)
            logger.info(f"Runtime: {hours}h {minutes}m | "
                       f"Donations: {self.stats['donations']} | "
                       f"Detections: {self.stats['detections']} | "
                       f"Errors: {self.stats['errors']}")
            logger.info("=" * 60)
    
    def run(self, scan_interval: float = 2.0):
        """Main bot loop"""
        if not self.initialize():
            logger.error("Initialization failed. Exiting.")
            return
        
        self.running = True
        logger.info(f"Bot is running! Scanning every {scan_interval}s")
        logger.info("Press Ctrl+C to stop")
        
        consecutive_errors = 0
        max_consecutive_errors = 5
        
        try:
            while self.running:
                try:
                    # Detect button
                    result = self.detect_donate_button()
                    
                    if result and result.get("found"):
                        # Perform donation
                        if self.perform_donation(result["x"], result["y"]):
                            consecutive_errors = 0
                            # Wait longer after donation
                            time.sleep(5)
                        else:
                            consecutive_errors += 1
                    else:
                        consecutive_errors = 0
                    
                    # Check for too many errors
                    if consecutive_errors >= max_consecutive_errors:
                        logger.error(f"Too many consecutive errors ({consecutive_errors}). "
                                   "Restarting engine...")
                        self.restart_engine()
                        consecutive_errors = 0
                    
                    # Print stats periodically
                    if self.stats["detections"] % 10 == 0 and self.stats["detections"] > 0:
                        self.print_statistics()
                    
                    # Wait before next scan
                    time.sleep(scan_interval)
                    
                except KeyboardInterrupt:
                    raise
                except Exception as e:
                    logger.error(f"Loop error: {e}")
                    consecutive_errors += 1
                    time.sleep(2)
        
        except KeyboardInterrupt:
            logger.info("Keyboard interrupt received")
        
        finally:
            self.shutdown()
    
    def restart_engine(self):
        """Restart the C++ engine"""
        logger.info("Restarting C++ engine...")
        self.cpp_engine.stop()
        time.sleep(2)
        
        if self.cpp_engine.start():
            response = self.cpp_engine.send_command({
                "action": "init",
                "hwnd": self.hwnd,
                "template": str(Path(self.template_path).absolute())
            })
            if not response or "error" in response:
                logger.error("Engine restart failed")
                self.running = False
        else:
            logger.error("Failed to restart engine")
            self.running = False
    
    def shutdown(self):
        """Graceful shutdown"""
        logger.info("Shutting down...")
        self.running = False
        self.print_statistics()
        self.cpp_engine.stop()
        logger.info("Shutdown complete")

# =====================================================
# MAIN ENTRY POINT
# =====================================================

def main():
    # Configuration
    CPP_EXE = "../cpp_core/donation_core.exe"
    TEMPLATE_IMAGE = "../assets/donate_button.png"
    
    # Troop donation coordinates (adjust for your emulator resolution)
    # These should be the coordinates of your troop slots
    TROOP_COORDS = [
        (300, 500),  # First troop slot
        (400, 500),  # Second troop slot
        (500, 500),  # Third troop slot (adjust as needed)
    ]
    
    # Validate paths
    if not os.path.exists(CPP_EXE):
        logger.error(f"C++ engine not found: {CPP_EXE}")
        logger.error("Please compile donation_core.cpp first")
        return
    
    if not os.path.exists(TEMPLATE_IMAGE):
        logger.error(f"Template image not found: {TEMPLATE_IMAGE}")
        logger.error("Please add donate_button.png to the assets folder")
        return
    
    # Create and run bot
    bot = DonationBotController(
        cpp_exe=CPP_EXE,
        template_path=TEMPLATE_IMAGE,
        troop_coords=TROOP_COORDS
    )
    
    bot.run(scan_interval=2.0)

if __name__ == "__main__":
    main()