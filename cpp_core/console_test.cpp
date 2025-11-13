#include <iostream>
#include <windows.h>

int main() {
    std::cerr << "Step 1: main entered" << std::endl;
    AllocConsole();
    std::cerr << "Step 2: console allocated" << std::endl;
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
    std::cout << "Step 3: stdout works" << std::endl;
    std::cerr << "Step 4: stderr works" << std::endl;
    MessageBoxA(NULL, "If you see this popup, program reached end", "Test", MB_OK);
    return 0;
}
