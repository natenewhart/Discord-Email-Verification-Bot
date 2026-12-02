#include "GuildRegistry.h"

#include <iostream>
#include <fstream>
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>

#include "EnvLoader.h"

static inline void HandleExceptions(); // JSON Exception catching

GuildRegistry::GuildRegistry()
    : mFileStatus(true) // Default file loading parameter
{
    std::lock_guard<std::mutex> lock(mJsonMutex); // TODO: is this good practice on constructor?

    std::ifstream file(Env::getVar("CONFIG_FILE"));
    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        mFileStatus = false;
    }
    try // TODO: make decision if should catch failures on release
    {
        json data = json::parse(file);
        file.close(); // TODO: is this good practice?

        std::lock_guard<std::mutex> lock(mMapMutex);
        for (const auto& [guildId, guild] : data["guilds"].items())
        {
            // DEBUG: skip guilds with underscore in front
            if (guildId.empty() || guildId.front() == '_') continue; // "_" prefix marks a disabled/placeholder guild

            mGuildIdToConfigMap.emplace(ConvertJsonId(guildId), ConstructConfigPtr(guild));
        }
    }
    catch (...)
    {
        HandleExceptions();
    }
}

// --------------------------- Public Members ---------------------------

bool GuildRegistry::GetStatus() const
{
    return mFileStatus;
}

GuildRegistry::ConfigPtr GuildRegistry::Get(dpp::snowflake guildId) const
{
    std::lock_guard<std::mutex> lock(mMapMutex);
	return mGuildIdToConfigMap.at(guildId);
}

//bool GuildRegistry::AddGuild(dpp::snowflake id, Config config)
//{
//    return AddGuildConfig(id, std::move(config));
//}
//
//bool GuildRegistry::UpdateGuild(dpp::snowflake id, Config config)
//{
//    { // Check missing ids
//        std::lock_guard<std::mutex> mapLock(mMapMutex);
//        if (mGuildIdToConfigMap.find(id) == mGuildIdToConfigMap.end()) return false;
//    }
//    return AddGuildConfig(id, std::move(config));
//}

bool GuildRegistry::UpdateConfigFeild(dpp::snowflake id, std::string_view fieldName, std::string fieldValue)
{
    { // Guilds without configs can't use config
        std::lock_guard<std::mutex> mapLock(mMapMutex);
        if (mGuildIdToConfigMap.find(id) == mGuildIdToConfigMap.end()) return false;
    }
    std::unique_lock<std::mutex> jsonLock(mJsonMutex);
    std::ifstream file(Env::getVar("CONFIG_FILE"));
    ConfigPtr configPtr = nullptr;

    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        return false;
    }
    try
    {
        json configJson = json::parse(file);
        file.close(); // TODO: is this good practice?
        auto& guild = configJson["guilds"][std::to_string(static_cast<uint64_t>(id))];

        if (guild.find(fieldName) == guild.end()) // Field valid name check
            return false;

        json parsedValue;
        if (fieldName == "allowedDomains")
        {
            parsedValue = json::parse(fieldValue, nullptr, false); // Array case ["a.com", "b.com"] 
            
            if (parsedValue.is_discarded()) // Single domain case
                parsedValue = std::vector<std::string>{ fieldValue };
        }
        else parsedValue = fieldValue; // Default string case

        guild[fieldName] = parsedValue; // Set new field value
        
        if (!WriteToConfigFile(configJson)) return false;
        jsonLock.unlock(); // Unlock after update to disk

        configPtr = ConstructConfigPtr(guild); // Construct config object with new json values

        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
        mGuildIdToConfigMap[id] = std::move(configPtr);

        return true;
    }
    catch (...)
    {
        HandleExceptions();
        return false;
    }
}

GuildRegistry::UpdateResults GuildRegistry::UpdateConfig(dpp::snowflake id, const std::function<void(json&)>& edit)
{
    // TODO: return failure details
    { // Check missing ids
        std::lock_guard<std::mutex> mapLock(mMapMutex);
        if (mGuildIdToConfigMap.find(id) == mGuildIdToConfigMap.end()) return UpdateResults::GuildIdNotFound;
    }
    std::unique_lock<std::mutex> jsonLock(mJsonMutex);
    std::ifstream file(Env::getVar("CONFIG_FILE"));
    ConfigPtr configPtr = nullptr;

    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        return UpdateResults::FileReadFailure;
    }
    try
    {
        json configJson = json::parse(file);
        file.close(); // TODO: is this good practice?
        auto& guild = configJson["guilds"][std::to_string(static_cast<uint64_t>(id))];

        edit(guild); // Edit json object

        if (!WriteToConfigFile(configJson)) return UpdateResults::FileWriteFailure;

        configPtr = ConstructConfigPtr(guild); // Construct config object with new json values

        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
        mGuildIdToConfigMap[id] = std::move(configPtr);

        return UpdateResults::Pass;
    }
    catch (...)
    {
        HandleExceptions();
        return UpdateResults::JsonException;
    }
}

// --------------------------- Generic Helpers ---------------------------

GuildRegistry::ConfigPtr GuildRegistry::ConstructConfigPtr(const json& guild)
{
    auto mailerType = Mailer::StringToType(guild["mailer"]["type"].get<std::string>());

    return std::make_shared<const Config>(Config{
        guild["allowedDomains"].get<std::vector<std::string>>(),
        AllocateMailer(guild, mailerType),
        ConvertJsonId(guild["verifiedRoleId"]),
        mailerType
    });
}

std::unique_ptr<const Mailer::IMailer> GuildRegistry::AllocateMailer(const json& guildJson, Mailer::Type type) const
{
    switch (type)
    {
        case Mailer::Type::Console:
        {
            return std::make_unique<Mailer::Console>();
            break;
        }
        case Mailer::Type::SMTP:
        {
            return std::make_unique<Mailer::SMTP>
            (
                guildJson["mailer"]["host"].get<std::string>(),
                std::stoul(guildJson["mailer"]["port"].get<std::string>()),
                guildJson["mailer"]["username"].get<std::string>(),
                guildJson["mailer"]["password"].get<std::string>(),
                guildJson["mailer"]["displayName"].get<std::string>()
            );
            break;
        }
    }
}

dpp::snowflake GuildRegistry::ConvertJsonId(const json& jsonItem) const
{
    return dpp::snowflake(std::stoull(jsonItem.get<std::string>()));
}

// --------------------------- AddGuildConfig + Helpers ---------------------------

//bool GuildRegistry::AddGuildConfig(dpp::snowflake id, Config config)
//{
//    std::unique_lock<std::mutex> jsonLock(mJsonMutex);
//    std::ifstream file(Env::getVar("CONFIG_FILE"));
//
//    if (!file.is_open())
//    {
//        std::cerr << "Could not open the file!" << std::endl;
//        return false;
//    }
//    try
//    {
//        json configJson = json::parse(file);
//        file.close(); // TODO: is this good practice?
//        UpdateJson(configJson, id, config);
//        if (!WriteToConfigFile(configJson))
//            return false;
//
//        jsonLock.unlock();
//        UpdateMapConfigPtr(id, std::move(config));
//        return true;
//    }
//    catch (...)
//    {
//        HandleExceptions();
//        return false;
//    }
//}

void GuildRegistry::UpdateJson(json& json, dpp::snowflake id, const Config& config) const
{
    // Update main fields
    auto& guild = json["guilds"][std::to_string(static_cast<uint64_t>(id))];
    guild["verifiedRoleId"] = std::to_string(static_cast<uint64_t>(config.verifiedRoleId));
    guild["allowedDomains"] = config.domains;
    guild["mailer"].clear(); // Reset mailer section incase update changes mailer type
    guild["mailer"]["type"] = Mailer::TypeToString(config.mailerType);

    // Case specific mailer fields based on mailer type
    UpdateJsonMailerCases(guild, config);
}

void GuildRegistry::UpdateJsonMailerCases(json& guild, const Config& config) const
{
    switch (config.mailerType) // Mailer json switch statement
    {
    case Mailer::Type::Console:
    {
        break;
    }
    case Mailer::Type::SMTP:
    {
        auto mailer = dynamic_cast<const Mailer::SMTP*>(config.mailer.get()); // Retrieve mailer data

        guild["mailer"]["host"] = mailer->GetHost();
        guild["mailer"]["port"] = std::to_string(mailer->GetPort());
        guild["mailer"]["username"] = mailer->GetUsername();
        guild["mailer"]["password"] = mailer->GetPassword();
        guild["mailer"]["displayName"] = mailer->GetDisplayName();
        break;
    }
    }
}

bool GuildRegistry::WriteToConfigFile(json& configJson) const
{
    std::string fileStr = configJson.dump(4) + '\n'; // Convert JSON data to string

    std::ofstream outputFile(Env::getVar("CONFIG_FILE"), std::ios::binary);
    if (!outputFile.is_open())
    {
        std::cerr << "Could not open file for writing!\n";
        return false;
    }
    outputFile.write(fileStr.data(), fileStr.size());

    bool success = outputFile.good(); // I/O Error check
    outputFile.close();
    return success;
}

void GuildRegistry::UpdateMapConfigPtr(dpp::snowflake id, Config config)
{
    auto entry = std::make_shared<const Config>(std::move(config));
    std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock pointer swap
    mGuildIdToConfigMap[id] = std::move(entry);
}

// ------------------- DEBUG -------------------

static inline void HandleExceptions() // Json exception catcher
{
    try
    {
        throw;
    }
    catch (const json::parse_error& e) {
     // Triggered by invalid JSON syntax (e.g., missing quotes or trailing commas)
        std::cerr << "JSON Syntax Error: " << e.what() << '\n'
            << "Byte position of error: " << e.byte << '\n';
    }
    catch (const json::out_of_range& e) {
     // Triggered when .at("key") cannot find the requested key
        std::cerr << "Missing Key Error: " << e.what() << '\n';
    }
    catch (const json::type_error& e) {
     // Triggered when the JSON value type doesn't match the C++ type
        std::cerr << "Type Mismatch Error: " << e.what() << '\n';
    }
    catch (const json::exception& e) {
     // Catch-all for any other nlohmann::json error
        std::cerr << "General JSON Error: " << e.what() << '\n';
    }
    catch (const std::exception& e)
    {
        std::cerr << "Exception: " << e.what() << '\n';
    }
}