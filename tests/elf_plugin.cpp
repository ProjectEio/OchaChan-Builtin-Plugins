#include <ocha.h>
#include <cstring>
#include <stdexcept>

// Build once as a DT_NEEDED library and once as an ordinary NDK C++ plugin.
#ifdef OCHA_TEST_DEPENDENCY
extern "C" int fixture_answer() { return 42; }
#else
extern "C" int fixture_answer();
static int initial = fixture_answer();
static thread_local int calls;
static int *destroyed;
struct Lifetime {
    ~Lifetime() { if (destroyed) ++*destroyed; }
};
static Lifetime lifetime;

extern "C" int fixture_call(int *counter) {
    if (counter) destroyed = counter;
    char bytes[16];
    std::memset(bytes, initial, sizeof(bytes));
    try {
        throw std::runtime_error("normal unwind");
    } catch (const std::runtime_error &) {
        return bytes[0] + ++calls;
    }
}

static int parse(ocha_session) { return OCHA_INDEX_ONLY; }
static int init(ocha_module_env env, ocha_exports out) {
    if (initial != 42 || ocha_on_parse(out, "NDK", parse)) return -1;
    return ocha_register_detector(env, ocha_create_detector(".fixture", "Fixture"));
}
OCHA_MODULE("fixture", OCHA_ENGINE, init)
#endif
