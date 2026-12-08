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
