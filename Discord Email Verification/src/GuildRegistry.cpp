#include "GuildRegistry.h"

#include <iostream>
#include <fstream>
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include "ConfigKeys.h"

#include "EnvLoader.h"

static inline void HandleExceptions(); // JSON Exception catching

GuildRegistry::GuildRegistry()
	: mLoadStatus(false)
{
    std::ifstream file(Env::getVar("CONFIG_FILE"));
    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        return;
    }
    try // TODO: make decision if should catch failures on release
    {
        json data = json::parse(file);
        file.close(); // TODO: is this good practice?

        std::lock_guard<std::mutex> lock(mMapMutex);
        for (const auto& [guildId, guild] : data[ConfigKeys::cGuilds].items())
        {
            // DEBUG: skip guild ids with underscore in front
            if (guildId.empty() || guildId.front() == '_') continue; // "_" prefix marks a disabled/placeholder guild

            mGuildIdToConfigMap.emplace(ConvertJsonId(guildId), ConfigPtrFromJson(guild));
        }
		mLoadStatus = true;
    }
    catch (...)
    {
        HandleExceptions();
    }
}

// --------------------------- Public Members ---------------------------

bool GuildRegistry::GetStatus() const
{
    return mLoadStatus;
}

GuildRegistry::ConfigPtr GuildRegistry::Find(dpp::snowflake guildId) const
{
    std::lock_guard<std::mutex> lock(mMapMutex);
    auto it = mGuildIdToConfigMap.find(guildId);
    if (it != mGuildIdToConfigMap.end())
        return it->second;

	return nullptr; // Fallback if guildId not found
}

std::unordered_map<dpp::snowflake, GuildRegistry::ConfigPtr> GuildRegistry::GetAll() const
{
	std::lock_guard<std::mutex> lock(mMapMutex);
    return mGuildIdToConfigMap;
}

GuildRegistry::ConfigResult GuildRegistry::CreateConfig(dpp::snowflake id, const std::function<void(json&)>& create)
{
    std::lock_guard<std::mutex> jsonLock(mJsonMutex);
    if (DoesGuildExist(id)) return ConfigResult::GuildAlreadyExists;

    return EditConfig(id, create);
}

GuildRegistry::ConfigResult GuildRegistry::UpdateConfig(dpp::snowflake id, const std::function<void(json&)>& edit)
{
    std::lock_guard<std::mutex> jsonLock(mJsonMutex);
	if (!DoesGuildExist(id)) return ConfigResult::GuildNotFound;

	return EditConfig(id, edit);
}

GuildRegistry::ConfigResult GuildRegistry::DeleteConfig(dpp::snowflake id)
{
    std::lock_guard<std::mutex> jsonLock(mJsonMutex);
    if (!DoesGuildExist(id)) return ConfigResult::GuildNotFound;

    std::ifstream file(Env::getVar("CONFIG_FILE"));
    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        return ConfigResult::FileReadFailure;
    }
    try
    {
        json configJson = json::parse(file);
        file.close();

        configJson.at(ConfigKeys::cGuilds).erase(std::to_string(static_cast<uint64_t>(id))); // Remove guild from json
        if (!WriteToConfigFile(configJson)) return ConfigResult::FileWriteFailure; // Write to disk

        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
		mGuildIdToConfigMap.erase(id); // Remove guild from map

        return ConfigResult::Pass;
    }
    catch (...)
    {
        HandleExceptions();
        return ConfigResult::JsonException;
    }
}

// --------------------------- Generic Helpers ---------------------------


/*
* Note: This is a race prone function if used publicly.
It can only tell you the state of the map during the lock, after you have checked this its state could've changed.
If you want to read the config data us .Find() method instead, which returns a pointer to the config data if it exists or nullptr if it doesn't.
*/
bool GuildRegistry::DoesGuildExist(dpp::snowflake id) const
{
    std::lock_guard<std::mutex> mapLock(mMapMutex);
    if (mGuildIdToConfigMap.find(id) == mGuildIdToConfigMap.end())
        return false;

    return true;
}

/*
* This function takes a guild ID, opens the json file and pulls the nohlmann guild object
* Then it calls your edit function to modify the guild's JSON configuration
* After editing the json it writes to file and writes to the map with a new ConfigPtr
* All json and file failures are caught and returned to the results enum
*/
GuildRegistry::ConfigResult GuildRegistry::EditConfig(dpp::snowflake id, const std::function<void(json&)>& edit)
{
    std::ifstream file(Env::getVar("CONFIG_FILE"));
    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        return ConfigResult::FileReadFailure;
    }
    try
    {
        json configJson = json::parse(file);
        file.close();
        auto& guild = configJson[ConfigKeys::cGuilds][std::to_string(static_cast<uint64_t>(id))];

        edit(guild); // Call the provided edit function to modify the guild's JSON configuration

        ConfigPtr configPtr = ConfigPtrFromJson(guild); // Construct config object with new json values
        if (!WriteToConfigFile(configJson)) return ConfigResult::FileWriteFailure; // Write to disk

        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
		mGuildIdToConfigMap[id] = std::move(configPtr); // Note: this acts as an insert if the guild doesn't exist before calling this function

        return ConfigResult::Pass;
    }
    catch (...)
    {
        HandleExceptions();
        return ConfigResult::JsonException;
    }
}

GuildRegistry::ConfigPtr GuildRegistry::ConfigPtrFromJson(const json& guild)
{
    auto mailerType = Mailer::StringToType(guild.at(ConfigKeys::cMailer).at(ConfigKeys::Mailer::cType).get<std::string>());

    return std::make_shared<const Config>(Config
    {
        guild.at(ConfigKeys::cAllowedDomains).get<std::vector<std::string>>(),
        AllocateMailer(guild, mailerType),
        ConvertJsonId(guild.at(ConfigKeys::cVerifiedRoleId)),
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
                guildJson.at(ConfigKeys::cMailer).at(ConfigKeys::Mailer::SMTP::cHost).get<std::string>(),
                std::stoul(guildJson.at(ConfigKeys::cMailer).at(ConfigKeys::Mailer::SMTP::cPort).get<std::string>()),
                guildJson.at(ConfigKeys::cMailer).at(ConfigKeys::Mailer::SMTP::cUsername).get<std::string>(),
                guildJson.at(ConfigKeys::cMailer).at(ConfigKeys::Mailer::SMTP::cPassword).get<std::string>(),
                guildJson.at(ConfigKeys::cMailer).at(ConfigKeys::Mailer::SMTP::cDisplayName).get<std::string>()
            );
            break;
        }
    }
    throw std::invalid_argument("AllocateMailer: unknown mailer type " + std::to_string(static_cast<int>(type)));
}

dpp::snowflake GuildRegistry::ConvertJsonId(const json& jsonItem) const
{
    return dpp::snowflake(std::stoull(jsonItem.get<std::string>()));
}

// --------------------------- AddGuildConfig + Helpers ---------------------------

bool GuildRegistry::WriteToConfigFile(json& configJson) const 
{
    // Lock jsonMutex before calling this function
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

// ------------------- DEBUG -------------------

static inline void HandleExceptions() // Json exception catcher
{
	try { throw; }
    catch (const json::parse_error& e) // Triggered by invalid JSON syntax (e.g., missing quotes or trailing commas)
    {
        std::cerr << "JSON Syntax Error: " << e.what() << '\n'
            << "Byte position of error: " << e.byte << '\n';
    }
    catch (const json::out_of_range& e) // Triggered when .at("key") cannot find the requested key
    {
        std::cerr << "Missing Key Error: " << e.what() << '\n';
    }
    catch (const json::type_error& e) // Triggered when the JSON value type doesn't match the C++ type
    {
        std::cerr << "Type Mismatch Error: " << e.what() << '\n';
    }
    catch (const json::exception& e) // Catch all other nlohmann::json errors
    {
        std::cerr << "General JSON Error: " << e.what() << '\n';
    }
	catch (const std::exception& e) // Catch all other standard exceptions
    {
        std::cerr << "Exception: " << e.what() << '\n';
    }
    catch (...)
    {
        std::cerr << "Unknown exception\n";
    }
}