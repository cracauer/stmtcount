#include <vector>   // directive
#define SQR(x) \
    ((x) * (x)); do { a; } while (0)

/* block comment; with semicolons;
   if (x) { y; } */
struct P { int x; int y; };          // 3: x, y, };

int f(int n) {                        // 1 (function definition)
    int s = 0;                        // 1
    for (int i = 0; i < n; ++i)       // 1 (for)
        s += i;                       // 1
    if (s > 10) { s = 10; } else { s = 1; }  // if + 2 = 3
    do { --s; } while (s > 0);        // --s; + do-while ; = 2
    while (s < 3) ++s;                // while + ++s = 2
    const char* str = "not; a ; statement // nor comment";  // 1
    auto raw = R"x(also; not ) " counted;)x";               // 1
    char q = ';';                     // 1
    long big = 1'000'000;             // 1
    auto g = [](int a) { return a * 2; };  // return + outer = 2
    std::vector<int> v; std::for_each(v.begin(), v.end(), [&](int e) { s += e; });  // 1 + 1 + 1 = 3
    switch (s) { case 1: break; default: ; }  // switch + break = 2
    ;;                                // empty: 0
    return s;                         // 1
}
