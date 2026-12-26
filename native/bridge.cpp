#include "bridge.hpp"
#include "engine.hpp"
#include "frame_buffer.hpp"
#include "tlv.hpp"
#include <ocha/abi.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {
using namespace std;
using namespace ocha;
using Clock = chrono::steady_clock;
using Time = Clock::time_point;
constexpr unsigned FrameEvent = 1u << OCHA_FRAME;
constexpr unsigned ClockEvents = FrameEvent | (1u << OCHA_TIMER);

struct Command {
    int type = 0, phase = 0, device = 0, action = 0, value = 0;
    unsigned revision = 0;
    string code;
    float x = 0, y = 0;
    int request = Post;
    shared_ptr<void> window{};
    shared_ptr<promise<void>> detached{};
};

struct Session;
mutex registry;
map<int64_t, shared_ptr<Session>> live;
int64_t sequence = 0;

shared_ptr<Session> lookup(int64_t id) {
    lock_guard guard(registry);
    auto it = live.find(id);
    return it == live.end() ? nullptr : it->second;
}

// One owner for plugin state. Rendering and timer callbacks never enter Dart.
// No polling when idle. No registry or queue lock while calling a plugin.
struct Session : enable_shared_from_this<Session> {
    int64_t id = 0;
    OchaSink sink;
    unique_ptr<Engine> engine;
    unsigned events = 0;
    mutex gate;
    condition_variable wake;
    deque<Command> queue;
    enum class Phase { Active, Passive, Stopping };
    Phase phase = Phase::Active;
    bool driving = false, paused = false;
    int frameFlags = 0;
    Time nextFrame = Time::max(), alarm = Time::max(), lastFrame;
    shared_ptr<void> surface;

    explicit Session(OchaSink callback) : sink(callback) {}

    bool submit(Command &&cmd) {
        {
            lock_guard guard(gate);
            if (phase == Phase::Stopping) return false;
            const bool stop = cmd.type == OCHA_STOP;
            if (phase == Phase::Passive) {
                if (!stop) return false;
                // A launcher has no loop. Retain its instance until the player closes.
                thread([self = shared_from_this()] { self->finish(); }).detach();
                phase = Phase::Stopping;
                return true;
            }
            queue.push_back(std::move(cmd));
            if (stop) phase = Phase::Stopping;
        }
        wake.notify_one();
        return true;
    }

    void fail(int delivery, const char *message) const {
        const auto n = strlen(message);
        auto *bytes = static_cast<uint8_t *>(malloc(n));
        if (bytes) memcpy(bytes, message, n);
        sink(id, delivery, -1, 0, bytes, bytes ? n : 0);
    }

    void finish(const char *error = nullptr) {
        string stopError;
        if (engine) {
            OchaEvent stop{};
            stop.type = OCHA_STOP;
            try {
                engine->dispatch(stop);
            } catch (const exception &e) {
                // Release the session before reporting a failure. An open error takes precedence.
                if (!error) stopError = e.what();
            } catch (...) {
                if (!error) stopError = "插件停止失败";
            }
            engine.reset();
            surface.reset();
        }
        {
            lock_guard guard(registry);
            live.erase(id);
        }
        if (error) fail(Closed, error);
        else if (!stopError.empty()) fail(Closed, stopError.c_str());
        else sink(id, Closed, 0, 0, nullptr, 0);
    }

    void schedule(bool resetAlarm) {
        if (!(events & ClockEvents)) return;
        if (!driving || paused) {
            nextFrame = alarm = Time::max();
            return;
        }
        const bool animate = (frameFlags & Animating) && (events & FrameEvent);
        const int delay = frameFlags >> TimerShift;
        if (!animate) nextFrame = Time::max();
        if (!delay) alarm = Time::max();
        const bool startFrames = animate && nextFrame == Time::max();
        const bool startAlarm = delay && (resetAlarm || alarm == Time::max());
        if (!startFrames && !startAlarm) return;
        const auto now = Clock::now();
        if (startFrames) {
            lastFrame = now;
            nextFrame = now + 16ms;
        }
        if (startAlarm) alarm = now + chrono::milliseconds(delay);
    }

    void render(int delivery, float dt, bool resetAlarm) {
        FrameBuffer out;
        const int previous = frameFlags;
        frameFlags = engine->framePacket(out, dt);
        const int changed = previous ^ frameFlags;
        schedule(resetAlarm || (changed >> TimerShift));

        // Animation and timer state are local to the renderer. Flutter needs
        // only changed overlays, notices, panels and modal/back navigation.
        if (delivery == Update && !out.length && !(changed & Modal)) return;
        int visible = frameFlags & 0xff;
        if (delivery == Update) visible &= ~Animating;
        const auto length = out.length;
        sink(id, delivery, visible, events, out.release(), length);
    }

    bool dispatch(const Command &c) {
        OchaEvent e{};
        e.type = c.type;
        switch (c.type) {
        case OCHA_INPUT:
            if (!c.action) return engine->dispatchInput(c.code, c.phase, c.x, c.y, c.device);
            if (!c.phase) return false;
            return engine->dispatchControl(c.action, c.phase, c.value, c.revision, c.device);
        case OCHA_CONFIG:
            if (c.phase) return false;
            return engine->dispatchControl(c.action, 0, c.value, c.revision, c.device);
        case OCHA_BACK:
            if (c.device != OCHA_DEV_SYSTEM || c.phase != OCHA_PHASE_UP) return false;
            e.code = "Back";
            e.action = engine->resolveAction(e.code, c.device);
            if (e.action != OCHA_ACT_NONE && e.action != OCHA_ACT_BACK) e.type = OCHA_INPUT;
            break;
        case OCHA_TOUCH: case OCHA_DOWN: case OCHA_CANCEL:
        case OCHA_TIMER: case OCHA_PAUSE: case OCHA_RESUME: break;
        default: throw runtime_error("无效的运行事件");
        }
        e.phase = c.phase;
        e.device = c.device;
        e.width = static_cast<float>(OCHA_LOGICAL_WIDTH);
        e.height = static_cast<float>(OCHA_LOGICAL_HEIGHT);
        e.x = c.x * static_cast<float>(OCHA_LOGICAL_WIDTH);
        e.y = c.y * static_cast<float>(OCHA_LOGICAL_HEIGHT);
        return engine->dispatch(e);
    }

    void setSurface(const Command &c) {
        const auto w = static_cast<unsigned>(c.x), h = static_cast<unsigned>(c.y);
        const bool resized = c.window && (engine->viewWidth() != w || engine->viewHeight() != h);
        if (surface.get() != c.window.get() || resized) {
            // Retain the old window until the renderer has released it.
            auto previous = exchange(surface, c.window);
            try { engine->setSurface(surface.get(), w, h); }
            catch (const exception &e) { fail(Update, e.what()); }
        }
        if (c.detached) c.detached->set_value();
    }

    void process(const Command &c) {
        if (c.type == OCHA_SURFACE) return setSurface(c);
        if (c.request != Request) driving = true;
        if (c.type == StartClock) return schedule(true);

        const int delivery = c.request == Post ? Update : Response;
        if (c.type == OCHA_FRAME) return render(delivery, c.x, false);
        if (c.type == OCHA_PAUSE || c.type == OCHA_RESUME) {
            paused = c.type == OCHA_PAUSE;
            if (c.request == Post && !(events & (1u << c.type))) return schedule(true);
        }
        if (dispatch(c)) return render(delivery, 0.f, true);
        if (delivery == Response) sink(id, Response, Stale, 0, nullptr, 0);
    }

    void tick() {
        const auto now = Clock::now();
        if (alarm <= now) {
            OchaEvent timer{};
            timer.type = OCHA_TIMER;
            timer.width = static_cast<float>(engine->viewWidth());
            timer.height = static_cast<float>(engine->viewHeight());
            engine->dispatch(timer);
            return render(Update, 0.f, true);
        }
        const float dt = chrono::duration<float>(now - lastFrame).count();
        lastFrame = now;
        nextFrame = now + 16ms;
        render(Update, dt, false);
    }

    bool waitForCommand(unique_lock<mutex> &lock) {
        const auto ready = [&] { return !queue.empty(); };
        const auto deadline = min(nextFrame, alarm);
        if (deadline != Time::max()) return wake.wait_until(lock, deadline, ready);
        wake.wait(lock, ready);
        return true;
    }

    void loop() {
        for (;;) {
            unique_lock lock(gate);
            if (!waitForCommand(lock)) {
                lock.unlock();
                try { tick(); }
                catch (const exception &e) {
                    nextFrame = alarm = Time::max();
                    fail(Update, e.what());
                }
                continue;
            }
            auto cmd = std::move(queue.front());
            queue.pop_front();
            if (cmd.type == OCHA_STOP) return;
            lock.unlock();
            try { process(cmd); }
            catch (const exception &e) { fail(cmd.request == Post ? Update : Response, e.what()); }
        }
    }

    void run(const string &code, const string &root, const string &active) {
        try {
            auto opened = make_unique<Engine>(code, &active);
            opened->open(root);
            engine = std::move(opened);
            events = engine->eventMask();
            render(Opened, 0.f, false);
            if (!(events & ~(1u << OCHA_START))) {
                lock_guard guard(gate);
                if (queue.empty()) {
                    phase = Phase::Passive;
                    return;
                }
            }
            loop();
            finish();
        } catch (const exception &e) {
            finish(e.what());
        }
    }
};

// All catalog and import queries use the explicit selection verified by Dart.
void query(string_view op, const string &code, const string &root, const string &active,
           FrameBuffer &out) {
    if (op == "inspect") return writeTlv(out, TlvText, Engine::inspectPlugin(root));
    if (op != "catalog_selected" && op != "index_selected" && op != "formats" && op != "configs")
        throw runtime_error("未知控制指令 " + string(op));
    Engine engine(code, &active);
    if (op == "formats") return engine.writeFormatsTlv(out);
    if (op == "configs") return engine.writeConfigsTlv(out);
    writeTlv(out, TlvText, op == "catalog_selected" ? engine.catalog() : engine.analyze(root, false));
}
} // namespace

namespace ocha {
void setSessionSurface(int64_t id, shared_ptr<void> window, unsigned width, unsigned height) {
    auto session = lookup(id);
    if (!session) return;
    Command c;
    c.type = OCHA_SURFACE;
    if (window) {
        c.window = std::move(window);
        c.x = static_cast<float>(width);
        c.y = static_cast<float>(height);
        session->submit(std::move(c));
    } else {
        // The platform may destroy the surface as soon as cleanup returns.
        c.detached = make_shared<promise<void>>();
        auto completed = c.detached->get_future();
        if (session->submit(std::move(c))) completed.wait();
    }
}
} // namespace ocha

int64_t ocha_start(const char *code, const char *root, const char *active, OchaSink sink) {
    if (!sink || !root) return 0;
    try {
        auto session = make_shared<Session>(sink);
        lock_guard guard(registry);
        const auto id = session->id = ++sequence;
        live.emplace(id, session);
        try {
            thread(&Session::run, session, string(code ? code : ""), string(root),
                   string(active ? active : "")).detach();
        } catch (...) {
            live.erase(id);
            return 0;
        }
        return id;
    } catch (...) { return 0; }
}

int ocha_submit(int64_t id, int type, int phase, int device, int action, int value,
                unsigned revision, const char *code, float x, float y, int request) {
    if (type == OCHA_SURFACE) return -1;
    try {
        auto s = lookup(id);
        if (!s) return -1;
        Command c{type, phase, device, action, value, revision, code ? code : "", x, y, request};
        return s->submit(std::move(c)) ? 0 : -1;
    } catch (...) { return -1; }
}

// Synchronous cold-path queries return a single binary TLV record.
uint8_t *ocha_call(const char *op, const char *code, const char *root, const char *active,
                   size_t *out_len) {
    try {
        FrameBuffer out;
        try {
            query(op ? op : "", code ? code : "", root ? root : "", active ? active : "", out);
        } catch (const exception &e) {
            out.length = 0;
            writeTlv(out, TlvError, e.what());
        }
        if (out_len) *out_len = out.length;
        return out.release();
    } catch (...) {
        if (out_len) *out_len = 0;
        return nullptr;
    }
}

void ocha_release(void *p) { std::free(p); }
