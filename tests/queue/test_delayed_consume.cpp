#include <functional>
#include <memory>
#include <vector>
#include "SimQueue.h"

using namespace gfsim;

namespace {
struct Packet {
    Packet(int v, RID r) : value(v), rid(r) {}
    const int value;
    RID rid;
};

template <typename Exception = AssertionError, typename F>
void Reject(F action)
{
    bool rejected = false;
    try { action(); } catch (const Exception&) { rejected = true; }
    GFSIM_ASSERT(rejected) << "expected failure before mutation";
}

void WorkDoesNotAdvance()
{
    SimQueue<int> q("phase_contract");
    SimObj& object = q; // Exercise the same virtual dispatch as the framework.
    q.InitMaxSize(2);
    q.Setlatency(2);
    q.Write(10);
    object.Work();
    GFSIM_ASSERT(q.Empty() && q.SizeW() == 1 && q.GetRawDelayCycle().front() == 2);
    object.Xfer();
    object.Work();
    GFSIM_ASSERT(q.Empty() && q.GetRawDelayCycle().front() == 1);
    object.Xfer();
    GFSIM_ASSERT(q.Size() == 1 && q.Front() == 10);

    q.Pop();
    q.Write(20);
    object.Work();
    GFSIM_ASSERT(q.Front() == 10 && q.Size() == 1 && q.SizeW() == 1 && q.Full());
    GFSIM_ASSERT(q.GetRawDelayCycle().front() == 2);
    Reject([&] { q.Pop(); }); // Work must not clear the pending request.
    object.Xfer();
    GFSIM_ASSERT(q.Empty() && !q.Full() && q.GetRawDelayCycle().front() == 1);
    object.Work();
    GFSIM_ASSERT(q.Empty() && q.GetRawDelayCycle().front() == 1);
    object.Xfer();
    GFSIM_ASSERT(q.Size() == 1 && q.Front() == 20 && q.SizeW() == 0);
}

void EmptyAdvancement()
{
    SimQueue<int> q("empty_boundary");
    q.InitMaxSize(1);
    q.Xfer();
    GFSIM_ASSERT(q.WRBothEmpty() && !q.Full());
    q.Write(7);
    // Exclusive maintenance removes data but leaves a spent write budget.
    q.GetRawWriteData().clear();
    q.GetRawDelayCycle().clear();
    GFSIM_ASSERT(q.Full());
    q.setStall();
    q.Xfer();
    GFSIM_ASSERT(q.WRBothEmpty() && !q.Full() && q.getStall());
    q.GetRawDelayCycle().push_back(3);
    q.Xfer(); // Stall still suppresses advancement/metadata validation.
    GFSIM_ASSERT(q.GetRawDelayCycle().front() == 3);
    q.unsetStall();
    Reject([&] { q.Xfer(); }); // Empty fast path must retain this invariant.
    q.Reset();
    q.Write(9);
    q.Xfer();
    q.Pop();
    q.GetRawReadData().clear();
    Reject([&] { q.Xfer(); }); // A pending pop cannot take the empty fast path.
    q.Reset();
    q.Xfer();
    GFSIM_ASSERT(q.WRBothEmpty() && !q.Full());
}

void VisibleFront()
{
    SimQueue<int> q("visible");
    q.Write(10);
    q.Write(20);
    q.Xfer();
    const int& front = q.Front();
    q.Pop();
    GFSIM_ASSERT(!q.Empty() && q.Size() == 2 && q.Front() == 10 && q.Peek() == 10);
    GFSIM_ASSERT(&q.Front() == &front && front == 10);
    q.Xfer();
    GFSIM_ASSERT(q.Size() == 1 && q.Front() == 20);
    GFSIM_ASSERT(q.Read() == 20 && !q.Empty() && q.Front() == 20);
    q.Xfer();
    GFSIM_ASSERT(q.Empty());
    q.Xfer();
    GFSIM_ASSERT(q.Empty()) << "consumption commits exactly once";

    SimQueue<Packet> packets("handles");
    auto a = std::make_shared<Packet>(1, RID(1, false));
    auto b = std::make_shared<Packet>(2, RID(2, false));
    packets.Write(a);
    packets.Write(b);
    packets.Xfer();
    const auto& handle = packets.Front();
    const auto& payload = packets.Peek();
    const auto result = packets.Read();
    GFSIM_ASSERT(result == a && handle == a && packets.Front() == a);
    GFSIM_ASSERT(&payload == a.get() && payload.value == 1 && packets.Size() == 2);
    packets.Xfer();
    GFSIM_ASSERT(packets.Front() == b && result == a && result->value == 1);
}

void InvalidConsumption()
{
    // All four Pop/Read combinations, with one and multiple visible entries.
    for (unsigned count : {1u, 2u}) {
        for (bool firstRead : {false, true}) {
            for (bool secondRead : {false, true}) {
                SimQueue<Packet> q("duplicate");
                auto a = std::make_shared<Packet>(1, RID(1, false));
                auto b = std::make_shared<Packet>(2, RID(2, false));
                Reject([&] { q.Pop(); });
                Reject([&] { q.Read(); });
                q.Write(a);
                if (count == 2) q.Write(b);
                q.Xfer();
                if (firstRead) GFSIM_ASSERT(q.Read() == a);
                else q.Pop();
                Reject([&] { if (secondRead) q.Read(); else q.Pop(); });
                GFSIM_ASSERT(q.Size() == count && q.Front() == a && q.Peek().value == 1);
                q.Xfer();
                GFSIM_ASSERT(q.Size() == count - 1);
                if (count == 2) {
                    GFSIM_ASSERT(q.Read() == b);
                    q.Xfer();
                }
                GFSIM_ASSERT(q.Empty());
            }
        }
    }
}

void AdmissionLatencyAndStall()
{
    for (unsigned latency : {0u, 1u, 3u}) {
        SimQueue<int> q("latency");
        q.InitMaxSize(2);
        q.Setlatency(0);
        q.Write(1);
        q.Xfer();
        q.Setlatency(latency);
        q.Write(2);
        q.Pop();
        GFSIM_ASSERT(q.Front() == 1 && q.Size() == 1 && q.SizeW() == 1 && q.Full());
        Reject([&] { q.Write(3); });
        q.setStall();
        q.Xfer();
        GFSIM_ASSERT(q.Empty() && q.SizeW() == 1 && !q.Full());
        GFSIM_ASSERT(q.GetRawDelayCycle().front() == latency);
        q.Xfer();
        GFSIM_ASSERT(q.Empty() && q.GetRawDelayCycle().front() == latency);
        q.unsetStall();
        const unsigned boundaries = latency == 0 ? 1 : latency;
        for (unsigned i = 1; i <= boundaries; ++i) {
            q.Xfer();
            GFSIM_ASSERT(q.Size() == (i == boundaries ? 1u : 0u));
            if (i < boundaries) GFSIM_ASSERT(q.GetRawDelayCycle().front() == latency - i);
        }
        GFSIM_ASSERT(q.Read() == 2);
        q.Xfer();
        q.Xfer();
        GFSIM_ASSERT(q.WRBothEmpty());
    }
    SimQueue<int> full("full");
    full.InitMaxSize(1);
    full.Write(1);
    full.Xfer();
    full.Pop();
    GFSIM_ASSERT(full.Full() && !full.Empty());
    Reject([&] { full.Write(2); });
    full.Xfer();
    GFSIM_ASSERT(full.Empty() && !full.Full());
    full.Write(2);
    full.Xfer();
    GFSIM_ASSERT(full.Read() == 2);

    // A replacement staged before or after consumption sees the same budget.
    for (bool popFirst : {false, true}) {
        SimQueue<int> q("simultaneous");
        q.InitMaxSize(2);
        q.Write(1);
        q.Xfer();
        if (popFirst) q.Pop();
        q.Write(2);
        if (!popFirst) q.Pop();
        GFSIM_ASSERT(q.Front() == 1 && q.Full());
        q.Xfer();
        GFSIM_ASSERT(q.Size() == 1 && q.Front() == 2 && !q.Full());
    }
}

void ResetPending()
{
    SimQueue<int> q("reset");
    q.InitMaxSize(2);
    q.Setlatency(0);
    q.Write(1);
    q.Xfer();
    q.Read();
    q.Write(2);
    q.setStall();
    q.Reset();
    GFSIM_ASSERT(q.WRBothEmpty() && !q.getStall() && !q.Full(1));
    q.Write(3);
    q.Xfer();
    GFSIM_ASSERT(q.Front() == 3 && q.Size() == 1);
    q.Pop();
    q.Xfer();
    GFSIM_ASSERT(q.Empty());
}

void MaintenanceFlush()
{
    SimQueue<Packet> q("flush");
    q.InitMaxSize(5);
    q.SetTraceFormatter([](const Packet& p) { return std::to_string(p.value); });
    const RID target(1, false), other(2, false);
    auto a = std::make_shared<Packet>(1, target);
    auto b = std::make_shared<Packet>(2, other);
    q.Write(a);
    q.Write(b);
    q.Xfer();
    q.Setlatency(3);
    q.Write(a);
    q.Setlatency(2);
    q.Write(b);
    q.Pop();
    const auto before = q.Snapshot();
    unsigned calls = 0;
    Reject([&] { q.FlushIf([&](const std::shared_ptr<Packet>&) { ++calls; return true; }); });
    Reject([&] { q.FlushIf(target); });
    Reject([&] { q.FlushIf(target, [&](const RID&, const RID&) { ++calls; return true; }); });
    Reject<std::invalid_argument>([&] { q.FlushIf(RID()); });
    Reject<std::invalid_argument>([&] { q.FlushIf(RID(), [](const RID&, const RID&) { return true; }); });
    const auto after = q.Snapshot();
    GFSIM_ASSERT(calls == 0 && before.visible == after.visible && before.staged == after.staged);
    GFSIM_ASSERT(before.delays == after.delays && q.Front() == a && q.Size() == 2);
    q.Xfer(); // consumes a; staged delays become [2, 1]
    GFSIM_ASSERT(q.FlushIf(target) == 1);
    GFSIM_ASSERT(q.Front() == b && q.SizeW() == 1 && q.GetRawDelayCycle().front() == 1);
    q.Xfer();
    GFSIM_ASSERT(q.Size() == 2 && q.SizeW() == 0 && q.GetRawDelayCycle().empty());
    GFSIM_ASSERT(q.FlushIf(other) == 2 && q.Empty());
}
} // namespace

int main()
{
    WorkDoesNotAdvance();
    EmptyAdvancement();
    VisibleFront();
    InvalidConsumption();
    AdmissionLatencyAndStall();
    ResetPending();
    MaintenanceFlush();
}
