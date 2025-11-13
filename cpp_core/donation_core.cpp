
/*
 * =====================================================
 * Clash of Clans Donation Bot - C++ Core Engine
 * =====================================================
 * FIXED: PrintWindow API for hardware-accelerated capture
 * DEBUG MODE: Saves images for troubleshooting
 * =====================================================
 */

#include <windows.h>
#ifndef PW_RENDERFULLCONTENT
// PW_RENDERFULLCONTENT was introduced in newer Windows SDKs; provide a fallback
// value so the code compiles with older SDKs. Value 0x00000002 corresponds to
// the flag that requests full content rendering for PrintWindow.
#define PW_RENDERFULLCONTENT 0x00000002
#endif

#include <iostream>
#include <string>
#include <vector>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <filesystem>
#include <opencv2/opencv.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>

// Single-header JSON library (include nlohmann/json.hpp)
#include "json.hpp"
using json = nlohmann::json;

namespace fs = std::filesystem;

// =====================================================
// DEBUG MODE SETTINGS
// =====================================================

const bool DEBUG_MODE = true;  // Set to false to disable
const std::string DEBUG_DIR = "debug_output";
int debug_capture_counter = 0;
int debug_match_counter = 0;

// =====================================================
// UTILITY FUNCTIONS
// =====================================================

std::string getCurrentTimestamp() {
    auto t = std::time(nullptr);
    auto tm = *std::localtime(&t);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

std::string getTimestampForFilename() {
    auto t = std::time(nullptr);
    auto tm = *std::localtime(&t);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y%m%d_%H%M%S");
    return oss.str();
}

void logInfo(const std::string& msg) {
    std::cerr << "[INFO][" << getCurrentTimestamp() << "] " << msg << std::endl;
}

void logError(const std::string& msg) {
    std::cerr << "[ERROR][" << getCurrentTimestamp() << "] " << msg << std::endl;
}

void logDebug(const std::string& msg) {
    if (DEBUG_MODE) {
        std::cerr << "[DEBUG][" << getCurrentTimestamp() << "] " << msg << std::endl;
    }
}

json createErrorResponse(const std::string& error) {
    return json{{"error", error}, {"timestamp", getCurrentTimestamp()}};
}

json createSuccessResponse(const json& data) {
    json response = data;
    response["timestamp"] = getCurrentTimestamp();
    return response;
}

void ensureDebugDirectory() {
    if (DEBUG_MODE) {
        if (!fs::exists(DEBUG_DIR)) {
            fs::create_directory(DEBUG_DIR);
            logInfo("Created debug directory: " + DEBUG_DIR);
        }
    }
}

// =====================================================
// SCREEN CAPTURE ENGINE (FIXED FOR EMULATORS)
// =====================================================

class ScreenCapture {
private:
    HWND targetWindow;
    
public:
    ScreenCapture() : targetWindow(nullptr) {}
    
    bool setTargetWindow(HWND hwnd) {
        if (!IsWindow(hwnd)) {
            logError("Invalid window handle");
            return false;
        }
        targetWindow = hwnd;
        logInfo("Target window set successfully");
        return true;
    }
    
   
    
    cv::Mat captureWindow() {
    if (!targetWindow || !IsWindow(targetWindow)) {
        logError("No valid target window");
        return cv::Mat();
    }

    // Enable DPI-aware math (use GetDpiForWindow if available, otherwise fallback)
    auto getWindowDPI = [](HWND hwnd) -> UINT {
        // Try to call GetDpiForWindow dynamically (available on newer Windows)
        typedef UINT(WINAPI *GetDpiForWindow_t)(HWND);
        HMODULE hUser32 = LoadLibraryA("user32.dll");
        if (hUser32) {
            GetDpiForWindow_t pGetDpiForWindow = (GetDpiForWindow_t)GetProcAddress(hUser32, "GetDpiForWindow");
            if (pGetDpiForWindow) {
                UINT dpi = pGetDpiForWindow(hwnd);
                FreeLibrary(hUser32);
                return dpi;
            }
            FreeLibrary(hUser32);
        }
        // Fallback: use device context DPI
        HDC hdc = GetDC(hwnd);
        UINT dpi = 96;
        if (hdc) {
            dpi = static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX));
            ReleaseDC(hwnd, hdc);
        }
        return dpi;
    };

    UINT dpi = getWindowDPI(targetWindow);
    double scale = dpi / 96.0;   // Windows base DPI = 96

    RECT wr;
    if (!GetWindowRect(targetWindow, &wr)) {
        logError("GetWindowRect failed");
        return cv::Mat();
    }

    int winWidth  = static_cast<int>((wr.right  - wr.left) * scale);
    int winHeight = static_cast<int>((wr.bottom - wr.top)  * scale);

    if (winWidth <= 0 || winHeight <= 0) {
        logError("Invalid window size");
        return cv::Mat();
    }

    // Create capture DCs
    HDC hScreen = GetDC(nullptr);
    HDC hMem    = CreateCompatibleDC(hScreen);
    HBITMAP hBmp = CreateCompatibleBitmap(hScreen, winWidth, winHeight);

    if (!hBmp || !hMem) {
        logError("Failed to allocate DC/bitmap");
        if (hMem) DeleteDC(hMem);
        ReleaseDC(nullptr, hScreen);
        return cv::Mat();
    }

    HBITMAP hOld = (HBITMAP)SelectObject(hMem, hBmp);

    // Try full content render first
    BOOL ok = PrintWindow(targetWindow, hMem, PW_RENDERFULLCONTENT);
    if (!ok) {
        // fallback — grab from desktop at exact coordinates
        ok = BitBlt(hMem, 0, 0, winWidth, winHeight, hScreen,
                    wr.left, wr.top, SRCCOPY);
    }

    Sleep(30);

    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = winWidth;
    bi.biHeight = -winHeight; // top-down
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;

    cv::Mat img(winHeight, winWidth, CV_8UC4);
    GetDIBits(hMem, hBmp, 0, winHeight, img.data, (BITMAPINFO*)&bi, DIB_RGB_COLORS);

    // cleanup
    SelectObject(hMem, hOld);
    DeleteObject(hBmp);
    DeleteDC(hMem);
    ReleaseDC(nullptr, hScreen);

    cv::Mat result;
    cv::cvtColor(img, result, cv::COLOR_BGRA2BGR);

    logInfo("Captured full window: " +
            std::to_string(winWidth) + "x" + std::to_string(winHeight) +
            " (DPI " + std::to_string(dpi) + ")");

    return result;
}


};

// =====================================================
// TEMPLATE MATCHING ENGINE
// =====================================================

class TemplateMatcher {
private:
    cv::Mat templateImg;
    double confidenceThreshold;
    
public:
    TemplateMatcher() : confidenceThreshold(0.8) {}
    
    bool loadTemplate(const std::string& path) {
        templateImg = cv::imread(path, cv::IMREAD_COLOR);
        
        if (templateImg.empty()) {
            logError("Failed to load template: " + path);
            return false;
        }
        
        logInfo("Template loaded: " + path + " (" + 
                std::to_string(templateImg.cols) + "x" + 
                std::to_string(templateImg.rows) + ")");
        
        // DEBUG: Save template to debug folder
        if (DEBUG_MODE) {
            ensureDebugDirectory();
            std::string debug_path = DEBUG_DIR + "/template_loaded.png";
            cv::imwrite(debug_path, templateImg);
            logDebug("Saved template copy: " + debug_path);
        }
        
        return true;
    }
    
    json findTemplate(const cv::Mat& screen) {
        if (templateImg.empty()) {
            return createErrorResponse("Template not loaded");
        }
        
        if (screen.empty()) {
            return createErrorResponse("Screen capture is empty");
        }
        
        // Ensure both images have same number of channels
        cv::Mat screenGray, templateGray;
        if (screen.channels() == 3) {
            cv::cvtColor(screen, screenGray, cv::COLOR_BGR2GRAY);
        } else {
            screenGray = screen.clone();
        }
        
        if (templateImg.channels() == 3) {
            cv::cvtColor(templateImg, templateGray, cv::COLOR_BGR2GRAY);
        } else {
            templateGray = templateImg.clone();
        }
        
        // Perform template matching
        cv::Mat result;
        try {
            cv::matchTemplate(screenGray, templateGray, result, cv::TM_CCOEFF_NORMED);
        } catch (const cv::Exception& e) {
            return createErrorResponse("Template matching failed: " + std::string(e.what()));
        }
        
        // Find best match
        double minVal, maxVal;
        cv::Point minLoc, maxLoc;
        cv::minMaxLoc(result, &minVal, &maxVal, &minLoc, &maxLoc);
        
        // Calculate center point
        int centerX = maxLoc.x + templateImg.cols / 2;
        int centerY = maxLoc.y + templateImg.rows / 2;
        
        // DEBUG: Save match visualization
        if (DEBUG_MODE && debug_match_counter < 10) {
            cv::Mat debugImg = screen.clone();
            
            // Draw rectangle around match location
            cv::rectangle(debugImg, maxLoc, 
                         cv::Point(maxLoc.x + templateImg.cols, maxLoc.y + templateImg.rows),
                         (maxVal >= confidenceThreshold) ? cv::Scalar(0, 255, 0) : cv::Scalar(0, 0, 255),
                         3);
            
            // Draw center point
            cv::circle(debugImg, cv::Point(centerX, centerY), 5, cv::Scalar(255, 0, 0), -1);
            
            // Add confidence text
            std::stringstream ss;
            ss << std::fixed << std::setprecision(3) << "Confidence: " << maxVal;
            cv::putText(debugImg, ss.str(), cv::Point(10, 30),
                       cv::FONT_HERSHEY_SIMPLEX, 1.0,
                       (maxVal >= confidenceThreshold) ? cv::Scalar(0, 255, 0) : cv::Scalar(0, 0, 255),
                       2);
            
            // Add match status
            std::string status = (maxVal >= confidenceThreshold) ? "FOUND" : "NOT FOUND";
            cv::putText(debugImg, status, cv::Point(10, 70),
                       cv::FONT_HERSHEY_SIMPLEX, 1.0,
                       (maxVal >= confidenceThreshold) ? cv::Scalar(0, 255, 0) : cv::Scalar(0, 0, 255),
                       2);
            
            std::string debug_path = DEBUG_DIR + "/match_" + 
                                    std::to_string(debug_match_counter) + "_conf_" + 
                                    std::to_string((int)(maxVal * 1000)) + "_" +
                                    getTimestampForFilename() + ".png";
            cv::imwrite(debug_path, debugImg);
            logDebug("Saved match visualization: " + debug_path);
            debug_match_counter++;
        }
        
        json response;
        response["found"] = maxVal >= confidenceThreshold;
        response["confidence"] = maxVal;
        response["x"] = centerX;
        response["y"] = centerY;
        response["threshold"] = confidenceThreshold;
        
        if (maxVal >= confidenceThreshold) {
            logInfo("✓ Template FOUND at (" + std::to_string(centerX) + ", " + 
                    std::to_string(centerY) + ") confidence: " + std::to_string(maxVal));
        } else {
            logInfo("✗ Template NOT FOUND (confidence: " + std::to_string(maxVal) + 
                    " < threshold: " + std::to_string(confidenceThreshold) + ")");
        }
        
        return createSuccessResponse(response);
    }
    
    void setConfidenceThreshold(double threshold) {
        confidenceThreshold = threshold;
        logInfo("Confidence threshold set to: " + std::to_string(threshold));
    }
};

// =====================================================
// MOUSE AUTOMATION
// =====================================================

class MouseController {
private:
    HWND targetWindow;
    
public:
    MouseController() : targetWindow(nullptr) {}
    
    void setTargetWindow(HWND hwnd) {
        targetWindow = hwnd;
    }
    
    bool click(int x, int y) {
        if (!targetWindow || !IsWindow(targetWindow)) {
            logError("No valid target window for click");
            return false;
        }
        
        // Bring window to foreground
        SetForegroundWindow(targetWindow);
        Sleep(50);
        
        // Convert client coordinates to screen coordinates
        POINT pt = {x, y};
        ClientToScreen(targetWindow, &pt);
        
        // Save current cursor position
        POINT oldPos;
        GetCursorPos(&oldPos);
        
        // Move and click
        SetCursorPos(pt.x, pt.y);
        Sleep(50);
        
        mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
        Sleep(50);
        mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
        
        logInfo("Clicked at (" + std::to_string(x) + ", " + std::to_string(y) + ")");
        
        // Restore cursor position
        Sleep(100);
        SetCursorPos(oldPos.x, oldPos.y);
        
        return true;
    }
    
    bool clickSequence(const std::vector<std::pair<int, int>>& coords, int delayMs = 200) {
        for (const auto& coord : coords) {
            if (!click(coord.first, coord.second)) {
                return false;
            }
            Sleep(delayMs);
        }
        return true;
    }
};

// =====================================================
// MAIN ENGINE
// =====================================================

class DonationBotEngine {
private:
    ScreenCapture screenCap;
    TemplateMatcher matcher;
    MouseController mouse;
    bool initialized;

    // ===================== NEW SECTION START =====================
    cv::Rect findDonationRegion(const cv::Mat& screen) {
        cv::Mat elixir = cv::imread("assets/elixir.png");
        cv::Mat dark = cv::imread("assets/dark_elixir.png");

        if (elixir.empty() && dark.empty()) {
            logError("Missing elixir templates in assets/");
            return {};
        }

        cv::Mat grayScreen;
        cv::cvtColor(screen, grayScreen, cv::COLOR_BGR2GRAY);

        auto matchIcon = [&](const cv::Mat& templ) -> cv::Rect {
            if (templ.empty()) return {};
            cv::Mat result;
            cv::matchTemplate(grayScreen, templ, result, cv::TM_CCOEFF_NORMED);
            double minVal, maxVal;
            cv::Point minLoc, maxLoc;
            cv::minMaxLoc(result, &minVal, &maxVal, &minLoc, &maxLoc);
            if (maxVal > 0.7) {
                logInfo("Matched resource icon, confidence=" + std::to_string(maxVal));
                return cv::Rect(maxLoc.x, maxLoc.y, templ.cols, templ.rows);
            }
            return {};
        };

        cv::Rect anchor = matchIcon(elixir);
        if (anchor.empty())
            anchor = matchIcon(dark);

        if (anchor.empty()) {
            logError("Could not find donation anchors (elixir icons)");
            return {};
        }

        // Define region below icons (for 2560x1600 scaled layout)
        int roiX = anchor.x - 40;
        int roiY = anchor.y + anchor.height + 25;
        int roiW = 700;
        int roiH = 500;

        // Clamp region
        roiX = std::max(0, roiX);
        roiY = std::max(0, roiY);
        roiW = std::min(roiW, screen.cols - roiX);
        roiH = std::min(roiH, screen.rows - roiY);

        logInfo("Donation ROI detected at " + std::to_string(roiX) + "," +
                std::to_string(roiY) + " size=" + std::to_string(roiW) + "x" + std::to_string(roiH));

        if (DEBUG_MODE) {
            cv::Mat debug = screen.clone();
            cv::rectangle(debug, cv::Rect(roiX, roiY, roiW, roiH), cv::Scalar(0, 255, 255), 3);
            cv::imwrite(DEBUG_DIR + "/donation_region_" + getTimestampForFilename() + ".png", debug);
        }

        return cv::Rect(roiX, roiY, roiW, roiH);
    }

    void clickRandomInside(const cv::Rect& region) {
        if (region.width <= 0 || region.height <= 0) return;
        int x = region.x + rand() % region.width;
        int y = region.y + rand() % region.height;
        mouse.click(x, y);
        logInfo("Clicked inside donation region at (" + std::to_string(x) + "," + std::to_string(y) + ")");
    }
    // ===================== NEW SECTION END =====================

public:
    DonationBotEngine() : initialized(false) {
        if (DEBUG_MODE) {
            ensureDebugDirectory();
            logInfo("==========================================");
            logInfo("DEBUG MODE ENABLED");
            logInfo("Images saved to: " + DEBUG_DIR);
            logInfo("First 10 captures/matches will be saved");
            logInfo("==========================================");
        }
    }

    json initialize(HWND hwnd, const std::string& templatePath) {
        logInfo("Initializing Donation Bot Engine...");

        if (!screenCap.setTargetWindow(hwnd)) {
            return createErrorResponse("Failed to set target window");
        }

        if (!matcher.loadTemplate(templatePath)) {
            return createErrorResponse("Failed to load template: " + templatePath);
        }

        mouse.setTargetWindow(hwnd);
        initialized = true;

        logInfo("Engine initialized successfully");
        return createSuccessResponse(json{{"status", "initialized"}});
    }

    json capture() {
        if (!initialized) {
            return createErrorResponse("Engine not initialized");
        }

        cv::Mat screen = screenCap.captureWindow();
        if (screen.empty()) {
            return createErrorResponse("Screen capture failed");
        }

        return matcher.findTemplate(screen);
    }

    json clickAt(int x, int y) {
        if (!initialized) {
            return createErrorResponse("Engine not initialized");
        }

        if (mouse.click(x, y)) {
            return createSuccessResponse(json{{"clicked", true, "x", x, "y", y}});
        }

        return createErrorResponse("Click failed");
    }

    json clickSequence(const json& coords) {
        if (!initialized) {
            return createErrorResponse("Engine not initialized");
        }

        std::vector<std::pair<int, int>> points;
        for (const auto& coord : coords) {
            points.push_back({coord["x"], coord["y"]});
        }

        if (mouse.clickSequence(points)) {
            return createSuccessResponse(json{{"clicked_sequence", true, "count", points.size()}});
        }

        return createErrorResponse("Click sequence failed");
    }

    void setConfidence(double threshold) {
        matcher.setConfidenceThreshold(threshold);
    }

    // ===================== NEW COMMAND: DONATE =====================
    json donate() {
        if (!initialized) {
            return createErrorResponse("Engine not initialized");
        }

        cv::Mat screen = screenCap.captureWindow();
        if (screen.empty()) {
            return createErrorResponse("Screen capture failed");
        }

        cv::Rect roi = findDonationRegion(screen);
        if (roi.empty()) {
            return createErrorResponse("Donation region not found");
        }

        clickRandomInside(roi);
        return createSuccessResponse(json{
            {"status", "donated"},
            {"roi_x", roi.x},
            {"roi_y", roi.y},
            {"roi_w", roi.width},
            {"roi_h", roi.height}
        });
    }
    // ================================================================
};

// =====================================================
// COMMAND PROCESSOR (PATCHED)
// =====================================================

class CommandProcessor {
private:
    DonationBotEngine engine;
    bool running;

    void sendResponse(const json& response) {
        std::cout << response.dump() << std::endl;
        std::cout.flush();
    }

    void processCommand(const json& cmd) {
        try {
            std::string action = cmd["action"];

            if (action == "init") {
                HWND hwnd = reinterpret_cast<HWND>(cmd["hwnd"].get<long long>());
                std::string templatePath = cmd["template"];
                sendResponse(engine.initialize(hwnd, templatePath));

            } else if (action == "capture") {
                sendResponse(engine.capture());

            } else if (action == "click") {
                int x = cmd["x"];
                int y = cmd["y"];
                sendResponse(engine.clickAt(x, y));

            } else if (action == "click_sequence") {
                sendResponse(engine.clickSequence(cmd["coords"]));

            } else if (action == "set_confidence") {
                double threshold = cmd["threshold"];
                engine.setConfidence(threshold);
                sendResponse(createSuccessResponse(json{{"status", "confidence_updated"}}));

            } 
            // ===================== NEW COMMAND: DONATE =====================
            else if (action == "donate") {
                sendResponse(engine.donate());
            }
            // ================================================================
            else if (action == "exit") {
                logInfo("Exit command received");
                running = false;
                sendResponse(createSuccessResponse(json{{"status", "exiting"}}));
            } else {
                sendResponse(createErrorResponse("Unknown action: " + action));
            }

        } catch (const std::exception& e) {
            sendResponse(createErrorResponse(std::string("Command error: ") + e.what()));
        }
    }

public:
    CommandProcessor() : running(true) {}

    void run() {
        logInfo("Donation Bot C++ Core Engine Started");
        logInfo("Waiting for commands on stdin...");

        std::string line;
        while (running && std::getline(std::cin, line)) {
            if (line.empty()) continue;

            try {
                json cmd = json::parse(line);
                processCommand(cmd);
            } catch (const json::parse_error& e) {
                sendResponse(createErrorResponse(std::string("JSON parse error: ") + e.what()));
            }
        }

        logInfo("Engine shutdown complete");
    }
};

// =====================================================
// ENTRY POINT
// =====================================================

int main() {
    try {
        CommandProcessor processor;
        processor.run();
        return 0;
    } catch (const std::exception& e) {
        logError(std::string("Fatal error: ") + e.what());
        return 1;
    }
}
