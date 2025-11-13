#include <windows.h>
#include <iostream>
#include <string>
#include <vector>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <opencv2/opencv.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>

// Single-header JSON library (include nlohmann/json.hpp)
#include "json.hpp"
using json = nlohmann::json;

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

void logInfo(const std::string& msg) {
    std::cerr << "[INFO][" << getCurrentTimestamp() << "] " << msg << std::endl;
}

void logError(const std::string& msg) {
    std::cerr << "[ERROR][" << getCurrentTimestamp() << "] " << msg << std::endl;
}

json createErrorResponse(const std::string& error) {
    return json{{"error", error}, {"timestamp", getCurrentTimestamp()}};
}

json createSuccessResponse(const json& data) {
    json response = data;
    response["timestamp"] = getCurrentTimestamp();
    return response;
}

// =====================================================
// SCREEN CAPTURE ENGINE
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
        
        // Get window dimensions
        RECT rect;
        if (!GetClientRect(targetWindow, &rect)) {
            logError("Failed to get window rect");
            return cv::Mat();
        }
        
        int width = rect.right - rect.left;
        int height = rect.bottom - rect.top;
        
        if (width <= 0 || height <= 0) {
            logError("Invalid window dimensions");
            return cv::Mat();
        }
        
        // Get device contexts
        HDC hdcWindow = GetDC(targetWindow);
        HDC hdcMemory = CreateCompatibleDC(hdcWindow);
        
        if (!hdcWindow || !hdcMemory) {
            logError("Failed to create device contexts");
            if (hdcWindow) ReleaseDC(targetWindow, hdcWindow);
            if (hdcMemory) DeleteDC(hdcMemory);
            return cv::Mat();
        }
        
        // Create bitmap
        HBITMAP hBitmap = CreateCompatibleBitmap(hdcWindow, width, height);
        if (!hBitmap) {
            logError("Failed to create compatible bitmap");
            ReleaseDC(targetWindow, hdcWindow);
            DeleteDC(hdcMemory);
            return cv::Mat();
        }
        
        SelectObject(hdcMemory, hBitmap);
        
        // Capture the screen
        if (!BitBlt(hdcMemory, 0, 0, width, height, hdcWindow, 0, 0, SRCCOPY)) {
            logError("BitBlt failed");
            DeleteObject(hBitmap);
            ReleaseDC(targetWindow, hdcWindow);
            DeleteDC(hdcMemory);
            return cv::Mat();
        }
        
        // Create OpenCV Mat
        BITMAPINFOHEADER bi = {0};
        bi.biSize = sizeof(BITMAPINFOHEADER);
        bi.biWidth = width;
        bi.biHeight = -height; // negative for top-down
        bi.biPlanes = 1;
        bi.biBitCount = 32;
        bi.biCompression = BI_RGB;
        
        cv::Mat mat(height, width, CV_8UC4);
        GetDIBits(hdcMemory, hBitmap, 0, height, mat.data, (BITMAPINFO*)&bi, DIB_RGB_COLORS);
        
        // Cleanup
        DeleteObject(hBitmap);
        ReleaseDC(targetWindow, hdcWindow);
        DeleteDC(hdcMemory);
        
        // Convert BGRA to BGR
        cv::Mat result;
        cv::cvtColor(mat, result, cv::COLOR_BGRA2BGR);
        
        logInfo("Screen captured: " + std::to_string(width) + "x" + std::to_string(height));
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
        
        json response;
        response["found"] = maxVal >= confidenceThreshold;
        response["confidence"] = maxVal;
        response["x"] = centerX;
        response["y"] = centerY;
        response["threshold"] = confidenceThreshold;
        
        if (maxVal >= confidenceThreshold) {
            logInfo("Template found at (" + std::to_string(centerX) + ", " + 
                    std::to_string(centerY) + ") confidence: " + std::to_string(maxVal));
        } else {
            logInfo("Template not found (confidence: " + std::to_string(maxVal) + 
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
    
public:
    DonationBotEngine() : initialized(false) {}
    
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
};

// =====================================================
// COMMAND PROCESSOR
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
                
            } else if (action == "exit") {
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
        AllocConsole();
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

// int main() {
//     try {
//         CommandProcessor processor;
//         processor.run();
//         return 0;
//     } catch (const std::exception& e) {
//         logError(std::string("Fatal error: ") + e.what());
//         return 1;
//     }
// }
#include <fstream>

int main(int argc, char* argv[]) {
    // Attach to existing console (PowerShell / CMD)
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        AllocConsole(); // fallback if none exists
    }

    // Rebind stdout/stderr
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);

    std::cerr << "==============================" << std::endl;
    std::cerr << " DonationBot C++ Core Started " << std::endl;
    std::cerr << "==============================" << std::endl;

    // Simple log file (always visible, even if console fails)
    std::ofstream log("donation_log.txt", std::ios::app);
    log << "[BOOT] donation_core.exe started" << std::endl;

    if (argc > 1 && std::string(argv[1]) == "--selftest") {
        std::cerr << "[TEST] Running self-test..." << std::endl;
        log << "[TEST] Running self-test..." << std::endl;

        HWND hwnd = FindWindowA(NULL, "BlueStacks");
        if (hwnd) {
            std::cerr << "✅ Found BlueStacks window!" << std::endl;
            log << "✅ Found BlueStacks window!" << std::endl;
        } else {
            std::cerr << "❌ No emulator found." << std::endl;
            log << "❌ No emulator found." << std::endl;
        }

        cv::Mat test(100, 100, CV_8UC3, cv::Scalar(0, 255, 0));
        if (cv::imwrite("opencv_test.jpg", test)) {
            std::cerr << "✅ OpenCV functional — wrote opencv_test.jpg" << std::endl;
            log << "✅ OpenCV functional — wrote opencv_test.jpg" << std::endl;
        } else {
            std::cerr << "❌ OpenCV write failed!" << std::endl;
            log << "❌ OpenCV write failed!" << std::endl;
        }

        std::cerr << "[DONE] Self-test complete." << std::endl;
        log << "[DONE] Self-test complete." << std::endl;
        log.close();
        return 0;
    }

    std::cerr << "[OK] Engine initialized — waiting for JSON commands..." << std::endl;
    log << "[OK] Engine initialized" << std::endl;
    log.close();

    CommandProcessor processor;
    processor.run();

    std::cerr << "[EXIT] Engine terminated normally." << std::endl;
    return 0;
}
