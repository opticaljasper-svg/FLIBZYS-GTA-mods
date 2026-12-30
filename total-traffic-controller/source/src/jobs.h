// Work that waits for the game without holding up the rest: coroutines, all on the script's thread, continued by its loop.
#pragma once
#include <coroutine>
#include <cstdint>
#include <exception>
#include <utility>

namespace vt {

struct Job;
inline Job* g_job = nullptr;  // the one going on now

template <typename T>
struct Task {
    struct promise_type {
        T value{};
        std::coroutine_handle<> caller;
        Task get_return_object() { return Task{std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() noexcept { return {}; }
        struct Back {
            bool await_ready() noexcept { return false; }
            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept { return h.promise().caller ? h.promise().caller : std::noop_coroutine(); }
            void await_resume() noexcept {}
        };
        Back final_suspend() noexcept { return {}; }
        void return_value(T v) { value = std::move(v); }
        [[noreturn]] void unhandled_exception() { std::terminate(); }  // nothing in the mod throws
    };
    std::coroutine_handle<promise_type> h;
    Task() = default;
    explicit Task(std::coroutine_handle<promise_type> handle) : h(handle) {}
    Task(Task&& o) noexcept : h(std::exchange(o.h, nullptr)) {}
    Task& operator=(Task&& o) noexcept {
        std::swap(h, o.h);
        return *this;
    }
    Task(const Task&) = delete;
    ~Task() { if (h) h.destroy(); }
    bool await_ready() const noexcept { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> caller) noexcept { return h.promise().caller = caller, h; }
    T await_resume() { return std::move(h.promise().value); }
};

struct Job {
    Task<bool> task;
    std::coroutine_handle<> at;  // where it goes on
    uint64_t due = 0;
    bool making = false;         // more than looking for a place: it is to be finished soon
    bool running() const { return static_cast<bool>(task.h); }
    void start(Task<bool> what) { task = std::move(what), at = task.h, due = 0, making = false; }
    void stop() { task = {}, at = nullptr, making = false; }
    void go() {
        g_job = this;
        std::exchange(at, nullptr).resume();
        g_job = nullptr;
        if (task.h.done()) stop();
    }
};

}  // namespace vt
