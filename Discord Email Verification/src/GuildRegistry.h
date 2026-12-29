// Nate Newhart - GuildRegistry.h
// GuildRegistry object to store guildIds and per guild data

#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <functional>
#include <dpp/dpp.h>
#include <expected>
#include <mutex>
#include <vector>
#include <nlohmann/json.hpp>

#include "Mailer.h"
#include "Verify.h"

class GuildRegistry
{
	// ----------------- Objects & Types -----------------
public:
	struct Config // Per guild configuration variables
	{
		std::unique_ptr<Verify> verifier;              // Verify object so each server stores there own verifications, cooldowns, users
		std::vector<std::string> domains;              // Valid email domains
		std::unique_ptr<const Mailer::IMailer> mailer; // Mailer object stored
		dpp::snowflake verifiedRoleId;
	};
	using ConfigPtr = std::shared_ptr<const Config>; // Point to const Config immutable read access
	enum class ConfigErrorCode // Types of errors returned from EditConfig
	{
		FileReadFailure, FileWriteFailure, Exception, GuildInvalidInput,
		GuildNotFound,       // Returned only by UpdateConfig and indicates that the guild is non existant in the map
		GuildMissingFromFile // Loaded in memory, but its entry is gone from the config file
	};
	struct ConfigError // Error Return package for public facing EditConfig wrappers
	{
		ConfigErrorCode code;
		std::string     detail;
	};
	/* Expected value for CreateConfig, UpdateConfig return types
	*  Returns a shared ptr to updated Config data on success
	*  On failure return ConfigError object with error code + error detail */
	using ConfigResult = std::expected<ConfigPtr, ConfigError>;

	enum class ReadErrorCode { Missing, OpenFailed, ParseFailed }; // Error types for ReadConfigJson
	struct ReadError
	{
		ReadErrorCode code;
		std::string detail; // For the console only, can contain text from the config file
	};

	// ----------------- Guild Registry Implementation -----------------
public:
	GuildRegistry(); // Load guild json from file, handle errors, and validate json for corruption.

	bool DoesGuildExist(dpp::snowflake id) const; // Check if guild exists in map
	ConfigPtr Find(dpp::snowflake guildId) const; // Find and return guild data given inputted guild id, if not present return nullptr
	std::unordered_map<dpp::snowflake, ConfigPtr> GetAll() const;
	
	std::expected<void, ConfigError> DeleteConfig(dpp::snowflake id);                       // Delete guild config from map and disk. Can only run if guild exists before hand
	ConfigResult CreateConfig(dpp::snowflake id, const std::function<void(nlohmann::json&)>& create); // Create new guild config. Doesn't check for guild existance before hand
	ConfigResult UpdateConfig(dpp::snowflake id, const std::function<void(nlohmann::json&)>& edit);   // Edit config values given edit function. Will return error if guild doesn't exist when you call this

private:
	// NOT DISK THREAD SAFE: use json mutex before calling for both
	ConfigResult EditConfig(dpp::snowflake id, const std::function<void(nlohmann::json&)>& edit, bool mustExist); // Unsafe edit of guild config json file, doesn't check guilds existance but allows you to edit json data 
	std::expected<void, std::string> WriteToConfigFile(const nlohmann::json& configJson) const;					// Write json file updates to disk
	std::expected<nlohmann::json, ReadError> ReadConfigJson() const;												// Helper to read from file and save to json object with exception handling

private:
	std::unordered_map<dpp::snowflake, ConfigPtr> mGuildIdToConfigMap;
	const  std::string mConfigFileName;
	mutable std::mutex mMapMutex;         // Lock when read/writing from the unordered map
	mutable std::mutex mConfigWriteMutex; // Lock when reading and writing to json file AND config map
};

