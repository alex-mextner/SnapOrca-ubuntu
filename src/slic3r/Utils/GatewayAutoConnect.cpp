#include "GatewayAutoConnect.hpp"

#include <algorithm>
#include <cctype>

namespace Slic3r { namespace Gateway { namespace AutoConnect {
namespace {

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string string_field(const nlohmann::json& object, const char* key)
{
    const auto item = object.find(key);
    return item != object.end() && item->is_string() ? item->get<std::string>() : std::string{};
}

bool bool_field(const nlohmann::json& object, const char* key)
{
    const auto item = object.find(key);
    return item != object.end() && item->is_boolean() && item->get<bool>();
}

} // namespace

std::string connect_type_from_device_type(const std::string& device_type)
{
    const std::string type = lower(device_type);
    if (type == "lan")
        return kTypeLan;
    if (type == "wan" || type == "cloud")
        return kTypeWan;
    return {};
}

nlohmann::json find_listed_device(const nlohmann::json& list_result, const std::string& serial_number)
{
    if (serial_number.empty() || !list_result.is_object())
        return nullptr;
    const auto devices = list_result.find("devices");
    if (devices == list_result.end() || !devices->is_array())
        return nullptr;
    for (const nlohmann::json& device : *devices)
        if (device.is_object() && string_field(device, "sn") == serial_number)
            return device;
    return nullptr;
}

Plan plan_connect(const nlohmann::json& list_result, const std::string& serial_number, const std::string& stored_type,
                  bool account_logged_in)
{
    const nlohmann::json device = find_listed_device(list_result, serial_number);
    if (device.is_null())
        return {Decision::NotListed, {}};
    if (bool_field(device, "connected"))
        return {Decision::AlreadyConnected, {}};

    std::string type = connect_type_from_device_type(string_field(device, "type"));
    if (type.empty())
        type = connect_type_from_device_type(stored_type);
    if (type.empty())
        return {Decision::NotListed, {}};
    if (type == kTypeWan && !account_logged_in)
        return {Decision::NeedsLogin, {}};

    nlohmann::json params{{"type", type}, {"sn", serial_number}};
    if (type == kTypeLan) {
        const std::string ip = string_field(device, "ip");
        if (!ip.empty())
            params["ip"] = ip;
    }
    return {Decision::Connect, std::move(params)};
}

bool is_unknown_device_error(const std::string& message)
{
    return lower(message).find("unknown device") != std::string::npos;
}

}}} // namespace Slic3r::Gateway::AutoConnect
