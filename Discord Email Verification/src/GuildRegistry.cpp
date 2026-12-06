#include "GuildRegistry.h"

#include <iostream>
#include <fstream>
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>
#include <stdexcept>

#include "ConfigKeys.h"
#include "EnvLoader.h"
#include "StringUtils.h"

static inline std::string handleExceptions(); // JSON Exception catching
static inline std::expected<json, GuildRegistry::ConfigError> readConfigJson(); // Helper to read from file and save to json object with exception handling
static inline std::unexpected<GuildRegistry::ConfigError> fail(GuildRegistry::ConfigErrorCode code, std::string detail = ""); // std::unexpected failure return helper

static inline std::expected<void, std::string> validateGuild(json& guild, dpp::snowflake guildId); // Guild Validation helper. Return void on success and error message on failure

GuildRegistry::GuildRegistry()
{
    try
    {
        auto configResult = readConfigJson();
        if (!configResult)
            throw std::runtime_error("Failed to load config file from disk");

        auto& configJson = *configResult;

        std::lock_guard<std::mutex> lock(mMapMutex);
        for (const auto& [guildId, guild] : configJson[ConfigKeys::cGuilds].items())
        {
            // DEBUG ONLY: skip guild ids with underscore in front
            if (guildId.empty() || guildId.front() == '_') continue; // "_" prefix marks a disabled/placeholder guild

            try // Try-catch around validateGuild so .at() failures get skipped and not sen to handleExceptions
            {
                const dpp::snowflake id = ConvertJsonId(guildId);

                auto isValid = validateGuild(guild, id); // File corruption / hand-edit check
                if (!isValid)
                {
                    std::cerr << "Skipping guild " << guildId << ": " << isValid.error() << std::endl;
                    continue;
                }

                mGuildIdToConfigMap.emplace(id, ConfigPtrFromJson(guild));
            }
            catch (const std::exception& e)
            {
                std::cerr << "Skipping guild " << guildId << ": " << e.what() << std::endl;
            }
        }
    }
    catch (...)
    {
        std::cerr << handleExceptions() << std::endl;
        throw;
    }
}

// --------------------------- Public Members ---------------------------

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

static inline std::expected<std::ifstream, GuildRegistry::ConfigError> fileReadAndCheck()
{
    std::ifstream file(Env::getVar("CONFIG_FILE"));
    if (!file.is_open())
    {
        std::cerr << "Could not open the file!" << std::endl;
        return fail(GuildRegistry::ConfigErrorCode::FileReadFailure);
    }
    return file;
}

std::expected<void, GuildRegistry::ConfigError> GuildRegistry::DeleteConfig(dpp::snowflake id)
{
    std::lock_guard<std::mutex> jsonLock(mJsonMutex);
    if (!DoesGuildExist(id)) return fail(ConfigErrorCode::GuildNotFound);

    try
    {
        auto configResult = readConfigJson();
        if (!configResult) return std::unexpected(configResult.error());
        auto& configJson = *configResult;

        configJson.at(ConfigKeys::cGuilds).erase(std::to_string(static_cast<uint64_t>(id))); // Remove guild from json
        if (!WriteToConfigFile(configJson)) return fail(ConfigErrorCode::FileWriteFailure);  // Write to disk

        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
        mGuildIdToConfigMap.erase(id); // Remove guild from map

        return {};
    }
    catch (...)
    {
        std::string errorMessage = handleExceptions();
        return fail(ConfigErrorCode::JsonException, errorMessage);
    }
}

GuildRegistry::ConfigResult GuildRegistry::CreateConfig(dpp::snowflake id, const std::function<void(json&)>& create)
{
    std::lock_guard<std::mutex> jsonLock(mJsonMutex);
    return EditConfig(id, create);
}

GuildRegistry::ConfigResult GuildRegistry::UpdateConfig(dpp::snowflake id, const std::function<void(json&)>& edit)
{
    std::lock_guard<std::mutex> jsonLock(mJsonMutex);
	if (!DoesGuildExist(id)) return fail(ConfigErrorCode::GuildNotFound);

	return EditConfig(id, edit);
}

// --------------------------- Generic Helpers ---------------------------

/*
* This function takes a guild ID, opens the json file and pulls the nohlmann guild object
* Then it calls your edit function to modify the guild's JSON configuration
* After editing the json it writes to file and writes to the map with a new ConfigPtr
* All json and file failures are caught and returned to the results enum
*/
GuildRegistry::ConfigResult GuildRegistry::EditConfig(dpp::snowflake id, const std::function<void(json&)>& edit)
{
    try
    {
        auto configResult = readConfigJson();
        if (!configResult) return std::unexpected(configResult.error());
        auto& configJson = *configResult;

        auto& guild = configJson[ConfigKeys::cGuilds][std::to_string(static_cast<uint64_t>(id))];

        edit(guild); // Call the provided edit function to modify the guild's JSON configuration

        std::expected<void, std::string> guildResults = validateGuild(guild, id); // Validate all inputted guild json values and clean
        if (!guildResults) return fail(ConfigErrorCode::GuildInvalidInput, std::move(guildResults.error()));

        ConfigPtr configPtr = ConfigPtrFromJson(guild); // Construct config object with new json values
        if (!WriteToConfigFile(configJson)) return fail(ConfigErrorCode::FileWriteFailure); // Write to disk

        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
		mGuildIdToConfigMap[id] = configPtr; // Note: this acts as an insert if the guild doesn't exist before calling this function
        return configPtr;
    }
    catch (...)
    {
        std::string errorMessage = handleExceptions();
        return fail(ConfigErrorCode::JsonException, errorMessage);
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
        }
    }
    throw std::invalid_argument("AllocateMailer: unknown mailer type " + std::to_string(static_cast<int>(type)));
}

dpp::snowflake GuildRegistry::ConvertJsonId(const json& jsonItem) const
{
    return dpp::snowflake(std::stoull(jsonItem.get<std::string>()));
}

bool GuildRegistry::WriteToConfigFile(const json& configJson) const 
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

    outputFile.close();
    return outputFile.good();
}

// ===============================================================
// 
// Static Helper Functions (private to this file)
// 
// ===============================================================

static inline std::string handleExceptions() // Must be called from inside a catch block. Logs and returns a description
{
    std::string msg;
    try { throw; }
    catch (const json::parse_error&  e) { msg = std::format("JSON syntax error at byte {}: {}", e.byte, e.what()); } // Missing quotes, trailing commas
    catch (const json::out_of_range& e) { msg = std::string("Missing key: ") + e.what(); }                           // .at("key") not found
    catch (const json::type_error&   e) { msg = std::string("Type mismatch: ") + e.what(); }                         // JSON type doesn't match C++ type
    catch (const json::exception&    e) { msg = std::string("JSON error: ") + e.what(); }                            // Other nlohmann errors
    catch (const std::exception&     e) { msg = std::string("Exception: ") + e.what(); }
    catch (...) { msg = "Unknown exception"; }

    return msg;
}

static inline std::expected<json, GuildRegistry::ConfigError> readConfigJson() // May throw on bad JSON; mandatory that you call inside a try
{
    std::ifstream file(Env::getVar("CONFIG_FILE"));
    if (!file.is_open())
        return fail(GuildRegistry::ConfigErrorCode::FileReadFailure, "could not open config file");
    return json::parse(file);
}

inline std::unexpected<GuildRegistry::ConfigError> fail(GuildRegistry::ConfigErrorCode code, std::string failMsg)
{
    return std::unexpected(GuildRegistry::ConfigError{ code, std::move(failMsg) });
}

// ----------------------- validateGuild definition and Helpers -----------------------

static inline bool isControlChar(unsigned char c)
{
    return c < 0x20 || c == 0x7F;
}

// True if the string contains any ASCII control character (0x00-0x1F, or DEL 0x7F), e.g. \r, \n, \t, \0
static inline bool hasControlChars(std::string_view str)
{
    return std::any_of(str.begin(), str.end(), isControlChar);
}

static inline bool isValidDisplayName(std::string_view name)
{
    if (name.empty() || name.size() > (size_t)Mailer::Limits::cMaxDisplayNameLength) return false;
    for (unsigned char c : name)
    {
        if (isControlChar(c)) return false;
        if (c == '"' || c == '\\' || c == '<' || c == '>') return false;
    }
    return true;
}

static inline bool isValidVerifiedRole(std::string_view verifiedId, dpp::snowflake guildId)
{
    if (verifiedId.empty() || verifiedId.size() > 20) return false;             // uint64 max is 20 digits
    if (!std::all_of(verifiedId.begin(), verifiedId.end(),
                     [](unsigned char c) { return c >= '0' && c <= '9'; }))  return false; // digits only
    if (verifiedId == guildId.str()) return false; // Make sure role doesn't equal @everyone
    return true;
}

static inline std::expected<void, std::string> validateGuild(json& guild, dpp::snowflake guildId)
{
    auto& rawDomains = guild.at(ConfigKeys::cAllowedDomains);
    auto allowedDomains = Verify::NormalizeAndValidateDomainList(rawDomains.get<std::vector<std::string>>());
    if (!allowedDomains)
        return std::unexpected(allowedDomains.error());

    rawDomains = std::move(*allowedDomains); // Store the normalized version to json

    const auto verifiedId = guild.at(ConfigKeys::cVerifiedRoleId).get<std::string>();
    if (!isValidVerifiedRole(verifiedId, guildId))
        return std::unexpected("The verified role must be a specific role, not @everyone. Pick or create a role like \"Verified\".");

    auto& mailer = guild.at(ConfigKeys::cMailer);
    const std::string type = mailer.at(ConfigKeys::Mailer::cType).get<std::string>();
    if (type == "smtp")
    {
        // Trim and save to json
        auto trimField = [](json& obj, std::string_view key)
        {
            auto& field = obj.at(std::string(key));
            field = StringUtils::trimString(field.get<std::string>());
            return field.get<std::string>();
        };
        const auto username    = trimField(mailer, ConfigKeys::Mailer::SMTP::cUsername);
        const auto host        = trimField(mailer, ConfigKeys::Mailer::SMTP::cHost);
        const auto password    = trimField(mailer, ConfigKeys::Mailer::SMTP::cPassword);
        const auto displayName = trimField(mailer, ConfigKeys::Mailer::SMTP::cDisplayName);

        // SMTP Checks
        if (!Verify::IsValidEmailFormat(username)) // Use verify email rule set
            return std::unexpected("SMTP username '" + username + "' isn't a valid email address. It's used as the From address, e.g. bot@school.edu.");

        if (!Verify::NormalizeAndValidateDomain(host)) // Use verify domain rule set
            return std::unexpected("SMTP host '" + host + "' isn't a valid hostname. Use just the server name, e.g. smtp.gmail.com (no port, no https://).");

        if (hasControlChars(password) || password.empty())
            return std::unexpected("SMTP password contains invalid characters (like a line break). Try pasting it again.");

        if (!isValidDisplayName(displayName))
            return std::unexpected("Display name '" + displayName + "' can't contain quotes, backslashes, < >, or line breaks.");
    }
    return {};
}

