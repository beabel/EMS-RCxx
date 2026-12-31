// Zeitprogramme im Hintergrund laden und speichern, gegen ein simuliertes Gateway
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "MockEmsEspRestServer.h"
#include "app/program_service.h"

using namespace app;
using Load = ProgramState::Load;
using Save = ProgramState::Save;
using Kind = ProgramId::Kind;

namespace {

/// Regler mit einem Programm: ganze Woche als JSON oder nur Punkt für Punkt
class Regulator : public MockEmsEspRestServer {
  public:
    bool        list = false;
    std::string points[42];
    int         writes    = 0; ///< seit der letzten Pause
    int         allowance = 1000; ///< danach lehnt das Gateway ab
    std::string boilerMode;     ///< Zirkulation als JSON, leer: nicht gemeldet
    std::string thermostatMode;
    int         missingDays = 0; ///< so oft ist die Woche nach einem Neustart unvollständig

    int open(const core::HttpRequest & request) override {
        const std::string path = request.path;
        if (path == "/api/thermostat/values") {
            entityLists["thermostat/values"] = list ? R"({"hc1":{"switchtime1":"00 mo 05:00 on","switchtime2":"00 mo 06:00 on"},"dhw":{}})"
                                                    : std::string() + R"({"hc1":{"switchtime":"mo 05:00 comfort"},"hc3":{"switchtime":"mo 05:00 comfort"},"dhw":{"switchtime":"mo 05:00 on","circswitchtime":"mo not_set")" + (thermostatMode.empty() ? "" : ",\"circmode\":" + thermostatMode) + "}}";
        }
        if (path == "/api/boiler/values" && !boilerMode.empty()) {
            entityLists["boiler/values"] = "{\"dhw\":{\"circmode\":" + boilerMode + "}}";
        }
        if (path.find("switchprogram") != std::string::npos && !list) {
            entityLists[path.substr(5)] = week(missingDays-- <= 0);
        }
        const bool post = request.method == core::HttpMethod::Post;
        if (post && writes >= allowance) {
            received.push_back({true, path, request.body});
            return 429;
        }
        const int status = MockEmsEspRestServer::open(request);
        if (post && status == 200 && path.find("switchtime") != std::string::npos) {
            writes++;
            std::string & value = values[path.substr(5)];
            const int     day   = list ? 0 : dayOf(value);
            const int     index = list ? std::stoi(value.substr(0, 2)) : day * 6 + (value.size() > 3 ? value[3] - '0' : 0);
            if (value.size() > (list ? 3 : 5)) {
                points[index] = value.substr(list ? 3 : 5);
            }
            value = value.substr(0, 2) + " " + (points[index].empty() ? "not_set" : points[index]);
        }
        return status;
    }

  private:
    static int dayOf(const std::string & text) {
        return static_cast<int>(std::string("motuwethfrsasu").find(text.substr(0, 2)) / 2);
    }
    std::string week(bool complete) const {
        std::string out = R"({"rc300":true,"absolute":false,"times_only":false,"complete":)" + std::string(complete ? "true" : "false") + R"(,"days":[)";
        for (int day = 0; day < 7; day++) {
            out += (day ? "," : "") + std::string(R"({"day":")") + std::string("motuwethfrsasu").substr(day * 2, 2) + R"(","points":[)";
            int n = 0;
            for (int slot = 0; slot < 6; slot++) {
                const std::string & p = points[day * 6 + slot];
                if (p.empty() || p == "not_set") {
                    continue;
                }
                out += (n++ ? "," : "") + (R"({"no":)" + std::to_string(slot) + R"(,"minutes":)" + std::to_string(std::stoi(p.substr(0, 2)) * 60 + std::stoi(p.substr(3, 2)))
                                           + R"(,"mode":")" + p.substr(6) + "\"}");
            }
            out += "]}";
        }
        return out + "]}";
    }
};

struct Setup {
    Regulator              gateway;
    core::EmsEspRestClient client;
    ProgramJob             job;
    uint32_t               now = 5000;
    int                    saved = 0;

    explicit Setup(bool single = false)
        : client(gateway, "test-key", single) {
        for (int day = 0; day < 7; day++) {
            gateway.points[day * 6]     = "05:00 comfort";
            gateway.points[day * 6 + 1] = "22:00 eco";
        }
        gateway.values["thermostat/hc1/switchtime"] = "mo 05:00 comfort";
    }
    void list() {
        gateway.list = true;
        for (std::string & point : gateway.points) {
            point.clear();
        }
        gateway.points[0] = "mo 05:30 on";
        gateway.points[1] = "mo 22:00 off";
        gateway.values["thermostat/hc1/switchtime1"] = "00 mo 05:30 on";
        gateway.values["thermostat/hc1/switchtime2"] = "00 mo 05:30 on";
    }
    void run(int seconds) {
        for (; seconds > 0; seconds--, now += 1000) {
            bool done = false;
            job.step(client, now, done);
            saved += done;
        }
    }
    HeatPlan plan() {
        ProgramPoints points;
        HeatPlan      out;
        TEST_ASSERT_TRUE(job.points(points));
        TEST_ASSERT_TRUE(planFromPoints(points, out));
        return out;
    }
};

void test_program_names() {
    ProgramId id;
    TEST_ASSERT_TRUE(programOf("hc3.switchtime2", id));
    TEST_ASSERT_EQUAL(5, id.index());
    TEST_ASSERT_TRUE(ProgramId::at(5) == id);
    TEST_ASSERT_TRUE(programOf("hc1.switchtime1", id));
    TEST_ASSERT_EQUAL(0, id.index());
    TEST_ASSERT_TRUE(programOf("dhw.circswitchtime", id));
    TEST_ASSERT_EQUAL(17, id.index());
    TEST_ASSERT_TRUE(ProgramId::at(17) == id);
    TEST_ASSERT_FALSE(programOf("hc1.seltemp", id));
    TEST_ASSERT_FALSE(programOf("hc9.switchtime", id));
    TEST_ASSERT_FALSE(programOf("dhw.switchtime1", id));
}

void test_program_available() {
    Setup all;
    TEST_ASSERT_EQUAL(0, all.job.available());
    all.run(1);
    TEST_ASSERT_EQUAL_HEX32(1 | 1 << 4 | 3 << 16, all.job.available());

    Setup single(true);
    single.client.assignCircuit(3);
    single.job.available();
    single.run(1);
    TEST_ASSERT_EQUAL_HEX32(1 << 4 | 3 << 16, single.job.available());
}

void test_program_circulation_off_needs_no_program() {
    constexpr uint32_t kCirculation = 1 << 17;
    for (const char * off : {R"("aus")", R"("off")", "0"}) {
        Setup s;
        s.gateway.boilerMode = off;
        s.job.available();
        s.run(1);
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(1 | 1 << 4 | 1 << 16, s.job.available(), off);
        s.gateway.boilerMode = R"("3x3min")"; // erst nach rescan() bekannt, sonst nach Minuten
        s.run(1);
        TEST_ASSERT_FALSE(s.job.available() & kCirculation);
        s.job.rescan(s.now);
        s.run(1);
        TEST_ASSERT_TRUE(s.job.available() & kCirculation);
        s.gateway.thermostatMode = off;
        s.job.rescan(s.now);
        s.run(1);
        TEST_ASSERT_FALSE_MESSAGE(s.job.available() & kCirculation, off);
    }
}

void test_program_loads_and_saves_a_week() {
    Setup s;
    s.gateway.missingDays = 2;
    TEST_ASSERT_EQUAL(SaveResult::NotLoaded, s.job.save({1, Kind::Main}, HeatPlan{}));
    TEST_ASSERT_TRUE(s.job.open({1, Kind::Main}));
    TEST_ASSERT_EQUAL(Load::Loading, s.job.state().load);
    s.run(5);
    TEST_ASSERT_EQUAL(Load::Ready, s.job.state().load);
    TEST_ASSERT_EQUAL(0, s.gateway.postCount());

    HeatPlan plan = s.plan();
    TEST_ASSERT_EQUAL(SaveResult::Unchanged, s.job.save({1, Kind::Main}, plan));
    DayPlan day          = plan.days[0];
    day.periods[0].start = 6 * 60;
    applyDay(plan, 0b00011, day);
    TEST_ASSERT_EQUAL(SaveResult::Started, s.job.save({1, Kind::Main}, plan));
    TEST_ASSERT_EQUAL(SaveResult::Busy, s.job.save({1, Kind::Main}, plan));
    TEST_ASSERT_FALSE(s.job.open({2, Kind::Main})); // erst fertig speichern
    s.run(3);
    TEST_ASSERT_EQUAL(Save::Done, s.job.state().save);
    TEST_ASSERT_EQUAL(1, s.job.state().saves);
    TEST_ASSERT_EQUAL(2, s.saved);
    TEST_ASSERT_EQUAL_STRING("06:00 comfort", s.gateway.points[0].c_str());
    TEST_ASSERT_EQUAL_STRING("06:00 comfort", s.gateway.points[6].c_str());
    TEST_ASSERT_EQUAL_STRING("05:00 comfort", s.gateway.points[12].c_str());
    TEST_ASSERT_EQUAL(6 * 60, s.plan().days[1].periods[0].start);
}

void test_program_waits_when_the_gateway_is_busy() {
    Setup s;
    s.job.open({1, Kind::Main});
    s.run(3);
    HeatPlan plan           = s.plan();
    DayPlan  day            = plan.days[0];
    day.periods[0].start    = 6 * 60;
    applyDay(plan, 0x7F, day);
    s.gateway.allowance = 3;
    TEST_ASSERT_EQUAL(SaveResult::Started, s.job.save({1, Kind::Main}, plan));
    s.run(10);
    TEST_ASSERT_EQUAL(Save::Running, s.job.state().save);
    TEST_ASSERT_EQUAL(3, s.job.state().done);
    TEST_ASSERT_EQUAL(4, s.gateway.postCount());
    s.gateway.allowance = 1000;
    s.run(25);
    TEST_ASSERT_EQUAL(Save::Done, s.job.state().save);
    TEST_ASSERT_EQUAL_STRING("06:00 comfort", s.gateway.points[36].c_str());
}

void test_program_save_stops_on_errors() {
    Setup s;
    s.job.open({1, Kind::Main});
    s.run(3);
    HeatPlan plan                 = s.plan();
    plan.days[0].periods[0].start = 6 * 60;
    plan.days[1].periods[0].start = 6 * 60;
    TEST_ASSERT_EQUAL(SaveResult::Started, s.job.save({1, Kind::Main}, plan));
    s.run(1);
    s.gateway.forcedStatus = 400;
    s.run(2);
    ProgramState state = s.job.state();
    TEST_ASSERT_EQUAL(Save::Failed, state.save);
    TEST_ASSERT_EQUAL(1, state.done);
    TEST_ASSERT_EQUAL(core::ApiStatus::Rejected, state.error);
    TEST_ASSERT_EQUAL(Load::None, state.load); // erst neu lesen, was wirklich gilt

    // Lange unterbrochen: nicht nach Stunden weiterschreiben
    s.gateway.forcedStatus = 0;
    s.job.open({1, Kind::Main});
    s.run(3);
    plan                          = s.plan();
    plan.days[2].periods[0].start = 6 * 60;
    s.job.save({1, Kind::Main}, plan);
    const size_t before = s.gateway.postCount();
    s.now += 2 * 60 * 1000;
    s.run(3);
    TEST_ASSERT_EQUAL(Save::Failed, s.job.state().save);
    TEST_ASSERT_EQUAL(before, s.gateway.postCount());
}

void test_program_reads_a_list_point_by_point() {
    Setup s;
    s.list();
    s.job.available();
    s.job.open({1, Kind::Main});
    s.gateway.allowance = 20;
    s.run(60);
    TEST_ASSERT_EQUAL(Load::Loading, s.job.state().load);
    TEST_ASSERT_EQUAL(20, s.job.state().done);
    TEST_ASSERT_EQUAL(42, s.job.state().total);
    s.gateway.allowance = 1000;
    s.run(80);
    TEST_ASSERT_EQUAL(Load::Ready, s.job.state().load);
    TEST_ASSERT_TRUE(s.gateway.busWrites.size() == 42);
    for (const std::string & write : s.gateway.busWrites) {
        TEST_ASSERT_EQUAL_MESSAGE(strlen("thermostat/hc1/switchtime1=00"), write.size(), write.c_str()); // nur anzeigen, nichts ändern
    }

    HeatPlan plan = s.plan();
    TEST_ASSERT_EQUAL(1, plan.days[0].count);
    plan.days[0].periods[0].end = 21 * 60;
    TEST_ASSERT_EQUAL(SaveResult::Started, s.job.save({1, Kind::Main}, plan));
    s.run(3);
    TEST_ASSERT_EQUAL_STRING("mo 21:00 off", s.gateway.points[1].c_str());

    // Gemerkt, statt gleich wieder 42 Punkte zu lesen
    s.job.open({1, Kind::Main});
    TEST_ASSERT_EQUAL(Load::Ready, s.job.state().load);
    s.job.open({1, Kind::Second});
    TEST_ASSERT_EQUAL(Load::Loading, s.job.state().load);
    s.run(100);
    TEST_ASSERT_EQUAL(Load::Ready, s.job.state().load);
    TEST_ASSERT_EQUAL_STRING("thermostat/hc1/switchtime2=41", s.gateway.busWrites.back().c_str());
}

void test_program_missing() {
    Setup s;
    s.gateway.list = true;
    s.job.open({4, Kind::Main});
    s.run(40);
    TEST_ASSERT_EQUAL(Load::Failed, s.job.state().load);
    ProgramPoints points;
    TEST_ASSERT_FALSE(s.job.points(points));
    s.job.reset();
    TEST_ASSERT_EQUAL(Load::None, s.job.state().load);
}

} // namespace

void run_program_job_tests() {
    RUN_TEST(test_program_names);
    RUN_TEST(test_program_available);
    RUN_TEST(test_program_circulation_off_needs_no_program);
    RUN_TEST(test_program_loads_and_saves_a_week);
    RUN_TEST(test_program_waits_when_the_gateway_is_busy);
    RUN_TEST(test_program_save_stops_on_errors);
    RUN_TEST(test_program_reads_a_list_point_by_point);
    RUN_TEST(test_program_missing);
}
