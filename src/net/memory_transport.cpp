#include "net/memory_transport.h"

#include <deque>

namespace net {
namespace {

struct Shared {
    std::deque<std::vector<uint8_t>> rel[2], dgram[2];  // [i] = what end i receives
    bool open = true, hosted = false, joined = false;
    MemoryOptions opt;
    uint32_t rng;
};

class Memory : public Transport {
public:
    Memory(std::shared_ptr<Shared> s, int side) : s_(std::move(s)), side_(side) {}
    ~Memory() override { Close(); }
    bool Host() override { return Start(true); }
    bool Join(const std::string&) override { return Start(false); }
    Status Poll() override {
        if (!started_) return Status::Idle;
        if (!s_->open) return Status::Failed;
        return s_->hosted && s_->joined ? Status::Ready : Status::Pending;
    }
    bool SendReliable(const std::vector<uint8_t>& m) override {
        if (!s_->open) return false;
        s_->rel[1 - side_].push_back(m);
        return true;
    }
    int RecvReliable(std::vector<uint8_t>& m) override {
        auto& q = s_->rel[side_];
        if (!q.empty()) { m = std::move(q.front()); q.pop_front(); return 1; }
        return s_->open ? 0 : -1;
    }
    bool SendDatagram(const uint8_t* d, size_t n) override {
        if (!s_->open) return false;
        s_->rng = s_->rng * 1664525u + 1013904223u;
        if (static_cast<int>((s_->rng >> 16) % 100) < s_->opt.dropPercent) return true;  // lost on the way
        s_->dgram[1 - side_].emplace_back(d, d + n);
        return true;
    }
    int RecvDatagram(uint8_t* b, size_t cap) override {
        auto& q = s_->dgram[side_];
        if (q.empty()) return s_->open ? 0 : -1;
        const size_t n = q.front().size() < cap ? q.front().size() : cap;
        for (size_t i = 0; i < n; ++i) b[i] = q.front()[i];
        q.pop_front();
        return static_cast<int>(n);
    }
    void Close() override {
        if (started_) s_->open = false;  // the peer's receives now return -1 once its queues are empty
    }

private:
    bool Start(bool host) {
        started_ = true;
        (host ? s_->hosted : s_->joined) = true;
        return true;
    }
    std::shared_ptr<Shared> s_;
    int side_;
    bool started_ = false;
};

}  // namespace

std::pair<std::unique_ptr<Transport>, std::unique_ptr<Transport>> MakeMemoryPair(const MemoryOptions& o) {
    auto s = std::make_shared<Shared>();
    s->opt = o;
    s->rng = o.seed;
    return {std::unique_ptr<Transport>(new Memory(s, 0)), std::unique_ptr<Transport>(new Memory(s, 1))};
}

}  // namespace net
