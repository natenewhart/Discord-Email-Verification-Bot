#include "GuildRegistry.h"

#include <iostream>
#include <fstream>
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>

#include "EnvLoader.h"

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
    try
    {
        json data = json::parse(file);

        for (const auto& [guildId, guild] : data["guilds"].items())
        {
            // DEBUG: skip guilds with underscore infront
            if (guildId.empty() || guildId.front() == '_') continue; // "_" prefix marks a disabled/placeholder guild

            auto mailerType = Mailer::StringToType(guild["mailer"]["type"].get<std::string>());

            mGuildIdToConfigMap.emplace(ConvertJsonId(guildId), std::make_shared<const Config>(
                Config
                {
                    guild["allowedDomains"].get<std::vector<std::string>>(),
                    AllocateMailer(guild, mailerType),
                    ConvertJsonId(guild["verifiedRoleId"]),
                    mailerType
                }
            ));
        }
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

bool GuildRegistry::GetStatus() const
{
    return mFileStatus;
}

GuildRegistry::ConfigPtr GuildRegistry::Get(dpp::snowflake guildId) const
{
    std::lock_guard<std::mutex> lock(mMapMutex);
	return mGuildIdToConfigMap.at(guildId);
}

void GuildRegistry::AddGuild(dpp::snowflake event)
{
    return;
}

bool GuildRegistry::UpdateGuild(dpp::snowflake id, Config config)
{
    { // Incorrect id check
        std::lock_guard<std::mutex> mapLock(mMapMutex);
        if (mGuildIdToConfigMap.find(id) == mGuildIdToConfigMap.end()) return false;
    }

    // Update config json file
    std::unique_lock<std::mutex> jsonLock(mJsonMutex); // Lock all json file opening and editing
    std::ifstream file(Env::getVar("CONFIG_FILE"));

    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        return false;
    }
    try
    {
        // Write to json object
        json configJson = json::parse(file);

        auto& guild = configJson["guilds"][std::to_string(static_cast<uint64_t>(id))];
        guild["verifiedRoleId"] = std::to_string(static_cast<uint64_t>(config.verifiedRoleId));
        guild["allowedDomains"] = config.domains;
        guild["mailer"].clear(); // Reset mailer section incase update changes mailer type
        guild["mailer"]["type"] = Mailer::TypeToString(config.mailerType);

        switch (config.mailerType) // Mailer json switch statement
        {
        case Mailer::Type::Console:
            break;

        case Mailer::Type::SMTP:
        {
            auto mailer = dynamic_cast<const Mailer::SMTP*>(config.mailer.get()); // Retrieve mailer data

            guild["mailer"]["host"]        = mailer->GetHost();
            guild["mailer"]["port"]        = mailer->GetPort();
            guild["mailer"]["username"]    = mailer->GetUsername();
            guild["mailer"]["passwordEnv"] = mailer->GetPassword();
            guild["mailer"]["displayName"] = mailer->GetDisplayName();
            break;
        }
        }

        // Write to file
        std::ofstream outputFile(Env::getVar("CONFIG_FILE"));
        if (!outputFile.is_open())
        {
            std::cerr << "Could not open file for writing!\n";
            return false;
        }
        outputFile << std::setw(4) << configJson << '\n';
        outputFile.close();

        jsonLock.unlock();
    }
    catch (const json::parse_error& e) {
     // Triggered by invalid JSON syntax (e.g., missing quotes or trailing commas)
        std::cerr << "JSON Syntax Error: " << e.what() << '\n'
            << "Byte position of error: " << e.byte << '\n';
        return false;
    }
    catch (const json::out_of_range& e) {
     // Triggered when .at("key") cannot find the requested key
        std::cerr << "Missing Key Error: " << e.what() << '\n';
        return false;
    }
    catch (const json::type_error& e) {
     // Triggered when the JSON value type doesn't match the C++ type
        std::cerr << "Type Mismatch Error: " << e.what() << '\n';
        return false;
    }
    catch (const json::exception& e) {
     // Catch-all for any other nlohmann::json error
        std::cerr << "General JSON Error: " << e.what() << '\n';
        return false;
    }
    catch (const std::exception& e)
    {
        std::cerr << "Exception: " << e.what() << '\n';
        return false;
    }
    {
        auto entry = std::make_shared<const Config>(std::move(config));
        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock pointer swap
        mGuildIdToConfigMap[id] = std::move(entry);
    }
    return true;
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
                guildJson["mailer"]["port"].get<unsigned int>(),
                guildJson["mailer"]["username"].get<std::string>(),
                guildJson["mailer"]["passwordEnv"].get<std::string>(),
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
