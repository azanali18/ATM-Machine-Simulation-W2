//ATM machine simulation, one problem, two paradigms.

#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <memory>
#include <optional>
#include <functional>
#include <numeric>
#include <algorithm>
#include <iterator>
#include <sstream>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <ctime>
#include <utility>

using namespace std;

//  SECTION 1 - UTILITY FUNCTIONS (shared by both paradigms)
//  Input validation helpers (so bad input never crashes the program) and

static string nowTimestamp() {
    time_t t = time(nullptr);
    tm lt{};                        // broken-down local time (year, month, ...)
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &lt);
    return string(buf);
}

// Input validation

// A tiny "marker" type that is THROWN when the input stream closes (Ctrl+D /
// Ctrl+Z, or piped input that ran out). Without this, the read loops below
// would retry forever. It is caught once, in main(), so the program can
// shut down cleanly - objects are destroyed normally and no exit() is needed.
struct InputClosed {};
// Called by the read functions when the input stream has ended.
[[noreturn]] static void endOfInput() {
    throw InputClosed{};
}

// Throws away whatever is left on the current input line, so a bad entry like
// "12abc" cannot leak into the next prompt.
static void clearInputBuffer() {
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
}

// Reads an integer in [lo, hi]. Keeps asking until the input is valid.
// Handles non-numeric input (cin enters a "fail" state that must be cleared).
// All menus use this, so typing letters in a menu can never crash the program.
static int readInt(const string& prompt, int lo, int hi) {
    int v = 0;
    while (true) {
        cout << "  " << prompt;
      if  (cin >> v && v >= lo && v <= hi) {
            clearInputBuffer(); return v;
        }
        if (cin.eof()) endOfInput();     // stream closed -> stop asking
        cin.clear();                     // reset the fail state
        clearInputBuffer();              // discard the bad text
        cout << "  [!] Invalid. Enter a number between " << lo << " and " << hi << ".\n";
    }
}

// Reads a non-negative, finite money amount. Keeps asking until valid.
// (An amount of exactly 0 is accepted here; the banking rules reject it later.)
static double readAmount(const string& prompt) {
    double v = 0;
    while (true) {
        cout << "  " << prompt;
        if (cin >> v && v >= 0 && isfinite(v)) { clearInputBuffer(); return v; }
        if (cin.eof()) endOfInput();
        cin.clear();
        clearInputBuffer();
        cout << "  [!] Invalid amount. Try again.\n";
    }
}
