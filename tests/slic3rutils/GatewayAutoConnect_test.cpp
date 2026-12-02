#include <catch2/catch_test_macros.hpp>

#include "slic3r/Utils/GatewayAutoConnect.hpp"
#include "slic3r/Utils/GatewayProtocol.hpp"

#include <nlohmann/json.hpp>

using namespace Slic3r::Gateway;
using namespace Slic3r::Gateway::AutoConnect;
using nlohmann::json;

namespace {

json device_list()
{
    return json{{"devices",
                 json::array({json{{"sn", "LAN-1"}, {"type", "lan"}, {"ip", "192.168.1.50"}, {"connected", false}, {"online", true}},
                              json{{"sn", "WAN-1"}, {"type", "wan"}, {"connected", false}},
                              json{{"sn", "CLOUD-1"}, {"type", "cloud"}, {"connected", false}},
                              json{{"sn", "UP-1"}, {"type", "lan"}, {"ip", "192.168.1.60"}, {"connected", true}},
                              json{{"sn", "NOTYPE-1"}, {"ip", "192.168.1.70"}}})},
                {"currentDeviceSn", ""},
                {"discovering", false}};
}

} // namespace

TEST_CASE("build_jsonrpc_request emits timeout_ms only when positive", "[gateway][protocol][auto_connect]")
{
    const json plain = build_jsonrpc_request(7, "action.device.connect", {{"type", "LAN"}});
    REQUIRE(plain.at("id") == 7);
    REQUIRE(plain.at("params").at("type") == "LAN");
    REQUIRE_FALSE(plain.contains("timeout_ms"));
    REQUIRE_FALSE(build_jsonrpc_request(7, "m", json::object(), 0).contains("timeout_ms"));

    const json timed = build_jsonrpc_request(8, "action.device.connect", {{"type", "LAN"}}, 30000);
    REQUIRE(timed.at("timeout_ms") == 30000);
    REQUIRE(timed.at("method") == "action.device.connect");
    REQUIRE(timed.at("jsonrpc") == "2.0");
}

TEST_CASE("connect_type_from_device_type maps list and stored types", "[gateway][auto_connect]")
{
    REQUIRE(connect_type_from_device_type("lan") == "LAN");
    REQUIRE(connect_type_from_device_type("LAN") == "LAN");
    REQUIRE(connect_type_from_device_type("wan") == "WAN");
    REQUIRE(connect_type_from_device_type("cloud") == "WAN");
    REQUIRE(connect_type_from_device_type("WAN") == "WAN");
    REQUIRE(connect_type_from_device_type("").empty());
    REQUIRE(connect_type_from_device_type("usb").empty());
}

TEST_CASE("find_listed_device tolerates malformed lists", "[gateway][auto_connect]")
{
    REQUIRE(find_listed_device(device_list(), "LAN-1").at("ip") == "192.168.1.50");
    REQUIRE(find_listed_device(device_list(), "MISSING").is_null());
    REQUIRE(find_listed_device(device_list(), "").is_null());
    REQUIRE(find_listed_device(json::array(), "LAN-1").is_null());
    REQUIRE(find_listed_device(json{{"devices", "x"}}, "LAN-1").is_null());
    REQUIRE(find_listed_device(json{{"devices", json::array({1, "a", nullptr})}}, "LAN-1").is_null());
}

TEST_CASE("plan_connect connects a listed LAN device with its ip", "[gateway][auto_connect]")
{
    const Plan plan = plan_connect(device_list(), "LAN-1", "LAN", false);
    REQUIRE(plan.decision == Decision::Connect);
    REQUIRE(plan.params == json{{"type", "LAN"}, {"sn", "LAN-1"}, {"ip", "192.168.1.50"}});
    REQUIRE_FALSE(plan.params.contains("pincode"));
}

TEST_CASE("plan_connect omits empty ip and uses the stored type as fallback", "[gateway][auto_connect]")
{
    const Plan plan = plan_connect(device_list(), "NOTYPE-1", "LAN", false);
    REQUIRE(plan.decision == Decision::Connect);
    REQUIRE(plan.params == json{{"type", "LAN"}, {"sn", "NOTYPE-1"}, {"ip", "192.168.1.70"}});

    REQUIRE(plan_connect(device_list(), "NOTYPE-1", "", false).decision == Decision::NotListed);
}

TEST_CASE("plan_connect skips WAN devices while no account is logged in", "[gateway][auto_connect]")
{
    for (const char* sn : {"WAN-1", "CLOUD-1"}) {
        REQUIRE(plan_connect(device_list(), sn, "WAN", false).decision == Decision::NeedsLogin);
        const Plan plan = plan_connect(device_list(), sn, "WAN", true);
        REQUIRE(plan.decision == Decision::Connect);
        REQUIRE(plan.params == json{{"type", "WAN"}, {"sn", sn}});
    }
}

TEST_CASE("plan_connect reports unknown and already connected devices", "[gateway][auto_connect]")
{
    REQUIRE(plan_connect(device_list(), "MISSING", "LAN", true).decision == Decision::NotListed);
    REQUIRE(plan_connect(json::object(), "LAN-1", "LAN", true).decision == Decision::NotListed);
    const Plan plan = plan_connect(device_list(), "UP-1", "LAN", true);
    REQUIRE(plan.decision == Decision::AlreadyConnected);
    REQUIRE(plan.params.is_null());
}

TEST_CASE("is_unknown_device_error matches the gateway forgotten-device message only", "[gateway][auto_connect]")
{
    REQUIRE(is_unknown_device_error("cmd connect LAN failed: unknown device sn=ABC"));
    REQUIRE_FALSE(is_unknown_device_error("cmd connect cancelled by newer operation"));
    REQUIRE_FALSE(is_unknown_device_error("connection timed out"));
}
