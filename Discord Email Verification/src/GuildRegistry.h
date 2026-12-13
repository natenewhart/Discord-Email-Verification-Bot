// Nate Newhart - GuildRegistry.h
// GuildRegistry object to store guildIds and per guild data

#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <functional>
#include <dpp/dpp.h>

#include "Mailer.h"
#include "Verify.h"

using json = nlohmann::json; // TODO: possibly remove this and clean up file

class GuildRegistry
{
public:
	struct Config // Per guild configuration variables
	{
		std::vector<std::string> domains;              // Valid email domains
		std::unique_ptr<const Mailer::IMailer> mailer; // Mailer object stored
		dpp::snowflake verifiedRoleId;
	};
	using ConfigPtr = std::shared_ptr<const Config>; // Point to const Config immutable read access
	enum class ConfigErrorCode // Types of errors returned from EditConfig
	{
		FileReadFailure, FileWriteFailure, Exception, GuildInvalidInput,
		GuildNotFound, GuildAlreadyExists // Custom public wrapper return types not returned by EditConfig
	};
	struct ConfigError // Error Return package for public facing EditConfig wrappers
	{
		ConfigErrorCode code;
		std::string     detail;
	};
	/* Expected value for CreateConfig, UpdateConfig return types
	*  Returns a shared ptr to updated Config data on success
	*  On failure return ConfigError object with error code + error detail
	*/
	using ConfigResult = std::expected<ConfigPtr, ConfigError>;


public:
	GuildRegistry();

	bool DoesGuildExist(dpp::snowflake id) const; // Check if guild exists in map
	ConfigPtr Find(dpp::snowflake guildId) const; // Find and return guild data given inputted guild id, if not present return nullptr
	std::unordered_map<dpp::snowflake, ConfigPtr> GetAll() const;
	std::expected<void, ConfigError> DeleteConfig(dpp::snowflake id); // Delete guild config from map and disk
	ConfigResult CreateConfig(dpp::snowflake id, const std::function<void(json&)>& create); // Create new guild config; only runs if guild doesn't exist
	ConfigResult UpdateConfig(dpp::snowflake id, const std::function<void(json&)>& edit);   // Edit config values given edit function; will not run if guild doesn't exist

private:
	// NOT DISK THREAD SAFE: use json mutex before calling
	ConfigResult EditConfig(dpp::snowflake id, const std::function<void(json&)>& edit); // Unsafe edit of guild config json file, doesn't check guilds existance but allows you to edit json data 

	ConfigPtr ConfigPtrFromJson(const json& guild); // ConfigPtr constructor using json data

	std::unique_ptr<const Mailer::IMailer> AllocateMailer(const json& guildJson, Mailer::Type type) const;
	dpp::snowflake ConvertJsonId(const json& jsonItem) const; // Convert json string to id snowflake. This will throw if the string can't be converted to usnigned int 64

	bool WriteToConfigFile(const json& configJson) const; // Write json file updates to disk

private:
	std::unordered_map<dpp::snowflake, ConfigPtr> mGuildIdToConfigMap;
	mutable std::mutex mMapMutex;  // Lock when accessing mGuildIdToConfigMap
	mutable std::mutex mJsonMutex; // Lock when reading and writing to json file
};

