#include "GuildRegistry.h"

#include <iostream>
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

#include "Exceptions.h"
#include "ConfigKeys.h"
#include "EnvLoader.h"
#include "StringUtils.h"

static std::unexpected<GuildRegistry::ConfigError> failConfig(GuildRegistry::ConfigErrorCode code, std::string detail = ""); // std::unexpected failure return helper
static std::unexpected<GuildRegistry::ReadError>   failRead  (GuildRegistry::ReadErrorCode   code, std::string detail = ""); // std::unexpected read failure return helper

static std::optional<dpp::snowflake> convertJsonId(std::string_view idStr); // Convert json string to id snowflake. This will return nullopt if the string can't be converted to usnigned int 64

GuildRegistry::GuildRegistry()
    : mConfigFileName(Env::getVar("CONFIG_FILE"))
{
    auto configResult = ReadConfigJson();
    if (!configResult)
    {
        switch (configResult.error().code)
        {
        case ReadErrorCode::OpenFailed:
            throw std::runtime_error("Failed to load config file from disk");

        case ReadErrorCode::Missing:
            std::cerr << "File '" << mConfigFileName << "' not found. Creating new file.\n";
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
        std::cerr << std::format("Config key '{}' missing; resetting to empty guilds object.\n", ConfigKeys::cGuilds);
    }
    else if (!configJson.at(ConfigKeys::cGuilds).is_object())
        throw std::runtime_error(std::format("Config key '{}' must be an object. Fix '{}' by hand.", ConfigKeys::cGuilds, mConfigFileName));

    // Iterate over guilds in json file
    for (auto& [guildId, guild] : configJson.at(ConfigKeys::cGuilds).items())
    {
        try // Try-catch around validateAndCleanGuild so .at() failures get skipped and not thrown out of constructor
        {
#ifndef NDEBUG // DEBUG ONLY: skip guilds with "_" infront. In release mode these guilds will be skipped aswell but through error message instead
            if (!guildId.empty() && guildId.front() == '_') // Skip guilds with '_' infront
            {
                std::cerr << "Skipping guild " << guildId << " (guilds with '_' prefix skipped): " << std::endl;
                continue;
            }
#endif
            auto id = convertJsonId(guildId); // Convert and check guild id json value
            if (!id)
            {
                std::cerr << "Skipping guild " << guildId << " (invalid guild id)." << std::endl;
                continue;
            }
            auto isValid = validateAndCleanGuild(*id, guild); // File corruption and outside file editing check
            if (!isValid) // validation check [i.e. is the json data biding by my guild json field rules]
            {
                std::cerr << "Skipping guild " << guildId << " (invalid settings): " << isValid.error() << std::endl;
                continue;
            }

            mGuildIdToConfigMap.emplace(id.value(), configPtrFromJson(guild));
        }
        catch (...) // [error checking, indicative of corrupted json file structure (bad .at(), json throws, etc)]
        {
            std::cerr << "Skipping guild " << guildId << " (bad guild entry): " << Exceptions::describe() << std::endl;
        }
    }
    if (configJson != original)
    {
        auto results = WriteToConfigFile(configJson);
        if (!results) std::cerr << results.error() << std::endl;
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

static std::unexpected<GuildRegistry::ConfigError> readErrorCodeToEditFailure(const std::expected<json, GuildRegistry::ReadErrorCode>& configResult, std::string_view configFileName)
{
    switch (configResult.error())
    {
    case GuildRegistry::ReadErrorCode::OpenFailed:
        return failConfig(GuildRegistry::ConfigErrorCode::FileReadFailure, "Failed to load config file from disk");

    case GuildRegistry::ReadErrorCode::Missing:
        return failConfig(GuildRegistry::ConfigErrorCode::FileReadFailure, std::format("File '{}' could not be found", configFileName));
    }
    return failConfig(GuildRegistry::ConfigErrorCode::FileReadFailure, "Unknown read error"); // Fallback error
}

std::expected<void, GuildRegistry::ConfigError> GuildRegistry::DeleteConfig(dpp::snowflake id)
{
    std::lock_guard<std::mutex> configLock(mConfigWriteMutex);
    if (!DoesGuildExist(id)) return failConfig(ConfigErrorCode::GuildNotFound);

    try
    {
        // See if you can use edit config to delete the guild? instead of a seperate delete function
        auto configResult = ReadConfigJson();
        if (!configResult) return readErrorCodeToEditFailure(configResult, mConfigFileName);

        auto& configJson = *configResult;

        configJson.at(ConfigKeys::cGuilds).erase(std::to_string(static_cast<uint64_t>(id)));       // Remove guild from json

        auto writeResults = WriteToConfigFile(configJson); // Write to disk
        if (!writeResults) return failConfig(ConfigErrorCode::FileWriteFailure, writeResults.error());

        std::lock_guard<std::mutex> mapLock(mMapMutex); // Lock for pointer swap
        mGuildIdToConfigMap.erase(id); // Remove guild from map

        return {};
    }
    catch (...)
    {
        return failConfig(ConfigErrorCode::Exception, Exceptions::describe());
    }
}

GuildRegistry::ConfigResult GuildRegistry::CreateConfig(dpp::snowflake id, const std::function<void(json&)>& create)
{
    std::lock_guard<std::mutex> lock(mConfigWriteMutex);
    return EditConfig(id, create);
}

GuildRegistry::ConfigResult GuildRegistry::UpdateConfig(dpp::snowflake id, const std::function<void(json&)>& edit)
{
    std::lock_guard<std::mutex> lock(mConfigWriteMutex);
	if (!DoesGuildExist(id)) return failConfig(ConfigErrorCode::GuildNotFound);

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
        auto configResult = ReadConfigJson();
        if (!configResult) return readErrorCodeToEditFailure(configResult, mConfigFileName);

        auto& configJson = *configResult;
        auto& guild = configJson.at(ConfigKeys::cGuilds)[std::to_string(static_cast<uint64_t>(id))]; // Use brackets here because this behaves as an insert if the guild isn't allocated yet

        edit(guild); // Call the provided edit function to modify the guild's JSON configuration

        auto guildResults = validateAndCleanGuild(id, guild); // Validate all inputted guild json values and clean
        if (!guildResults) return failConfig(ConfigErrorCode::GuildInvalidInput, std::move(guildResults.error()));

        ConfigPtr configPtr = configPtrFromJson(guild);    // Construct config object with new json values

        auto writeResults = WriteToConfigFile(configJson); // Write to disk
        if (!writeResults) return failConfig(ConfigErrorCode::FileWriteFailure, writeResults.error());

        std::lock_guard<std::mutex> lock(mMapMutex); // Lock for pointer swap
		mGuildIdToConfigMap[id] = configPtr;         // Note: this acts as an insert OR overwrite depending on previous existance of that guild
        return configPtr;
    }
    catch (...)
    {
        return failConfig(ConfigErrorCode::Exception, Exceptions::describe());
    }
}

static GuildRegistry::ConfigPtr configPtrFromJson(const json& guild)
{
    auto mailerType = Mailer::StringToType(guild.at(ConfigKeys::cMailer).at(ConfigKeys::Mailer::cType).get<std::string>());
    
    return std::make_shared<const GuildRegistry::Config>(GuildRegistry::Config
    {
        guild.at(ConfigKeys::cAllowedDomains).get<std::vector<std::string>>(),
        allocateMailer(guild, mailerType),
        convertJsonId(guild.at(ConfigKeys::cVerifiedRoleId).get_ref<const std::string&>()).value()
    });
}

static std::unique_ptr<const Mailer::IMailer> allocateMailer(const json& guildJson, Mailer::Type type)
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
    //TODO: DONT MIX ERROR TYPES. this function throws and reports errors and it should only do 1 or the other of these things so make more verbose error handling so that the goal of this funciton is explicit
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

// Trim json object string helper
static const std::string& trimJsonField(json& obj, std::string_view key) // Trim json field obj and return reference to string
{
    auto& field = obj.at(std::string(key));
    field = StringUtils::trimString(field.get<std::string>());
    return field.get_ref<const std::string&>();
};

static std::expected<void, std::string> validateAndCleanGuild(dpp::snowflake id, json& guild)
{
    // Parse Allowed Domains
    auto& allowedDomainsJson = guild.at(ConfigKeys::cAllowedDomains);
    auto rawDomains          = allowedDomainsJson.get<std::vector<std::string>>();
    if (!rawDomains.empty()) // non-empty domains list gets parsed
    {
        auto normalizedDomains = Verify::NormalizeAndValidateDomainList(rawDomains);
        if (!normalizedDomains)
            return std::unexpected(normalizedDomains.error());

        allowedDomainsJson = std::move(*normalizedDomains); // Store the normalized version to json
    }

    // Parse Verified role
    const auto& verifiedId = trimJsonField(guild, ConfigKeys::cVerifiedRoleId);
    if (!isValidVerifiedRole(verifiedId, id))
        return std::unexpected("The verified role is invalid. Pick or create a role like \"Verified\". [Make sure the role isn't @everyone]");
    
    // Parse Mailer Fields
    auto& mailer    = guild.at(ConfigKeys::cMailer);
    const auto& type = trimJsonField(mailer, ConfigKeys::Mailer::cType);
    if (type == Mailer::cSMTP)
    {
        const auto& port        = trimJsonField(mailer, ConfigKeys::Mailer::SMTP::cPort);
        const auto& username    = trimJsonField(mailer, ConfigKeys::Mailer::SMTP::cUsername);
        const auto& host        = trimJsonField(mailer, ConfigKeys::Mailer::SMTP::cHost);
        const auto& password    = mailer.at(ConfigKeys::Mailer::SMTP::cPassword).get_ref<const std::string&>(); // Don't trim password (leading and trailing white space leads to password failure
        const auto& displayName = trimJsonField(mailer, ConfigKeys::Mailer::SMTP::cDisplayName);
        
        if (!isValidSMTPPort(port))
            return std::unexpected("SMTP port '" + port + "' isn't supported. Use 587, 465, 2525 or 25. Most providers use 587.");
        
        if (!Verify::IsValidEmailFormat(username)) // Use verify email rule set
            return std::unexpected("SMTP username '" + username + "' isn't a valid email address. It's used as the From address, e.g. bot@school.edu.");

        if (!Verify::NormalizeAndValidateDomain(host)) // Use verify domain rule set
            return std::unexpected("SMTP host '" + host + "' isn't a valid hostname. Use just the server name, e.g. smtp.gmail.com (no port, no https://).");

        if (!isValidPassword(password))
            return std::unexpected("SMTP password can't be empty, start or end with a space, or contain line breaks. Try pasting it again.");

        if (!isValidDisplayName(displayName))
            return std::unexpected("Display name '" + displayName + "' can't contain quotes, backslashes, < >, or line breaks.");
    }
    else if (type != Mailer::cConsole)
        return std::unexpected("Unknown mailer type '" + type + "'. Use smtp or console.");

    return {}; // Return the dpp::snowflake version of guild id at end
}

