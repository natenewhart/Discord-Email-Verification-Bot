#include "GuildRegistry.h"

#include <print>
#include <cstdio>
#include <fstream>
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <charconv>
#include <filesystem>
#include <format>
#include <expected>
#include <algorithm>
#include <optional>
#include <utility>
#include <string_view>
#include <system_error>

#include "Exceptions.h"
#include "ConfigKeys.h"
#include "EnvLoader.h"
#include "StringUtils.h"

using json = nlohmann::json;

static std::unexpected<GuildRegistry::ConfigError> failConfig(GuildRegistry::ConfigErrorCode code, std::string detail = ""); // std::unexpected failure return helper
static std::unexpected<GuildRegistry::ReadError>   failRead  (GuildRegistry::ReadErrorCode   code, std::string detail = ""); // std::unexpected read failure return helper

static json* tryFind(json& obj, std::string_view key);
static std::expected<GuildRegistry::ConfigPtr, std::string> parseGuildConfig(dpp::snowflake id, json& guild); // Parses and validates the guild json object and returns the allocated ConfigPtr upon success. Error string on failure
static std::optional<dpp::snowflake> convertJsonId(std::string_view idStr); // Convert json string to id snowflake. This will return nullopt if the string can't be converted to usnigned int 64


GuildRegistry::GuildRegistry()
    : mConfigFileName(Env::getVar("CONFIG_FILE"))
{
    auto configResult = ReadConfigJson();
    if (!configResult)
    {
        switch (configResult.error().code)
        {
        case ReadErrorCode::Missing:
            std::println(stderr, "File '{}' not found. Creating new file.", mConfigFileName);
            configResult = json::object(); // Set default value upon missing file failure
            break;

        case ReadErrorCode::ParseFailed:
            throw std::runtime_error(std::format("Config file '{}' isn't valid JSON. Fix it by hand, then restart the bot.\n{}", mConfigFileName, configResult.error().detail));
        
        default:
            throw std::runtime_error(std::format("Error while reading config file '{}' (code {}; {}).", mConfigFileName, static_cast<int>(configResult.error().code), configResult.error().detail));
        }
    }
    auto& configJson    = *configResult;
    const auto original =  configJson;

    if (!configJson.is_object())
        throw std::runtime_error(std::format("Config file must be a json object. Fix '{}' by hand.", mConfigFileName));

    if (!configJson.contains(ConfigKeys::cGuilds)) // If guilds object is non existant set to empty
    {
        configJson[ConfigKeys::cGuilds] = json::object(); // Overwrite guilds object to empty
        std::println(stderr, "Config key '{}' missing; resetting to empty guilds object.", ConfigKeys::cGuilds);
    }
    else if (!configJson.at(ConfigKeys::cGuilds).is_object())
        throw std::runtime_error(std::format("Config key '{}' must be an object. Fix '{}' by hand.", ConfigKeys::cGuilds, mConfigFileName));

    // Iterate over guilds in json file
    for (auto& [guildId, guild] : configJson.at(ConfigKeys::cGuilds).items())
    {
#ifndef NDEBUG
        if (!guildId.empty() && guildId.front() == '_') // DEBUG ONLY: skip guilds with "_" infront. In release mode these guilds will be skipped aswell but through error message instead
        {
            std::println(stderr, "Skipping guild {} (guilds with '_' prefix skipped).", guildId);
            continue;
        }
#endif
        auto id = convertJsonId(guildId); // Convert and check guild id json value
        if (!id)
        {
            std::println(stderr, "Skipping guild {} (invalid guild id).", guildId);
            continue;
        }

        auto configPtr = parseGuildConfig(*id, guild); // File corruption and outside file editing check
        if (!configPtr)                                // validation check [i.e. is the json data biding by my guild json field rules]
        {
            std::println(stderr, "Skipping guild {} (invalid settings): {}", guildId, configPtr.error());
            continue;
        }

        mGuildIdToConfigMap.emplace(id.value(), *configPtr); // Save to config hash map
    }
    if (configJson != original) // If parseGuildConfig made edits write these changes back to disk
    {
        auto results = WriteToConfigFile(configJson);
        if (!results) std::println(stderr, "Failed to save config changes made during load to '{}': {}. The bot will use the changes for now, but the file on disk is unchanged.", mConfigFileName, results.error()); // Report write errors
    }
}

// --------------------------- Public Members ---------------------------

/*  Note: This is a race prone function if used publicly.
It can only tell you the state of the map during the lock, after you have checked this its state could've changed.
If you want to read the config data us .Find() method instead, which returns a pointer to the config data if it exists or nullptr if it doesn't. */
bool GuildRegistry::DoesGuildExist(dpp::snowflake id) const
{
    std::lock_guard<std::mutex> lock(mMapMutex);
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

	return nullptr; // Fallback if guild doesn't exist in map
}

std::unordered_map<dpp::snowflake, GuildRegistry::ConfigPtr> GuildRegistry::GetAll() const
{
	std::lock_guard<std::mutex> lock(mMapMutex);
    return mGuildIdToConfigMap;
}

static std::unexpected<GuildRegistry::ConfigError> readErrorCodeToEditFailure(const std::expected<json, GuildRegistry::ReadError>& configResult, std::string_view configFileName)
{
    const auto& err = configResult.error();

    if (!err.detail.empty()) // Console only, never return this detail to Discord
        std::println(stderr, "Failed to read config file '{}': {}", configFileName, err.detail);

    switch (err.code)
    {
    case GuildRegistry::ReadErrorCode::OpenFailed:
        return failConfig(GuildRegistry::ConfigErrorCode::FileReadFailure, "Failed to load config file from disk");

    case GuildRegistry::ReadErrorCode::ParseFailed:
        return failConfig(GuildRegistry::ConfigErrorCode::FileReadFailure, "Config file isn't valid JSON");

    case GuildRegistry::ReadErrorCode::Missing:
        return failConfig(GuildRegistry::ConfigErrorCode::FileReadFailure, std::format("File '{}' could not be found", configFileName));
    }
    return failConfig(GuildRegistry::ConfigErrorCode::FileReadFailure, "Unknown read error"); // Fallback error
}

std::expected<void, GuildRegistry::ConfigError> GuildRegistry::DeleteConfig(dpp::snowflake id)
{
    std::lock_guard<std::mutex> configLock(mConfigWriteMutex);
    if (!DoesGuildExist(id)) return failConfig(ConfigErrorCode::GuildNotFound);

    // See if you can use edit config to delete the guild? instead of a seperate delete function
    auto configResult = ReadConfigJson();
    if (!configResult) return readErrorCodeToEditFailure(configResult, mConfigFileName);

    auto& configJson = *configResult;

    json* guilds = tryFind(configJson, ConfigKeys::cGuilds); // The reason we have to double check this with DoesGuildExist is because the does guild exist doesn't check the file it only checks the map in memory
    if (!guilds || !guilds->is_object())
        return failConfig(ConfigErrorCode::FileReadFailure, "Config file has no valid guilds object");

    guilds->erase(std::to_string(static_cast<uint64_t>(id))); // Remove guild from json

    auto writeResults = WriteToConfigFile(configJson); // Write to disk
    if (!writeResults) return failConfig(ConfigErrorCode::FileWriteFailure, writeResults.error());

    std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
    mGuildIdToConfigMap.erase(id); // Remove guild from map

    return {};
}

GuildRegistry::ConfigResult GuildRegistry::CreateConfig(dpp::snowflake id, const std::function<void(json&)>& create)
{
    std::lock_guard<std::mutex> lock(mConfigWriteMutex);
    return EditConfig(id, create, false);
}

GuildRegistry::ConfigResult GuildRegistry::UpdateConfig(dpp::snowflake id, const std::function<void(json&)>& edit)
{
    std::lock_guard<std::mutex> lock(mConfigWriteMutex);
	if (!DoesGuildExist(id)) return failConfig(ConfigErrorCode::GuildNotFound); // map based existance check
	return EditConfig(id, edit, true);
}

// --------------------------- Generic Helpers ---------------------------

/*
* This function takes a guild ID, opens the json file and pulls the nohlmann guild object
* Then it calls your edit function to modify the guild's JSON configuration
* After editing the json it writes to file and writes to the map with a new ConfigPtr
* All json and file failures are caught and returned to the results enum
*/
GuildRegistry::ConfigResult GuildRegistry::EditConfig(dpp::snowflake id, const std::function<void(json&)>& edit, bool mustExist)
{
    auto configResult = ReadConfigJson();
    if (!configResult) return readErrorCodeToEditFailure(configResult, mConfigFileName);

    auto& configJson = *configResult;

    json* guilds = tryFind(configJson, ConfigKeys::cGuilds);
    if (!guilds || !guilds->is_object())
        return failConfig(ConfigErrorCode::FileReadFailure, "Config file has no valid guilds object");

    const std::string guildKey = std::to_string(static_cast<uint64_t>(id));
    if (mustExist && !tryFind(*guilds, guildKey)) // If must exist is true and you can't find the guild in the json file
        return failConfig(ConfigErrorCode::GuildMissingFromFile,
            std::format("Guild {} is loaded in memory but missing from '{}'", guildKey, mConfigFileName));
    
    auto& guild = (*guilds)[guildKey]; // Inserts if the guild isn't in the file yet iff mustExist is false

    try { edit(guild); } // Call the provided edit function to modify the guild's JSON configuration
    catch (...) { return failConfig(ConfigErrorCode::Exception, Exceptions::describe()); } // Any possible throws from the edit function

    auto configPtr    = parseGuildConfig(id, guild);   // Validate all inputted guild json values and clean
    if (!configPtr) return failConfig(ConfigErrorCode::GuildInvalidInput, std::move(configPtr.error()));

    auto writeResults = WriteToConfigFile(configJson); // Write to disk
    if (!writeResults) return failConfig(ConfigErrorCode::FileWriteFailure, writeResults.error());

    std::lock_guard<std::mutex> lock(mMapMutex); // Lock for pointer swap
	mGuildIdToConfigMap[id] = *configPtr;        // Note: this acts as an insert OR overwrite depending on previous existance of that guild
    return *configPtr;
}

static std::optional<dpp::snowflake> convertJsonId(std::string_view idStr)
{
    if (idStr.length() > 1 && idStr.starts_with("0")) // Reject any id with leading zeros (e.g. "0123")
        return std::nullopt;

    uint64_t id = 0;
    const char* first = idStr.data();
    const char* last  = idStr.data() + idStr.size();

    auto [ptr, ec] = std::from_chars(first, last, id);

    if (ec != std::errc{} || ptr != last) return std::nullopt;

    return dpp::snowflake(id);
}

std::expected<void, std::string> GuildRegistry::WriteToConfigFile(const json& configJson) const 
{
    std::string fileStr;
    try { fileStr = configJson.dump(4) + '\n'; } // Convert JSON data to string
    catch (const json::exception& e)
    {
        return std::unexpected(std::format("Failed to convert config to text: {}", e.what()));
    }

    std::string tempFileName = mConfigFileName + ".temp";
    std::ofstream outputFile(tempFileName, std::ios::binary);
    if (!outputFile.is_open()) return std::unexpected(std::format("Failed when trying to open '{}'.", tempFileName)); // Check that file open worked

    outputFile.write(fileStr.data(), fileStr.size()); // Write to temp file
    
    outputFile.close();
    if (!outputFile.good()) return std::unexpected("Failed during file write."); // Validate that file write was successful

    std::filesystem::path temp   = tempFileName;
    std::filesystem::path config = mConfigFileName;

    std::error_code errorCode;
    std::filesystem::rename(temp, config, errorCode); // Swap temp file with fail
    
    if (errorCode) return std::unexpected("Failed on rename; " + errorCode.message());
    return {};
}

// ===============================================================
// 
// Static Helper Functions (private to this file)
// 
// ===============================================================

// This function is meant to open your config file, check if file read worked, and then parse to json and return
// This must be ran in a try catch block because both getVar() and json::parse() can throw exceptions
// Function returns json on success and an error code on failure
// NOTE: function will return an empty json when the file is empty instead of an empty file failure
std::expected<json, GuildRegistry::ReadError> GuildRegistry::ReadConfigJson() const
{
    std::filesystem::path filePath = mConfigFileName; 

    std::error_code ec;
    bool fileExists = std::filesystem::exists(filePath, ec);  // Non-throwing filesystem::exists overload
    if (ec)          return failRead(ReadErrorCode::OpenFailed, ec.message());
    if (!fileExists) return failRead(ReadErrorCode::Missing); // Non-existent file
    
    std::ifstream file(filePath);

    if (!file.is_open())
        return failRead(ReadErrorCode::OpenFailed, "The file exists but couldn't be opened");

    if (file.peek() == std::ifstream::traits_type::eof()) // Treat an empty file as an empty object
        return json::object();

    try { return json::parse(file); } // Try block around json::parse
    catch (const json::exception& e) { return failRead(ReadErrorCode::ParseFailed, e.what()); }
}

static std::unexpected<GuildRegistry::ConfigError> failConfig(GuildRegistry::ConfigErrorCode code, std::string failMsg)
{
    return std::unexpected(GuildRegistry::ConfigError{ code, std::move(failMsg) });
}
static std::unexpected<GuildRegistry::ReadError> failRead(GuildRegistry::ReadErrorCode code, std::string detail)
{
    return std::unexpected(GuildRegistry::ReadError{ code, std::move(detail) });
}

// ----------------------- validateGuild definition and Helpers -----------------------

// json .find() wrapper which acts as existance checker and returns the underlying object aswell
static json* tryFind(json& obj, std::string_view key)
{
    auto it = obj.find(key);
    return (it != obj.end()) ? &*it : nullptr; // Points at the value inside obj, or nullptr if the key is missing
}

// Points at the value inside obj, or nullptr if it's missing or the wrong type
template <typename T>
static T* tryGet(json& obj, std::string_view key)
{
    json* field = tryFind(obj, key);
    return field ? field->get_ptr<T*>() : nullptr;
}

// Trims a string field in place. Return pointer to field in json object upon success. Returns nullptr if it's missing or not an underlying string
static std::string* tryTrimJsonField(json& obj, std::string_view key)
{
    auto* str = tryGet<std::string>(obj, key);
    if (str) *str = StringUtils::trimString(*str);
    return str;
}

// Parse domains and edit json object with parsed domains. Return domains list on success and error message on failure
static std::expected<std::vector<std::string>, std::string> parseAllowedDomains(json& guild)
{
    json* allowedDomainsJson = tryFind(guild, ConfigKeys::cAllowedDomains);
    if (!allowedDomainsJson) return std::unexpected("The allowed domains setting is missing.");

    std::vector<std::string> rawDomains;
    try { rawDomains = allowedDomainsJson->get<std::vector<std::string>>(); } // Try to get vector of strings and fail if there is invalid data
    catch (const json::exception&) { return std::unexpected("The allowed domains setting is invalid."); }

    if (rawDomains.empty()) return rawDomains; // Early return empty domains list
    
    auto normalizedDomains = Verify::NormalizeAndValidateDomainList(rawDomains);
    if (!normalizedDomains) return std::unexpected(normalizedDomains.error());

    *allowedDomainsJson = normalizedDomains.value(); // Store the normalized version to json
    return normalizedDomains;
}

static std::expected<dpp::snowflake, std::string> parseVerifiedRoleId(dpp::snowflake guildId, json& guild)
{
    std::string* verifiedId = tryTrimJsonField(guild, ConfigKeys::cVerifiedRoleId);
    if (!verifiedId) return std::unexpected("The verified role setting is missing or invalid.");

    auto verifiedRole = convertJsonId(*verifiedId); // Validate as possible id string
    if (!verifiedRole)            return std::unexpected("The verified role is invalid.");
    if (*verifiedRole == guildId) return std::unexpected("The verified role is equal to `@everyone`. Pick a different role.");

    return *verifiedRole;
}

// ----------------------- parseMailer Helpers -----------------------

static bool isControlChar(unsigned char c)
{
    return c < 0x20 || c == 0x7F;
}

// True if the string contains any ASCII control character (0x00-0x1F, or DEL 0x7F), e.g. \r, \n, \t, \0
static bool hasControlChars(std::string_view str)
{
    return std::any_of(str.begin(), str.end(), isControlChar);
}

static bool isValidVerifiedRole(std::string_view verifiedId, dpp::snowflake guildId)
{
    if (verifiedId == guildId.str()) return false; // Make sure role doesn't equal @everyone
    if (!convertJsonId(verifiedId))  return false;
    return true;
}

static bool isValidPassword(std::string_view password)
{
    if (password.empty()) return false;
    if (hasControlChars(password)) return false;
    if (password.front() == ' ' || password.back() == ' ') return false; // No leading trailing whitespace

    return true;
}

static bool isValidDisplayName(std::string_view name)
{
    if (name.empty() || name.size() > (size_t)Mailer::Limits::cMaxDisplayNameLength) return false;
    for (unsigned char c : name)
    {
        if (isControlChar(c)) return false;
        if (c == '"' || c == '\\' || c == '<' || c == '>') return false;
    }
    return true;
}

static bool isValidSMTPPort(std::string_view portStr)
{
    auto port = convertJsonId(portStr); // Convert raw string to dpp::snowflake and validate
    if (!port) return false;

    for (uint64_t validPort : { 587, 465, 2525, 25 }) // Iterate over valid ports
        if (port.value() == validPort)
            return true;

    return false;
}

static std::expected<uint64_t, std::string> parseSMTPPort(json& mailer)
{
    std::string* portStr = tryTrimJsonField(mailer, ConfigKeys::Mailer::SMTP::cPort);
    if (!portStr) return std::unexpected("The SMTP port is missing or invalid.");

    for (uint64_t validPort : { 587, 465, 2525, 25 }) // Iterate over valid ports
        if (*portStr == std::to_string(validPort))
            return validPort;

    return std::unexpected(std::format("SMTP port `{}` isn't supported. Use 587, 465, 2525 or 25. Most providers use 587.", *portStr));
}

static std::expected<std::unique_ptr<Mailer::IMailer>, std::string> parseMailer(json& guild)
{
    json* mailerJson = tryFind(guild, ConfigKeys::cMailer);
    if (!mailerJson || !mailerJson->is_object())
        return std::unexpected("Mailer object is missing or invalid.");
    json& mailer = *mailerJson;

    std::string* type = tryTrimJsonField(mailer, ConfigKeys::Mailer::cType);
    if (!type) return std::unexpected("Mailer type field is missing or invalid.");

    if      (*type == Mailer::cConsole) return std::make_unique<Mailer::Console>();
    else if (*type == Mailer::cSMTP)
    {
        auto port = parseSMTPPort(mailer);
        if (!port) return std::unexpected(port.error());

        std::string* username = tryTrimJsonField(mailer, ConfigKeys::Mailer::SMTP::cUsername);
        if (!username) return std::unexpected("The SMTP username is missing or invalid.");
        if (!Verify::IsValidEmailFormat(*username)) // Use verify email rule set
            return std::unexpected("SMTP username '" + *username + "' isn't a valid email address. It's used as the From address, e.g. bot@school.edu.");

        std::string* host = tryTrimJsonField(mailer, ConfigKeys::Mailer::SMTP::cHost);
        if (!host) return std::unexpected("The SMTP host is missing or invalid.");
        auto normalizedHost = Verify::NormalizeAndValidateDomain(*host); // Use verify domain rule set
        if (!normalizedHost)
            return std::unexpected("SMTP host '" + *host + "' isn't a valid hostname. Use just the server name, e.g. smtp.gmail.com (no port, no https://).");
        *host = *normalizedHost; // Store the normalized version to json

        std::string* password = tryGet<std::string>(mailer, ConfigKeys::Mailer::SMTP::cPassword); // Don't trim the password; changing it would make the login fail
        if (!password) return std::unexpected("The SMTP password is missing or invalid.");
        if (!isValidPassword(*password))
            return std::unexpected("SMTP password can't be empty, start or end with a space, or contain line breaks. Try pasting it again.");

        std::string* displayName = tryTrimJsonField(mailer, ConfigKeys::Mailer::SMTP::cDisplayName);
        if (!displayName) return std::unexpected("The display name is missing or invalid.");
        if (!isValidDisplayName(*displayName))
            return std::unexpected(std::format(
                "The display name must be 1 to {} characters, with no quotes (\"), backslashes, < >, tabs or line breaks.",
                (size_t)Mailer::Limits::cMaxDisplayNameLength));

        return std::make_unique<Mailer::SMTP>(*host, *port, *username, *password, *displayName); // All checks passed, so build the mailer
    }

    return std::unexpected("Unknown mailer type '" + *type + "'. Use smtp or console."); // Fallback incorrect mailer
}

// ----------------------- validateAndCleanGuild Implementation -----------------------

static std::expected<GuildRegistry::ConfigPtr, std::string> parseGuildConfig(dpp::snowflake id, json& guild)
{
    auto normalizedDomains = parseAllowedDomains(guild);
    if (!normalizedDomains) return std::unexpected(normalizedDomains.error());

    const auto verifiedId = parseVerifiedRoleId(id, guild);
    if (!verifiedId) return std::unexpected(verifiedId.error());

    auto mailer = parseMailer(guild);
    if (!mailer) return std::unexpected(mailer.error());

    return std::make_shared<const GuildRegistry::Config>(GuildRegistry::Config
        {
            std::make_unique<Verify>(),
            std::move(*normalizedDomains),
            std::move(*mailer),
            *verifiedId
        });
}