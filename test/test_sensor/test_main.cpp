// Raumsensor: Treiber, Suche, Filter und Fernthermostat-Auftrag gegen simulierte Hardware
#include <unity.h>

#include "MockEmsEspRestServer.h"
#include "MockSensor.h"
#include "MockSensorBus.h"
#include "app/remote_job.h"
#include "app/room_sensor_service.h"

using namespace app;
using namespace core;
using Part   = MockSensorBus::Part;
using Update = SensorManager::Update;

void setUp() {
}
void tearDown() {
}

namespace {

// Rohwerte. Prüfsummen und Sollwerte wurden unabhängig vom Treiber berechnet,
// beim BME280 mit den Ganzzahlformeln von Bosch.
const std::vector<uint8_t> kDht22    = {0x02, 0x8C, 0x01, 0x5F, 0xEE}; // 65,2 % 35,1 °C (Beispiel aus dem Datenblatt)
const std::vector<uint8_t> kDht11    = {45, 0, 23, 4, 72};
const std::vector<uint8_t> kDs21     = {0x58, 0x01, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0xC2}; // 21,5 °C
const std::vector<uint8_t> kDs85     = {0x50, 0x05, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0x1C}; // Wert nach dem Einschalten
const std::vector<uint8_t> kDsFrost  = {0xEC, 0xFF, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0x82}; // -1,25 °C
const std::vector<uint8_t> kSht      = {0x62, 0x98, 0x8D, 0x73, 0x33, 0x01}; // 22,40 °C 45,0 %

void plug(MockSensorBus & bus, Part part, std::vector<uint8_t> frame = {}) {
    bus.part  = part;
    bus.frame = std::move(frame);
}

void plugBme280(MockSensorBus & bus, uint8_t id) {
    bus.part            = Part::Bme280;
    bus.address         = 0x76;
    bus.registers[0xD0] = {id};
    bus.registers[0x88] = {0x70, 0x6B, 0x43, 0x67, 0x18, 0xFC};
    bus.registers[0xFA] = {0x7E, 0xED, 0x00};
    if (id == 0x60) {
        bus.registers[0xA1] = {75};
        bus.registers[0xE1] = {0x6A, 0x01, 0x00, 0x13, 0x29, 0x03, 0x1E};
        bus.registers[0xFA] = {0x7E, 0xED, 0x00, 0x75, 0x30};
    }
}

void expect(RoomSensorDriver & driver, SensorModel model, float temperature, float humidity) {
    SensorReading reading;
    TEST_ASSERT_TRUE(driver.read(reading));
    TEST_ASSERT_TRUE(driver.model() == model);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, temperature, reading.temperature);
    if (std::isnan(humidity)) {
        TEST_ASSERT_TRUE(std::isnan(reading.humidity));
    } else {
        TEST_ASSERT_FLOAT_WITHIN(0.1f, humidity, reading.humidity);
    }
    TEST_ASSERT_EQUAL(!std::isnan(humidity), sensorMeasuresHumidity(model));
}

// ---- Treiber ----

void test_every_type_is_found_automatically() {
    SensorReading reading;
    {
        MockSensorBus    bus;
        RoomSensorDriver driver(bus, 27, 22);
        TEST_ASSERT_FALSE(driver.read(reading)); // nichts angeschlossen
        TEST_ASSERT_TRUE(driver.model() == SensorModel::None);
        plug(bus, Part::Dht, kDht22); // im Betrieb angesteckt
        expect(driver, SensorModel::Dht22, 35.1f, 65.2f);
    }
    {
        MockSensorBus    bus;
        RoomSensorDriver driver(bus, 27, 22);
        plug(bus, Part::Dht, kDht11);
        expect(driver, SensorModel::Dht11, 23.4f, 45);
    }
    {
        MockSensorBus    bus;
        RoomSensorDriver driver(bus, 27, 22);
        plug(bus, Part::Ds18b20, kDs21);
        expect(driver, SensorModel::Ds18b20, 21.5f, NAN);
        TEST_ASSERT_GREATER_OR_EQUAL(750, bus.waited);
    }
    for (const uint8_t address : {0x44, 0x45}) {
        MockSensorBus    bus;
        RoomSensorDriver driver(bus, 27, 22);
        plug(bus, Part::Sht3x, kSht);
        bus.address = address;
        expect(driver, SensorModel::Sht3x, 22.4f, 45);
    }
    {
        MockSensorBus    bus;
        RoomSensorDriver driver(bus, 27, 22);
        plugBme280(bus, 0x60);
        expect(driver, SensorModel::Bme280, 25.08f, 55.0f);
        plugBme280(bus, 0x58); // BMP280 sieht gleich aus, misst aber keine Feuchte
        expect(driver, SensorModel::Bmp280, 25.08f, NAN);
    }
}

// Die Steckerbelegung ist nicht nachgemessen, deshalb werden auch vertauschte Leitungen gefunden.
void test_swapped_pins_are_found_and_foreign_pins_never_used() {
    for (const Part part : {Part::Dht, Part::Ds18b20, Part::Sht3x}) {
        MockSensorBus    bus;
        RoomSensorDriver driver(bus, 27, 22);
        SensorReading    reading;
        plug(bus, part, part == Part::Dht ? kDht22 : part == Part::Ds18b20 ? kDs21 : kSht);
        bus.pin = 22;
        bus.scl = 27;
        TEST_ASSERT_TRUE(driver.read(reading));
        TEST_ASSERT_EQUAL(22, driver.dataPin());

        driver.configure(SensorType::Auto, 27); // ausdrücklich der andere Pin
        TEST_ASSERT_FALSE(driver.read(reading));
        driver.configure(SensorType::Auto, 33); // gehört zum Touch: wird wie "automatisch" behandelt
        TEST_ASSERT_TRUE(driver.read(reading));
        TEST_ASSERT_EQUAL(22, driver.dataPin());
    }
}

void test_selected_type_limits_the_search() {
    MockSensorBus    bus;
    RoomSensorDriver driver(bus, 27, 22);
    SensorReading    reading;
    plug(bus, Part::Dht, kDht22);
    driver.configure(SensorType::Ds18b20, -1);
    TEST_ASSERT_FALSE(driver.read(reading));
    driver.configure(SensorType::Dht11, -1); // DHT-Bauart steht nicht immer drauf
    TEST_ASSERT_TRUE(driver.read(reading));
    TEST_ASSERT_TRUE(driver.model() == SensorModel::Dht22);

    bus.accesses = 0;
    driver.configure(SensorType::None, -1);
    TEST_ASSERT_FALSE(driver.read(reading));
    TEST_ASSERT_EQUAL(0, bus.accesses); // abgeschaltet heißt: Pins bleiben unberührt

    RoomSensorDriver noPins(bus, -1, -1);
    TEST_ASSERT_FALSE(noPins.read(reading));
    TEST_ASSERT_EQUAL(0, bus.accesses);
}

void test_broken_answers_are_rejected() {
    struct Case {
        Part                 part;
        std::vector<uint8_t> frame;
    };
    const Case cases[] = {
        {Part::Dht, {0x02, 0x8C, 0x01, 0x5F, 0xEF}},
        {Part::Dht, {0, 0, 0, 0, 0}},
        {Part::Ds18b20, {0x58, 0x01, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0xC3}},
        {Part::Sht3x, {0x62, 0x98, 0x8E, 0x73, 0x33, 0x01}},
        {Part::Sht3x, {0x62, 0x98, 0x8D, 0x73, 0x33, 0x02}},
    };
    for (const Case & c : cases) {
        MockSensorBus    bus;
        RoomSensorDriver driver(bus, 27, 22);
        SensorReading    reading;
        plug(bus, c.part, c.frame);
        TEST_ASSERT_FALSE(driver.read(reading));
        TEST_ASSERT_TRUE(driver.model() == SensorModel::None);
    }
    MockSensorBus bus;
    bus.shorted = true;
    RoomSensorDriver driver(bus, 27, 22);
    SensorReading    reading;
    TEST_ASSERT_FALSE(driver.read(reading));
}

void test_negative_values_and_power_on_value() {
    MockSensorBus    bus;
    RoomSensorDriver driver(bus, 27, 22);
    plug(bus, Part::Ds18b20, kDsFrost);
    expect(driver, SensorModel::Ds18b20, -1.25f, NAN);
    plug(bus, Part::Dht, {0x01, 0xF4, 0x80, 0x65, 0xDA}); // -10,1 °C
    for (int i = 0; i < RoomSensorDriver::kSearchAfterFailures; i++) {
        SensorReading reading;
        driver.read(reading);
    }
    expect(driver, SensorModel::Dht22, -10.1f, 50);

    plug(bus, Part::Ds18b20, kDs85);
    driver.configure(SensorType::Auto, -1);
    SensorManager manager(driver);
    TEST_ASSERT_TRUE(manager.update(0) == Update::Implausible);
    TEST_ASSERT_FALSE(manager.hasTemperature(0));
}

void test_sensor_can_be_swapped_while_running() {
    MockSensorBus    bus;
    RoomSensorDriver driver(bus, 27, 22);
    SensorReading    reading;
    plug(bus, Part::Dht, kDht22);
    TEST_ASSERT_TRUE(driver.read(reading));
    plug(bus, Part::Sht3x, kSht);
    for (int i = 0; i < RoomSensorDriver::kSearchAfterFailures; i++) {
        TEST_ASSERT_FALSE(driver.read(reading));
        TEST_ASSERT_TRUE(driver.model() == SensorModel::Dht22);
    }
    expect(driver, SensorModel::Sht3x, 22.4f, 45);
}

// ---- Filter ----

void test_single_spike_is_ignored_real_change_is_taken() {
    MockSensor    sensor;
    SensorManager manager(sensor);
    sensor.reading = {21, 50};
    manager.update(0);
    sensor.reading = {35, 5}; // Übertragungsfehler mit zufällig passender Prüfsumme
    TEST_ASSERT_TRUE(manager.update(10000) == Update::Implausible);
    TEST_ASSERT_EQUAL_FLOAT(21, manager.temperature());
    TEST_ASSERT_EQUAL_FLOAT(50, manager.humidity());
    sensor.reading = {21.2f, 50};
    TEST_ASSERT_TRUE(manager.update(20000) == Update::Ok);

    sensor.reading = {26, 40}; // Display in einen anderen Raum getragen
    TEST_ASSERT_TRUE(manager.update(30000) == Update::Implausible);
    TEST_ASSERT_TRUE(manager.update(40000) == Update::Ok);
    TEST_ASSERT_EQUAL_FLOAT(26, manager.temperature());
}

void test_offsets_are_limited_and_apply_at_once() {
    MockSensor    sensor;
    SensorManager manager(sensor);
    sensor.reading = {21, 95};
    manager.update(0);
    manager.setOffsets(-99, 99);
    TEST_ASSERT_EQUAL_FLOAT(16, manager.temperature());
    TEST_ASSERT_EQUAL_FLOAT(100, manager.humidity());
    TEST_ASSERT_TRUE(manager.update(10000) == Update::Ok); // kein vermeintlicher Sprung
    manager.setOffsets(NAN, NAN);
    TEST_ASSERT_TRUE(manager.update(20000) == Update::Ok);
    TEST_ASSERT_EQUAL_FLOAT(21, manager.temperature());
    TEST_ASSERT_EQUAL_FLOAT(95, manager.humidity());
}

// Der Netzwerk-Task merkt sich "now" vor einer langen Anfrage, währenddessen misst der Sensor-Task neu.
void test_reading_newer_than_now_counts_as_fresh() {
    MockSensor    sensor;
    SensorManager manager(sensor);
    sensor.reading = {21, 50};
    manager.update(10000);
    TEST_ASSERT_TRUE(manager.hasTemperature(8000));
    TEST_ASSERT_TRUE(manager.hasHumidity(8000));
    TEST_ASSERT_EQUAL(0, manager.temperatureAge(8000));
}

// ---- Dienst ----

struct MemorySettings : SettingsStore {
    Settings value;
    Settings load() override {
        return value;
    }
    bool save(const Settings & v) override {
        value = v;
        return true;
    }
};

struct Device {
    MockSensorBus     bus;
    MemorySettings    settings;
    RoomSensorService service{bus, settings, 27, 22};
    uint32_t          now = 0;

    void run(uint32_t seconds) {
        for (; seconds > 0; seconds--) {
            now += 1000;
            service.poll(now);
        }
    }
    SensorHealth health() const {
        return service.state(now).health;
    }
};

void test_service_reports_loss_and_recovery() {
    Device d;
    d.run(1);
    TEST_ASSERT_EQUAL(0, d.bus.accesses); // Sensor braucht nach dem Einschalten Zeit
    d.run(4);
    TEST_ASSERT_TRUE(d.health() == SensorHealth::NotFound);

    plug(d.bus, Part::Sht3x, kSht);
    d.run(10);
    SensorState state = d.service.state(d.now);
    TEST_ASSERT_TRUE(state.health == SensorHealth::Ok);
    TEST_ASSERT_TRUE(state.model == SensorModel::Sht3x);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 22.4f, state.temperature);
    TEST_ASSERT_LESS_THAN(10000, state.ageMs);

    plug(d.bus, Part::None);
    d.run(25);
    TEST_ASSERT_TRUE(d.health() == SensorHealth::Ok); // Fehlversuche sind noch kein Ausfall
    d.run(20);
    state = d.service.state(d.now);
    TEST_ASSERT_TRUE(state.health == SensorHealth::Failed);
    TEST_ASSERT_TRUE(state.model == SensorModel::Sht3x);
    TEST_ASSERT_FALSE(std::isnan(state.temperature)); // kurze Ausfälle überbrücken
    d.run(240);
    state = d.service.state(d.now);
    TEST_ASSERT_TRUE(std::isnan(state.temperature));
    TEST_ASSERT_TRUE(std::isnan(state.humidity));

    plug(d.bus, Part::Sht3x, kSht);
    d.run(10);
    TEST_ASSERT_TRUE(d.health() == SensorHealth::Ok);
}

void test_failed_read_is_repeated_soon() {
    Device d;
    plug(d.bus, Part::Dht, kDht22);
    d.run(3);
    TEST_ASSERT_EQUAL(1, d.service.state(d.now).good);
    plug(d.bus, Part::None);
    d.run(10);
    TEST_ASSERT_GREATER_OR_EQUAL(1, d.service.state(d.now).failed);
    plug(d.bus, Part::Dht, kDht22);
    d.run(4); // nicht erst nach weiteren 10 s
    TEST_ASSERT_EQUAL(2, d.service.state(d.now).good);
    TEST_ASSERT_TRUE(d.health() == SensorHealth::Ok);
}

void test_dht_recording_becomes_intervals() {
    const auto symbol = [](uint32_t level, uint32_t first, uint32_t second) { return level << 15 | first | (level ^ 1) << 31 | second << 16; };
    uint16_t   us[4];
    // Aufnahme beginnt mit dem Loslassen (HIGH), am Ende steht Dauer 0
    const uint32_t high[] = {symbol(1, 30, 80), symbol(1, 80, 50), symbol(1, 26, 50), symbol(1, 70, 50), symbol(1, 0, 0)};
    TEST_ASSERT_EQUAL(3, core::dhtIntervals(high, 5, us, 4));
    TEST_ASSERT_EQUAL(160, us[0]);
    TEST_ASSERT_EQUAL(76, us[1]);
    TEST_ASSERT_EQUAL(120, us[2]);
    // Aufnahme beginnt mit der Antwort (LOW)
    const uint32_t low[] = {symbol(0, 80, 80), symbol(0, 50, 26), symbol(0, 50, 0)};
    TEST_ASSERT_EQUAL(2, core::dhtIntervals(low, 3, us, 4));
    TEST_ASSERT_EQUAL(76, us[1]);
    TEST_ASSERT_EQUAL(1, core::dhtIntervals(low, 3, us, 1)); // nie über das Feld hinaus
}

void test_service_follows_settings() {
    Device d;
    plug(d.bus, Part::Ds18b20, kDs21);
    d.run(3);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 21.5f, d.service.state(d.now).temperature);
    d.settings.value.temperatureOffset = -1.5f;
    d.run(1);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, d.service.state(d.now).temperature);

    d.settings.value.sensor = SensorType::None;
    d.run(1);
    TEST_ASSERT_TRUE(d.health() == SensorHealth::Off);
    TEST_ASSERT_TRUE(std::isnan(d.service.state(d.now).temperature));
    TEST_ASSERT_FALSE(d.service.manager().hasTemperature(d.now));
    d.bus.accesses = 0;
    d.run(60);
    TEST_ASSERT_EQUAL(0, d.bus.accesses);

    d.settings.value.sensor = SensorType::Auto;
    d.run(1);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, d.service.state(d.now).temperature); // Abgleich bleibt
}

// ---- Fernthermostat-Auftrag ----

struct MemoryStorage : RemoteSessionStorage {
    RemoteSession saved;
    bool          save(const RemoteSession & s) override {
        saved = s;
        return true;
    }
    void clear() override {
        saved = RemoteSession{};
    }
    RemoteSession load() override {
        return saved;
    }
    RemoteResult lost = RemoteResult::Ok;
    void         saveLost(RemoteResult reason) override {
        lost = reason;
    }
    RemoteResult loadLost() override {
        return lost;
    }
};

/// Schreiben ist hier nur möglich, weil das Gateway simuliert ist.
struct JobRig : Device {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client{gateway, "test-key", WritePolicy::Production};
    MemoryStorage        storage;
    RemoteJob            job{service.manager(), settings, storage};

    JobRig() {
        settings.value.circuit = 1;
        plug(bus, Part::Sht3x, kSht);
        step(5);
    }
    void step(uint32_t seconds) {
        for (; seconds > 0; seconds--) {
            run(1);
            job.run(client, now);
        }
    }
    const char * value(const char * name) {
        return gateway.values[std::string("thermostat/hc1/") + name].c_str();
    }
};

void test_job_writes_nothing_on_its_own() {
    JobRig        rig;
    RemoteOptions options;
    rig.step(120);
    TEST_ASSERT_FALSE(rig.job.options(options));
    rig.job.requestOptions();
    TEST_ASSERT_FALSE(rig.job.options(options));
    rig.step(1);
    TEST_ASSERT_TRUE(rig.job.options(options));
    TEST_ASSERT_TRUE(options.result == RemoteResult::Ok);
    TEST_ASSERT_EQUAL_STRING("RC100H", options.profiles[0]->name); // Sensor misst Feuchte
    TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
}

void test_job_runs_a_full_cycle() {
    JobRig rig;
    TEST_ASSERT_TRUE(rig.job.start("RC100H", false));
    TEST_ASSERT_TRUE(rig.job.busy());
    TEST_ASSERT_FALSE(rig.job.start("RC100H", false));
    rig.step(1);
    TEST_ASSERT_FALSE(rig.job.busy());
    TEST_ASSERT_TRUE(rig.job.result() == RemoteResult::Ok);
    TEST_ASSERT_TRUE(rig.job.state() == RemoteJob::State::Active);
    TEST_ASSERT_EQUAL_STRING("22.4", rig.value("remotetemp"));
    TEST_ASSERT_TRUE(rig.job.use() == app::SensorUse::Checking);
    rig.step(100); // die Feuchte folgt erst, wenn der Regler das Raumgerät behält
    TEST_ASSERT_EQUAL_STRING("thermostat/hc1/remotehum=45", rig.gateway.busWrites.back().c_str()); // nicht zurücklesbar

    TEST_ASSERT_TRUE(rig.job.use() == app::SensorUse::Heating);

    // Neustart: eine neue Instanz führt die Sitzung fort und zeigt sie schon ohne Gateway an
    RemoteJob rebooted(rig.service.manager(), rig.settings, rig.storage);
    char      profile[16];
    TEST_ASSERT_TRUE(rebooted.state() == RemoteJob::State::Active);
    rebooted.profile(profile, sizeof(profile));
    TEST_ASSERT_EQUAL_STRING("RC100H", profile);
    rebooted.run(rig.client, rig.now);
    TEST_ASSERT_TRUE(rebooted.state() == RemoteJob::State::Active);

    rig.job.stop();
    TEST_ASSERT_FALSE(rig.job.start("RC100H", false)); // erst beenden
    rig.step(1);
    TEST_ASSERT_TRUE(rig.job.state() == RemoteJob::State::Off);
    TEST_ASSERT_EQUAL_STRING("-1", rig.value("remotetemp"));
    TEST_ASSERT_EQUAL_STRING("RC310", rig.value("control"));
    rig.job.profile(profile, sizeof(profile));
    TEST_ASSERT_EQUAL_STRING("", profile);
    TEST_ASSERT_TRUE(rig.job.use() == app::SensorUse::Display); // selbst beendet, also keine Warnung
}

void test_refusal_is_remembered_until_acknowledged() {
    JobRig rig;
    rig.job.start("RC100H", false);
    rig.step(1);
    rig.gateway.values["thermostat/hc1/control"] = "RC310"; // der Hauptregler lehnt ab
    rig.step(30);
    TEST_ASSERT_TRUE(rig.job.use() == app::SensorUse::Failed);
    TEST_ASSERT_TRUE(rig.job.lost() == RemoteResult::NotAccepted);

    RemoteJob rebooted(rig.service.manager(), rig.settings, rig.storage);
    TEST_ASSERT_TRUE(rebooted.use() == app::SensorUse::Failed);
    rebooted.acknowledge();
    rebooted.run(rig.client, rig.now);
    TEST_ASSERT_TRUE(rebooted.use() == app::SensorUse::Display);
    TEST_ASSERT_TRUE(rig.storage.lost == RemoteResult::Ok);
}

void test_stop_cancels_a_waiting_start() {
    JobRig rig;
    rig.job.start("RC100H", false);
    rig.job.stop();
    rig.step(5);
    TEST_ASSERT_TRUE(rig.job.state() == RemoteJob::State::Off);
    TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
}

void test_sensor_loss_ends_the_simulation() {
    JobRig rig;
    rig.job.start("RC100H", false);
    rig.step(1);
    plug(rig.bus, Part::None);
    const size_t before = rig.gateway.busWrites.size();
    rig.step(200); // noch nicht abgelaufen, aber auch nichts Neues zu senden
    TEST_ASSERT_EQUAL(before, rig.gateway.busWrites.size());
    rig.step(60);
    TEST_ASSERT_TRUE(rig.job.state() == RemoteJob::State::Off);
    TEST_ASSERT_TRUE(rig.job.use() == app::SensorUse::Failed);
    TEST_ASSERT_TRUE(rig.job.lost() == RemoteResult::NoSensor);
    TEST_ASSERT_EQUAL_STRING("-1", rig.value("remotetemp"));
    TEST_ASSERT_EQUAL_STRING("RC310", rig.value("control"));
}

void test_release_ends_the_session_before_a_change() {
    JobRig rig;
    TEST_ASSERT_TRUE(rig.job.release(rig.client, rig.now)); // nichts aktiv
    rig.job.start("RC100H", false);
    rig.step(1);
    rig.gateway.offline = -1;
    TEST_ASSERT_FALSE(rig.job.release(rig.client, rig.now));
    rig.gateway.offline = 0;
    TEST_ASSERT_FALSE(rig.job.release(rig.client, rig.now + 1000)); // nächster Versuch nach 10 s
    TEST_ASSERT_TRUE(rig.job.release(rig.client, rig.now + 10000));
    TEST_ASSERT_EQUAL_STRING("RC310", rig.value("control"));
    TEST_ASSERT_EQUAL(0, rig.storage.saved.hc);

    EmsEspRestClient other(rig.gateway, "test-key", WritePolicy::Production);
    rig.job.run(other, rig.now + 11000);
    TEST_ASSERT_TRUE(rig.job.state() == RemoteJob::State::Off);
}

void test_safety_guard_stays_in_charge() {
    JobRig           rig;
    EmsEspRestClient guarded(rig.gateway, "test-key"); // Regel aus dem Build-Flag
    RemoteJob        job(rig.service.manager(), rig.settings, rig.storage);
    job.start("RC100H", true);
    job.run(guarded, rig.now);
    TEST_ASSERT_TRUE(job.result() == RemoteResult::BlockedBySafetyGuard);
    TEST_ASSERT_TRUE(job.state() == RemoteJob::State::Off);
    TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_type_is_found_automatically);
    RUN_TEST(test_swapped_pins_are_found_and_foreign_pins_never_used);
    RUN_TEST(test_selected_type_limits_the_search);
    RUN_TEST(test_broken_answers_are_rejected);
    RUN_TEST(test_negative_values_and_power_on_value);
    RUN_TEST(test_sensor_can_be_swapped_while_running);
    RUN_TEST(test_single_spike_is_ignored_real_change_is_taken);
    RUN_TEST(test_offsets_are_limited_and_apply_at_once);
    RUN_TEST(test_reading_newer_than_now_counts_as_fresh);
    RUN_TEST(test_service_reports_loss_and_recovery);
    RUN_TEST(test_failed_read_is_repeated_soon);
    RUN_TEST(test_dht_recording_becomes_intervals);
    RUN_TEST(test_service_follows_settings);
    RUN_TEST(test_job_writes_nothing_on_its_own);
    RUN_TEST(test_job_runs_a_full_cycle);
    RUN_TEST(test_refusal_is_remembered_until_acknowledged);
    RUN_TEST(test_stop_cancels_a_waiting_start);
    RUN_TEST(test_sensor_loss_ends_the_simulation);
    RUN_TEST(test_release_ends_the_session_before_a_change);
    RUN_TEST(test_safety_guard_stays_in_charge);
    return UNITY_END();
}
