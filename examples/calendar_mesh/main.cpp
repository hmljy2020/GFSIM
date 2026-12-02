#include "CalendarBench.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
unsigned count(std::uint32_t v) { return __builtin_popcount(v); }

void checkRoute(unsigned source, unsigned route)
{
    unsigned members = 0, vertices = 0, edges = 0;
    std::array<unsigned, 9> adjacent{};
    for (unsigned n = 0; n < 9; ++n) {
        const unsigned pair = (route >> (2 * n)) & 3u;
        if (pair == 1) throw std::invalid_argument("L requires P");
        if (!pair) continue;
        members |= 1u << n;
        ++vertices;
        for (unsigned p = 0; p < n; ++p) {
            if (!(members & (1u << p))) continue;
            if (std::abs(int(n / 3) - int(p / 3)) + std::abs(int(n % 3) - int(p % 3)) != 1) continue;
            adjacent[n] |= 1u << p;
            adjacent[p] |= 1u << n;
            ++edges;
        }
    }
    unsigned seen = 1u << source;
    for (unsigned pass = 0; pass < 9; ++pass)
        for (unsigned n = 0; n < 9; ++n)
            if (seen & (1u << n)) seen |= adjacent[n];
    if (seen != members || edges + 1 != vertices)
        throw std::invalid_argument("P must induce a tree containing the source");
}

std::vector<CalendarInput> readTraffic(const std::string& path, unsigned cycles)
{
    std::ifstream file(path);
    if (!file) throw std::invalid_argument("cannot open traffic: " + path);
    std::vector<CalendarInput> rows(cycles);
    std::string line;
    while (std::getline(file, line)) {
        line = line.substr(0, line.find('#'));
        std::istringstream fields(line);
        fields >> std::ws;
        if (fields.eof()) continue;
        unsigned tick, node, opcode, route;
        std::string extra;
        if (!(fields >> tick >> node >> opcode >> std::hex >> route) || fields >> extra ||
            tick >= cycles || node >= 9 || !opcode || opcode >= 7 || route >= (1u << 18))
            throw std::invalid_argument("invalid traffic row: " + line);
        checkRoute(node, route);
        auto& row = rows[tick];
        if (row.offers & (1u << node)) throw std::invalid_argument("duplicate injection");
        row.offers |= 1u << node;
        row.headers[node] = (opcode << 18) | route;
    }
    return rows;
}

struct Run {
    gfsim::SimSystem sim;
    std::shared_ptr<CalendarBench> bench;
    explicit Run(const std::vector<CalendarInput>& rows)
    {
        sim.GetLogger().SetLevel(gfsim::LogLevel::Off);
        sim.SetDeadlockThreshold(300); // Epoch is at most 256 cycles, including idle slots.
        bench = std::make_shared<CalendarBench>(&sim, rows);
        sim.AddModule(bench);
        sim.Build();
    }
};

double measure(Run& run, unsigned cycles, unsigned epochs)
{
    std::uint64_t injected = 0, hops = 0, delivered = 0;
    const auto start = std::chrono::steady_clock::now();
    for (unsigned e = 0; e < epochs; ++e) {
        run.sim.Reset();
        for (unsigned t = 0; t < cycles; ++t) {
            run.sim.Step();
            const auto s = run.bench->Sample();
            GFSIM_ASSERT(s.cycle == t && !s.faults);
            injected += count(s.injected);
            hops += count(s.sent);
            delivered += count(s.delivered);
        }
        GFSIM_ASSERT(run.sim.NeedTerminate());
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    GFSIM_ASSERT(injected == 3ull * epochs && hops == 10ull * epochs && delivered == 9ull * epochs);
    return seconds;
}

void benchmark(const std::string& traffic)
{
    const auto shortRows = readTraffic(traffic, 17), longRows = readTraffic(traffic, 256);
    Run shortRun(shortRows), longRun(longRows);
    Run* runs[] = {&shortRun, &longRun};
    const unsigned lengths[] = {17, 256};
    unsigned epochs[2];
    for (unsigned i = 0; i < 2; ++i) {
        unsigned n = 4;
        double seconds;
        do { seconds = measure(*runs[i], lengths[i], n); if (seconds < 0.08) n *= 2; }
        while (seconds < 0.08);
        epochs[i] = std::max(1u, unsigned(0.8 * n / seconds));
    }
    std::cout << "trial,cycles_per_epoch,epochs,seconds,cycles_per_second,injected_flits_per_second,flit_hops_per_second\n";
    for (unsigned trial = 0; trial < 7; ++trial) {
        for (unsigned order = 0; order < 2; ++order) {
            const unsigned i = (trial + order) % 2;
            const double seconds = measure(*runs[i], lengths[i], epochs[i]);
            const double rate = epochs[i] / seconds;
            std::cout << std::fixed << std::setprecision(6) << trial + 1 << ',' << lengths[i] << ','
                      << epochs[i] << ',' << seconds << ',' << rate * lengths[i] << ','
                      << rate * 3 << ',' << rate * 10 << '\n';
        }
    }
}

void selfTest(const std::string& traffic)
{
    const auto rows = readTraffic(traffic, 256);
    Run run(rows);
    std::ostringstream log, report;
    run.sim.GetLogger().SetOutput(log);
    run.sim.GetLogger().SetLevel(gfsim::LogLevel::Debug);
    run.sim.GetReporter().SetOutput(report);
    GFSIM_ASSERT(run.bench->Mesh()->Objects().size() == 34);
    GFSIM_ASSERT(run.bench->Mesh()->Submodules().size() == 10);
    GFSIM_ASSERT(run.bench->Mesh()->gfir_get_calendar()->Objects().empty());
    std::vector<std::array<std::uint32_t, 6>> first;
    for (unsigned round = 0; round < 2; ++round) {
        run.sim.Reset();
        for (unsigned t = 0; t < rows.size(); ++t) {
            run.sim.Step();
            const auto s = run.bench->Sample();
            GFSIM_ASSERT(s.cycle == t && !s.faults);
            const std::array<std::uint32_t, 6> signature{{s.cycle, s.injected, s.sent, s.readable, s.delivered, s.faults}};
            if (!round) first.push_back(signature);
            else GFSIM_ASSERT(first[t] == signature);
        }
        GFSIM_ASSERT(run.sim.NeedTerminate() && !run.sim.IsDeadlocked());
        GFSIM_ASSERT(run.bench->StimuliSent() == 3 && run.bench->OutputsChecked() == 3);
        GFSIM_ASSERT(run.bench->Mesh()->gfir_get_calendar()->Time() == 255);
    }
    run.sim.ReportStat();
    GFSIM_ASSERT(log.str().find("progress event") != std::string::npos);
    GFSIM_ASSERT(report.str().find("cycles since Reset") != std::string::npos);
    run.sim.Reset();
    run.sim.SetDeadlockThreshold(1);
    bool deadlocked = false;
    try { run.sim.Step(); } catch (const gfsim::DeadlockError&) { deadlocked = true; }
    GFSIM_ASSERT(deadlocked && run.sim.IsDeadlocked());
}
} // namespace

int main(int argc, char** argv)
{
    try {
        if (argc == 3 && std::string(argv[1]) == "--self-test") {
            selfTest(argv[2]); return 0;
        }
        if (argc == 3 && std::string(argv[1]) == "--benchmark") {
            benchmark(argv[2]); return 0;
        }
        if (argc < 2 || argc > 5) throw std::invalid_argument("usage: calendar-mesh traffic.tsv [cycles=21] [dot-path] [queue-trace-path]\n       calendar-mesh --benchmark traffic.tsv");
        unsigned cycles = 21;
        if (argc >= 3) {
            std::istringstream input(argv[2]);
            std::string extra;
            if (!(input >> cycles) || input >> extra || !cycles || cycles > 256)
                throw std::invalid_argument("cycles must be 1..256");
        }
        const auto rows = readTraffic(argv[1], cycles);
        Run run(rows);
        if (argc >= 4) run.sim.SaveDot(argv[3]);
        std::ofstream trace;
        if (argc == 5) {
            trace.open(argv[4]);
            if (!trace) throw std::invalid_argument("cannot open queue trace");
            run.sim.EnableTrace(trace);
        }
        std::cout << "cycle,injected,sent,readable,delivered,faults\n";
        int status = 0;
        for (unsigned t = 0; t < cycles; ++t) {
            run.sim.Step();
            const auto s = run.bench->Sample();
            GFSIM_ASSERT(s.cycle == t);
            std::cout << s.cycle << ',' << s.injected << ',' << s.sent << ',' << s.readable << ',' << s.delivered << ',' << s.faults << '\n';
            if (s.faults) { status = 2; break; }
            GFSIM_ASSERT(s.injected == rows[t].offers) << "injection outside reservation";
        }
        GFSIM_ASSERT(run.sim.NeedTerminate());
        if (argc == 5) run.sim.DisableTrace();
        return status;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
