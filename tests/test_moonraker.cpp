// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

#include "check.h"
#include "moonraker/latest_slot.h"
#include "moonraker/protocol.h"

using namespace knomi;
using namespace knomi::mr;

namespace {

std::string fixture(const char* name) {
    std::ifstream f(std::string(KNOMI_FIXTURE_DIR) + "/" + name);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

Changes feed(Session& s, const std::string& text) { return s.handle_message(text.data(), text.size()); }
Changes feed_fixture(Session& s, const char* name) { return feed(s, fixture(name)); }

// Answers request `id` with a fixture that holds a bare {"result": ...} or {"error": ...}.
Changes respond(Session& s, int id, const char* name) {
    std::string body = fixture(name);
    const size_t brace = body.find('{');
    body.insert(brace + 1, "\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",");
    return feed(s, body);
}

bool contains(const std::string& hay, const char* needle) { return hay.find(needle) != std::string::npos; }

// The id the session gave the (only) queued request that mentions `method`.
int id_for(const std::vector<Outgoing>& out, const char* method) {
    for (const auto& r : out) {
        if (contains(r.text, method)) return r.id;
    }
    return -1;
}

bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

// A session past connect, with Klippy ready and the idle fixture applied.
Session ready_session(std::vector<Outgoing>* sent = nullptr) {
    Session s;
    s.on_connected();
    auto out = s.take_outgoing();
    respond(s, id_for(out, "server.info"), "server_info.json");
    auto more = s.take_outgoing();
    respond(s, id_for(more, "printer.objects.subscribe"), "query_idle.json");
    if (sent) *sent = more;
    return s;
}

}  // namespace

TEST("connect identifies, asks server.info and reads the theme") {
    Session s;
    s.on_connected();
    const auto out = s.take_outgoing();
    CHECK(out.size() == 6);
    CHECK(contains(out[0].text, "\"method\":\"server.connection.identify\""));
    CHECK(contains(out[0].text, "\"client_name\":\"helix-knomi\""));
    CHECK(contains(out[0].text, "\"type\":\"display\""));
    CHECK(contains(out[1].text, "\"method\":\"server.info\""));
    CHECK(contains(out[2].text, "\"method\":\"server.database.get_item\""));
    CHECK(contains(out[2].text, "\"namespace\":\"helixscreen\""));
    CHECK(contains(out[2].text, "\"key\":\"theme\""));
    CHECK(contains(out[3].text, "\"namespace\":\"mainsail\""));
    CHECK(contains(out[4].text, "\"namespace\":\"fluidd\""));
    CHECK(contains(out[5].text, "\"method\":\"server.helix.companion_status\""));
    CHECK(s.take_outgoing().empty());
    CHECK(s.snapshot().klippy == KlippyState::Disconnected);
}

TEST("server.info with Klippy ready queues the full subscription") {
    Session s;
    s.on_connected();
    const int info_id = id_for(s.take_outgoing(), "server.info");
    const Changes c = respond(s, info_id, "server_info.json");
    CHECK(c.snapshot);
    CHECK(s.snapshot().klippy == KlippyState::Ready);
    const auto out = s.take_outgoing();
    CHECK(out.size() == 2);
    CHECK(contains(out[0].text, "\"method\":\"printer.objects.subscribe\""));
    CHECK(contains(out[1].text, "\"method\":\"printer.info\""));
    for (const char* obj : {"\"print_stats\":[\"state\",\"filename\",\"print_duration\",\"message\",\"info\"]",
                            "\"display_status\":[\"progress\"]", "\"virtual_sdcard\":[\"progress\",\"is_active\"]",
                            "\"extruder\":[\"temperature\",\"target\"]", "\"heater_bed\":[\"temperature\",\"target\"]",
                            "\"webhooks\":[\"state\",\"state_message\"]"}) {
        CHECK(contains(out[0].text, obj));
    }
}

TEST("server.info while Klippy starts up does not subscribe") {
    Session s;
    s.on_connected();
    respond(s, id_for(s.take_outgoing(), "server.info"), "server_info_startup.json");
    CHECK(s.snapshot().klippy == KlippyState::Startup);
    CHECK(s.take_outgoing().empty());
}

TEST("the captured idle query reads as an idle, ready printer") {
    Session s = ready_session();
    const PrinterSnapshot& p = s.snapshot();
    CHECK(p.klippy == KlippyState::Ready);
    CHECK(p.job == JobState::Standby);
    CHECK(near(p.nozzle, 24.25f));
    CHECK(near(p.bed, 23.55f));
    CHECK(p.nozzle_target == 0.0f && p.bed_target == 0.0f);
    CHECK(p.progress == 0.0f);
    CHECK(p.layer == 0 && p.layer_total == 0);
    CHECK(p.message.empty());
}

TEST("a printing update fills job, temperatures and layers, and asks for metadata") {
    Session s = ready_session();
    const Changes c = feed_fixture(s, "notify_printing.json");
    CHECK(c.snapshot);
    const PrinterSnapshot& p = s.snapshot();
    CHECK(p.job == JobState::Printing);
    CHECK(near(p.progress, 0.12f));
    CHECK(near(p.nozzle, 214.8f) && near(p.nozzle_target, 215.0f));
    CHECK(near(p.bed, 59.9f) && near(p.bed_target, 60.0f));
    CHECK(p.layer == 4 && p.layer_total == 30);
    CHECK(near(p.print_duration_s, 312.5f));
    const auto out = s.take_outgoing();
    CHECK(out.size() == 1);
    CHECK(contains(out[0].text, "\"method\":\"server.files.metadata\""));
    CHECK(contains(out[0].text, "2020_Stealth_Profile_Cover_ABS_1h39m.gcode"));
}

TEST("metadata supplies the slicer estimate") {
    Session s = ready_session();
    feed_fixture(s, "notify_printing.json");
    const int id = id_for(s.take_outgoing(), "server.files.metadata");
    const Changes c = respond(s, id, "metadata.json");
    CHECK(c.snapshot);
    CHECK(near(s.snapshot().slicer_estimate_s, 5950.0f));
}

TEST("metadata for a file the job has left is dropped") {
    Session s = ready_session();
    feed_fixture(s, "notify_printing.json");
    const int id = id_for(s.take_outgoing(), "server.files.metadata");
    feed(s, R"({"method":"notify_status_update","params":[{"print_stats":{"filename":"other.gcode"}},1]})");
    const Changes c = respond(s, id, "metadata.json");
    CHECK(!c.snapshot);
    CHECK(s.snapshot().slicer_estimate_s == 0.0f);
}

TEST("the same filename does not refetch metadata") {
    Session s = ready_session();
    feed_fixture(s, "notify_printing.json");
    s.take_outgoing();
    feed_fixture(s, "notify_printing.json");
    CHECK(s.take_outgoing().empty());
}

TEST("metadata layer_count stands in when Klipper reports no total layer") {
    Session s = ready_session();
    feed_fixture(s, "notify_printing.json");
    feed(s, R"({"method":"notify_status_update","params":[{"print_stats":{"info":{"total_layer":null,"current_layer":null}}},1]})");
    CHECK(s.snapshot().layer_total == 0);
    respond(s, id_for(s.take_outgoing(), "server.files.metadata"), "metadata.json");
    CHECK(s.snapshot().layer_total == 30);
}

TEST("a partial update changes only what it names") {
    Session s = ready_session();
    feed_fixture(s, "notify_printing.json");
    const Changes c = feed_fixture(s, "notify_partial_temp.json");
    CHECK(c.snapshot);
    CHECK(near(s.snapshot().nozzle, 215.3f));
    CHECK(near(s.snapshot().nozzle_target, 215.0f));
    CHECK(near(s.snapshot().bed, 59.9f));
    CHECK(s.snapshot().job == JobState::Printing);
    CHECK(near(s.snapshot().progress, 0.12f));
}

TEST("an update that repeats the current values reports no change") {
    Session s = ready_session();
    feed_fixture(s, "notify_partial_temp.json");
    const Changes c = feed_fixture(s, "notify_partial_temp.json");
    CHECK(!c.snapshot);
}

TEST("paused carries Klipper's message") {
    Session s = ready_session();
    feed_fixture(s, "notify_printing.json");
    feed_fixture(s, "notify_paused.json");
    CHECK(s.snapshot().job == JobState::Paused);
    CHECK(s.snapshot().message == "Filament runout on T0");
}

TEST("a webhooks shutdown shows its state message") {
    Session s = ready_session();
    feed_fixture(s, "notify_webhooks_shutdown.json");
    CHECK(s.snapshot().klippy == KlippyState::Shutdown);
    CHECK(s.snapshot().message == "Lost communication with MCU 'mcu'");
}

TEST("the progress falls back to the file position when M73 is silent") {
    Session s = ready_session();
    s.take_outgoing();
    s.on_connected();
    respond(s, id_for(s.take_outgoing(), "server.info"), "server_info.json");
    respond(s, id_for(s.take_outgoing(), "printer.objects.subscribe"), "query_printing.json");
    CHECK(s.snapshot().job == JobState::Printing);
    CHECK(near(s.snapshot().progress, 0.05f));
}

TEST("klippy ready notification resubscribes and rereads the theme") {
    Session s = ready_session();
    feed_fixture(s, "notify_klippy_shutdown.json");
    CHECK(s.snapshot().klippy == KlippyState::Shutdown);
    const Changes c = feed_fixture(s, "notify_klippy_ready.json");
    CHECK(c.snapshot);
    CHECK(s.snapshot().klippy == KlippyState::Ready);
    const auto out = s.take_outgoing();
    CHECK(out.size() == 3);
    CHECK(id_for(out, "printer.objects.subscribe") > 0);
    CHECK(id_for(out, "printer.info") > 0);
    CHECK(id_for(out, "server.database.get_item") > 0);
}

namespace {

// server_info.json with Klippy in another state.
std::string server_info_in(const char* state) {
    std::string body = fixture("server_info.json");
    const size_t at = body.find("\"klippy_state\": \"ready\"");
    body.replace(at, std::strlen("\"klippy_state\": \"ready\""), std::string("\"klippy_state\": \"") + state + "\"");
    return body;
}

Changes respond_text(Session& s, int id, std::string body) {
    const size_t brace = body.find('{');
    body.insert(brace + 1, "\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",");
    return feed(s, body);
}

}  // namespace

TEST("server.info with Klippy shut down or in error still subscribes, for its message") {
    for (const char* state : {"shutdown", "error"}) {
        Session s;
        s.on_connected();
        respond_text(s, id_for(s.take_outgoing(), "server.info"), server_info_in(state));
        CHECK(id_for(s.take_outgoing(), "printer.objects.subscribe") > 0);
    }
}

TEST("while Klippy starts up, server.info is asked again and finds it in error") {
    Session s;
    s.on_connected();
    respond(s, id_for(s.take_outgoing(), "server.info"), "server_info_startup.json");
    s.take_outgoing();
    CHECK(!s.poll(10.0f));
    CHECK(!s.poll(10.0f + Session::kInfoPollS - 0.5f));
    CHECK(s.poll(10.0f + Session::kInfoPollS));
    const auto out = s.take_outgoing();
    CHECK(out.size() == 1);
    const int info = id_for(out, "server.info");
    CHECK(info > 0);
    // One question at a time.
    CHECK(!s.poll(100.0f));
    respond_text(s, info, server_info_in("error"));
    CHECK(s.snapshot().klippy == KlippyState::Error);
    CHECK(id_for(s.take_outgoing(), "printer.objects.subscribe") > 0);
    CHECK(!s.poll(200.0f));
}

TEST("a ready Klippy is not polled, and a disconnected one is") {
    std::vector<Outgoing> sent;
    Session s = ready_session(&sent);
    CHECK(!s.poll(0.0f));
    CHECK(!s.poll(100.0f));
    feed_fixture(s, "notify_klippy_disconnected.json");
    CHECK(!s.poll(200.0f));
    CHECK(s.poll(200.0f + Session::kInfoPollS));
    CHECK(id_for(s.take_outgoing(), "server.info") > 0);
}

TEST("a request the transport could not send is no longer awaited") {
    Session s;
    s.on_connected();
    const auto out = s.take_outgoing();
    CHECK(s.pending_count() == out.size());
    s.send_failed(id_for(out, "server.info"));
    CHECK(s.pending_count() == out.size() - 1);
    // A late answer to the dropped request changes nothing.
    const Changes c = respond(s, id_for(out, "server.info"), "server_info.json");
    CHECK(!c.snapshot);
    CHECK(s.take_outgoing().empty());
}

namespace {

int name_id(const std::vector<Outgoing>& out, const char* ns) {
    for (const auto& r : out)
        if (contains(r.text, "get_item") && contains(r.text, ns)) return r.id;
    return -1;
}

}  // namespace

TEST("the printer is named by Mainsail, then Fluidd, then Klipper's hostname") {
    Session s;
    s.on_connected();
    const auto first = s.take_outgoing();
    respond(s, id_for(first, "server.info"), "server_info.json");
    const auto more = s.take_outgoing();
    Changes c = respond_text(s, id_for(more, "printer.info"), "{\"result\":{\"state\":\"ready\",\"hostname\":\"voron\"}}");
    CHECK(c.snapshot);
    CHECK(s.snapshot().printer_name == "voron");
    c = respond_text(s, name_id(first, "fluidd"), "{\"result\":{\"namespace\":\"fluidd\",\"value\":\"Fluidd V2\"}}");
    CHECK(c.snapshot);
    CHECK(s.snapshot().printer_name == "Fluidd V2");
    respond_text(s, name_id(first, "mainsail"), "{\"result\":{\"namespace\":\"mainsail\",\"value\":\"Voron 2.4\"}}");
    CHECK(s.snapshot().printer_name == "Voron 2.4");
}

TEST("an unnamed UI falls back, and a transient error keeps the name") {
    Session s;
    s.on_connected();
    const auto first = s.take_outgoing();
    respond_text(s, name_id(first, "mainsail"), "{\"result\":{\"namespace\":\"mainsail\",\"value\":\"Voron 2.4\"}}");
    CHECK(s.snapshot().printer_name == "Voron 2.4");
    s.on_connected();
    const auto again = s.take_outgoing();
    respond_text(s, name_id(again, "mainsail"), "{\"error\":{\"code\":500,\"message\":\"busy\"}}");
    CHECK(s.snapshot().printer_name == "Voron 2.4");
    respond_text(s, name_id(again, "fluidd"), "{\"result\":{\"namespace\":\"fluidd\",\"value\":\"Fluidd V2\"}}");
    s.on_connected();
    const auto third = s.take_outgoing();
    const Changes c = respond_text(s, name_id(third, "mainsail"), "{\"error\":{\"code\":404,\"message\":\"Key not found\"}}");
    CHECK(c.snapshot);
    CHECK(s.snapshot().printer_name == "Fluidd V2");
}

TEST("klippy disconnected notification marks the printer disconnected") {
    Session s = ready_session();
    const Changes c = feed_fixture(s, "notify_klippy_disconnected.json");
    CHECK(c.snapshot);
    CHECK(s.snapshot().klippy == KlippyState::Disconnected);
}

TEST("losing the socket resets the printer but keeps the host") {
    Session s = ready_session();
    s.set_host("voron.local");
    feed_fixture(s, "notify_printing.json");
    const Changes c = s.on_disconnected();
    CHECK(c.snapshot);
    const PrinterSnapshot& p = s.snapshot();
    CHECK(p.klippy == KlippyState::Disconnected);
    CHECK(p.job == JobState::Standby);
    CHECK(p.nozzle == 0.0f && p.layer_total == 0);
    CHECK(p.host == "voron.local");
    // The same file after a reconnect asks for its metadata again.
    s.on_connected();
    respond(s, id_for(s.take_outgoing(), "server.info"), "server_info.json");
    s.take_outgoing();
    feed_fixture(s, "notify_printing.json");
    CHECK(id_for(s.take_outgoing(), "server.files.metadata") > 0);
}

TEST("garbage and unknown frames change nothing") {
    Session s = ready_session();
    CHECK(!feed(s, "not json").snapshot);
    CHECK(!feed(s, "[1,2,3]").snapshot);
    CHECK(!feed(s, R"({"method":"notify_proc_stat_update","params":[{}]})").snapshot);
    CHECK(!feed(s, R"({"id":9999,"result":{}})").snapshot);
    CHECK(s.snapshot().klippy == KlippyState::Ready);
}

TEST("the theme entry maps onto the palette") {
    Session s;
    s.on_connected();
    const int id = id_for(s.take_outgoing(), "server.database.get_item");
    const Changes c = respond(s, id, "theme_ok.json");
    CHECK(c.palette);
    CHECK(s.palette().has_value());
    const Palette p = *s.palette();
    CHECK(p.primary == 0xFF6A00);
    CHECK(p.secondary == 0x00B4D8);
    CHECK(p.success == 0x2ECC71);
    CHECK(p.warning == 0xF1C40F);
    CHECK(p.danger == 0xE74C3C);
    CHECK(p.info == 0x3498DB);
    CHECK(p.screen_bg == 0x101418);
    CHECK(p.text == 0xECEFF4);
}

TEST("rereading an unchanged theme reports no change") {
    Session s;
    s.request_theme();
    respond(s, id_for(s.take_outgoing(), "get_item"), "theme_ok.json");
    s.request_theme();
    const Changes c = respond(s, id_for(s.take_outgoing(), "get_item"), "theme_ok.json");
    CHECK(!c.palette);
}

TEST("a missing theme entry means no HelixScreen palette") {
    Session s;
    s.request_theme();
    respond(s, id_for(s.take_outgoing(), "get_item"), "theme_ok.json");
    CHECK(s.palette().has_value());
    s.request_theme();
    const Changes c = respond(s, id_for(s.take_outgoing(), "get_item"), "theme_get.json");
    CHECK(c.palette);
    CHECK(!s.palette().has_value());
}

TEST("the captured 404 from the Voron leaves no palette") {
    Session s;
    s.on_connected();
    const Changes c = respond(s, id_for(s.take_outgoing(), "get_item"), "theme_get.json");
    CHECK(!c.palette);
    CHECK(!s.palette().has_value());
}

TEST("an unknown theme version is ignored") {
    Session s;
    s.request_theme();
    respond(s, id_for(s.take_outgoing(), "get_item"), "theme_ok.json");
    s.request_theme();
    const Changes c = respond(s, id_for(s.take_outgoing(), "get_item"), "theme_v2.json");
    CHECK(!c.palette);
    CHECK(s.palette()->primary == 0xFF6A00);
}

TEST("a transient database error keeps the palette") {
    Session s;
    s.request_theme();
    respond(s, id_for(s.take_outgoing(), "get_item"), "theme_ok.json");
    s.request_theme();
    const Changes c = respond(s, id_for(s.take_outgoing(), "get_item"), "theme_error_500.json");
    CHECK(!c.palette);
    CHECK(s.palette().has_value());
}

TEST("a theme with a bad or missing slot keeps the default for that slot") {
    Session s;
    s.request_theme();
    respond(s, id_for(s.take_outgoing(), "get_item"), "theme_partial.json");
    const Palette def;
    CHECK(s.palette()->primary == 0x112233);
    CHECK(s.palette()->danger == def.danger);
    CHECK(s.palette()->text == def.text);
}

TEST("hex colors parse strictly") {
    uint32_t v = 7;
    CHECK(parse_hex_color("#0a1B2c", v) && v == 0x0A1B2C);
    v = 7;
    CHECK(!parse_hex_color("0a1b2c", v));
    CHECK(!parse_hex_color("#0a1b2", v));
    CHECK(!parse_hex_color("#0a1b2g", v));
    CHECK(!parse_hex_color(nullptr, v));
    CHECK(v == 7);
}

TEST("a latest-value slot hands over the newest value once") {
    LatestSlot<int> slot;
    int v = 0;
    CHECK(!slot.take(v));
    slot.set(1);
    slot.set(2);
    CHECK(slot.take(v) && v == 2);
    CHECK(!slot.take(v));
    slot.set(3);
    CHECK(slot.take(v) && v == 3);
}

TEST("a time zone in the theme entry is offered as the host's, and a bad one is ignored") {
    Session s;
    s.request_theme();
    auto entry = [](const char* tz) {
        return std::string(R"({"id":ID,"result":{"namespace":"helixscreen","key":"theme","value":{"version":1,)"
                           R"("primary":"#ff6a00","tz":)") + tz + "}}}";
    };
    auto reply = [&](const std::string& json) {
        const int id = id_for(s.take_outgoing(), "get_item");
        std::string j = json;
        j.replace(j.find("ID"), 2, std::to_string(id));
        return feed(s, j.c_str());
    };
    Changes c = reply(entry("\"EST5EDT,M3.2.0,M11.1.0\""));
    CHECK(c.host_tz);
    CHECK(s.host_tz() == "EST5EDT,M3.2.0,M11.1.0");
    s.request_theme();
    c = reply(entry("\"EST5EDT,M3.2.0,M11.1.0\""));
    CHECK(!c.host_tz);  // unchanged
    s.request_theme();
    c = reply(entry("\"has spaces; rm -rf\""));
    CHECK(c.host_tz);
    CHECK(s.host_tz().empty());
    s.request_theme();
    c = reply(entry("42"));
    CHECK(!c.host_tz);
    CHECK(s.host_tz().empty());
}

TEST("the old theme entry without a time zone offers none") {
    Session s;
    s.request_theme();
    respond(s, id_for(s.take_outgoing(), "get_item"), "theme_ok.json");
    CHECK(s.host_tz().empty());
}

namespace {

std::string companion_note(const std::string& status) {
    return R"({"jsonrpc":"2.0","method":"notify_helix_companion_status","params":[)" + status + "]}";
}

const char* kMeshing =
    R"({"version":1,"phase":"BED_MESH","phase_progress":40,"phase_message":"Probing 12/25",)"
    R"("preprint_remaining_s":95,"progress":0,"eta_s":null,"layer":null,"layers":null})";
const char* kPrinting =
    R"({"version":1,"phase":null,"phase_progress":0,"phase_message":"","preprint_remaining_s":null,)"
    R"("progress":47,"eta_s":2710,"layer":112,"layers":240})";

// A session printing from the notify_printing fixture: 12% by M73, layer 4 of 30.
Session printing_session() {
    Session s = ready_session();
    feed_fixture(s, "notify_printing.json");
    s.take_outgoing();
    return s;
}

}  // namespace

TEST("connect also asks HelixScreen's plugin for the last companion status") {
    Session s;
    s.on_connected();
    const auto out = s.take_outgoing();
    CHECK(id_for(out, "\"method\":\"server.helix.companion_status\"") > 0);
}

TEST("the subscription includes idle_timeout's state") {
    std::vector<Outgoing> sent;
    ready_session(&sent);
    CHECK(contains(sent[0].text, "\"idle_timeout\":[\"state\"]"));
}

TEST("idle_timeout Printing outside a print marks the printer busy") {
    Session s = ready_session();
    Changes c = feed(s, R"({"method":"notify_status_update","params":[{"idle_timeout":{"state":"Printing"}},1]})");
    CHECK(c.snapshot);
    CHECK(s.snapshot().busy);
    feed(s, R"({"method":"notify_status_update","params":[{"idle_timeout":{"state":"Ready"}},1]})");
    CHECK(!s.snapshot().busy);
}

TEST("a companion status names the start phase and its progress") {
    Session s = printing_session();
    const Changes c = feed(s, companion_note(kMeshing));
    CHECK(c.snapshot);
    const PrinterSnapshot& p = s.snapshot();
    CHECK(p.from_helixscreen);
    CHECK(p.phase == "BED_MESH");
    CHECK(p.phase_progress == 40);
    CHECK(p.phase_message == "Probing 12/25");
    CHECK(near(p.phase_left_s, 95.0f));
}

TEST("a companion status carries HelixScreen's progress, time left and layers") {
    Session s = printing_session();
    feed(s, companion_note(kPrinting));
    const PrinterSnapshot& p = s.snapshot();
    CHECK(p.phase.empty());
    CHECK(p.phase_progress < 0);
    CHECK(p.phase_left_s < 0.0f);
    CHECK(near(p.progress, 0.47f));
    CHECK(near(p.eta_s, 2710.0f));
    CHECK(p.layer == 112 && p.layer_total == 240);
    // Moonraker's own updates keep arriving and do not override HelixScreen's figures.
    feed_fixture(s, "notify_printing.json");
    CHECK(near(s.snapshot().progress, 0.47f));
    CHECK(s.snapshot().layer == 112);
}

TEST("a companion status of another version, or not an object, is ignored") {
    Session s = printing_session();
    CHECK(!feed(s, companion_note(R"({"version":2,"phase":"HOMING","progress":5})")).snapshot);
    CHECK(!feed(s, companion_note("[1,2]")).snapshot);
    CHECK(!s.snapshot().from_helixscreen);
    CHECK(near(s.snapshot().progress, 0.12f));
}

TEST("the plugin's stored companion status applies on connect, and its absence is quiet") {
    Session s;
    s.on_connected();
    const auto out = s.take_outgoing();
    const int id = id_for(out, "server.helix.companion_status");
    respond_text(s, id, std::string(R"({"result":{"status":)") + kPrinting + "}}");
    CHECK(s.snapshot().from_helixscreen);

    Session t;
    t.on_connected();
    const int tid = id_for(t.take_outgoing(), "server.helix.companion_status");
    const Changes c = respond_text(t, tid, R"({"error":{"code":404,"message":"Method not found"}})");
    CHECK(!c.snapshot);
    CHECK(!t.snapshot().from_helixscreen);
    respond_text(t, 999, R"({"result":{"status":null}})");
    CHECK(!t.snapshot().from_helixscreen);
}

TEST("HelixScreen's figures lapse when it goes quiet, and Moonraker's take over") {
    Session s = printing_session();
    s.expire(10.0f);
    feed(s, companion_note(kPrinting));
    CHECK(!s.expire(11.0f).snapshot);  // the receipt is timed from the next call
    CHECK(!s.expire(11.0f + Session::kCompanionStaleS - 1.0f).snapshot);
    CHECK(s.snapshot().from_helixscreen);
    const Changes c = s.expire(11.0f + Session::kCompanionStaleS + 1.0f);
    CHECK(c.snapshot);
    CHECK(!s.snapshot().from_helixscreen);
    CHECK(near(s.snapshot().progress, 0.12f));
    CHECK(s.snapshot().layer == 4 && s.snapshot().layer_total == 30);
    CHECK(s.snapshot().eta_s < 0.0f);
}

TEST("a fresh companion status keeps HelixScreen's figures alive") {
    Session s = printing_session();
    feed(s, companion_note(kPrinting));
    s.expire(0.0f);
    feed(s, companion_note(kPrinting));
    s.expire(Session::kCompanionStaleS - 1.0f);
    CHECK(!s.expire(Session::kCompanionStaleS + 5.0f).snapshot);
    CHECK(s.snapshot().from_helixscreen);
}

TEST("a disconnect forgets HelixScreen's figures") {
    Session s = printing_session();
    feed(s, companion_note(kMeshing));
    s.on_disconnected();
    CHECK(!s.snapshot().from_helixscreen);
    CHECK(s.snapshot().phase.empty());
}
