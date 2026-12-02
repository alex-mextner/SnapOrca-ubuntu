#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace Slic3r { namespace Gateway {

// Pure decision logic for reconnecting the last printer through the connection gateway on startup.
// The GUI (GUI_App) owns the timers and RPC traffic; nothing here touches the network or wx.
namespace AutoConnect {

// Gateway connect types as accepted by action.device.connect ("LAN" / "WAN").
inline constexpr const char* kTypeLan = "LAN";
inline constexpr const char* kTypeWan = "WAN";

// Maps the "type" of a query.device.list entry (lan / wan / cloud, any case) or an already stored
// connect type to the action.device.connect type. Empty when the type is unknown.
std::string connect_type_from_device_type(const std::string& device_type);

// Finds the entry with the given sn in a query.device.list result ({"devices":[...]}).
// Returns a null json when the list is malformed or the device is absent.
nlohmann::json find_listed_device(const nlohmann::json& list_result, const std::string& serial_number);

enum class Decision {
    Connect,         // params are ready to be sent with action.device.connect
    NotListed,       // the gateway does not (yet) know the device: retry after discovery
    NeedsLogin,      // cloud device while no account is logged in: retry later
    AlreadyConnected // the gateway already reports the device as connected: nothing to do
};

struct Plan
{
    Decision       decision{Decision::NotListed};
    nlohmann::json params; // action.device.connect params, set only for Decision::Connect
};

// stored_type is the connect type recorded when the device was last connected; it is only a fallback for
// list entries without a usable "type". WAN devices need a logged-in cloud session.
Plan plan_connect(const nlohmann::json& list_result, const std::string& serial_number, const std::string& stored_type,
                  bool account_logged_in);

// True when a connect error says the gateway no longer knows the device (forgotten / unbound), as opposed to
// a transient failure such as an unreachable printer.
bool is_unknown_device_error(const std::string& message);

}}} // namespace Slic3r::Gateway::AutoConnect
