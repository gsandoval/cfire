#pragma once
// runtime/core/net/poller.hpp — Thin C++23 Wrapper for non-blocking I/O Poller (libcfire_net_tcp.a)

#include "../../abi/cfire_net_tcp_abi.h"

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace cfire::net::detail {

enum class Io : std::uint8_t { Ok = 0, WantRead = 1, WantWrite = 2, Eof = 3, Error = 4 };

struct PollEvent {
    std::uint64_t token = 0;
    bool readable = false;
    bool writable = false;
};

// Non-blocking I/O readiness multiplexer backed by kqueue/epoll/WSAPoll/poll + wake() in libcfire_net_tcp.a.
class Poller {
public:
    Poller() noexcept : handle_(cfire_poller_create()) {}
    ~Poller() { reset(); }

    Poller(const Poller&) = delete;
    auto operator=(const Poller&) -> Poller& = delete;
    Poller(Poller&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(Poller&& o) noexcept -> Poller& {
        if (this != &o) {
            reset();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto valid() const noexcept -> bool { return cfire_poller_valid(handle_) != 0; }

    void add(int fd, std::uint64_t token, bool want_write = false) {
        cfire_poller_add(handle_, fd, token, want_write ? 1 : 0);
    }

    void modify(int fd, std::uint64_t token, bool want_write) {
        cfire_poller_modify(handle_, fd, token, want_write ? 1 : 0);
    }

    void remove(int fd) {
        cfire_poller_remove(handle_, fd);
    }

    [[nodiscard]] auto wait(int timeout_ms) -> std::span<const PollEvent> {
        std::size_t n = 0;
        const cfire_poll_event* ptr = cfire_poller_wait(handle_, timeout_ms, &n);
        if (!ptr || n == 0) return {};
        // PollEvent and cfire_poll_event might differ in bool vs int layout, so copy into thread-safe member vector
        out_.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            out_[i] = PollEvent{ptr[i].token, ptr[i].readable != 0, ptr[i].writable != 0};
        }
        return out_;
    }

    void wake() noexcept {
        cfire_poller_wake(handle_);
    }

private:
    void reset() noexcept {
        if (handle_) {
            cfire_poller_destroy(std::exchange(handle_, nullptr));
        }
    }

    cfire_poller_t handle_{nullptr};
    std::vector<PollEvent> out_{};
};

} // namespace cfire::net::detail
