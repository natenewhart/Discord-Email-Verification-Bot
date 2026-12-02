// Nate Newhart - GuildRegistry.h
// GuildRegistry object to store guildIds and per guild data

#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <functional>
#include <dpp/dpp.h>

#include "Mailer.h"
using json = nlohmann::json; // TODO: possibly remove this and clean up file

class GuildRegistry
{
public:
	struct Config // Per guild configuration variables
	{
		std::vector<std::string> domains;              // Valid email domains
		std::unique_ptr<const Mailer::IMailer> mailer; // Mailer object stored
		dpp::snowflake verifiedRoleId;
		Mailer::Type mailerType;                       // SMTP, Console, etc
	};
	using ConfigPtr = std::shared_ptr<const Config>; // Point to const Config immutable read access
	enum class UpdateResults
	{
		Pass, GuildIdNotFound, FileReadFailure, FileWriteFailure, JsonException
	};

public:
	GuildRegistry();
	bool GetStatus() const; // File load on construction status

	ConfigPtr Get(dpp::snowflake guildId) const; // Return guild data given inputted guild id
	const auto& GetAll() const { return mGuildIdToConfigMap; } // TODO: is this thread safe?
	//bool AddGuild(dpp::snowflake id, Config config);    // One time guild setup; add guild to config json file
	//bool UpdateGuild(dpp::snowflake id, Config config); // Add guild & check for existing guild id
	bool UpdateConfigFeild(dpp::snowflake id, std::string_view fieldName, std::string fieldValue); // Update specific config field in json file and map
	UpdateResults UpdateConfig(dpp::snowflake id, const std::function<void(json&)>& edit);

private:
	ConfigPtr ConstructConfigPtr(const json& guild); // ConfigPtr constructor using json data

	std::unique_ptr<const Mailer::IMailer> AllocateMailer(const json& guildJson, Mailer::Type type) const;
	dpp::snowflake ConvertJsonId(const json& jsonItem) const;

	//bool AddGuildConfig(dpp::snowflake id, Config config); // Private add guild member

	// UpdateGuild Helpers
	void UpdateJson(json& json, dpp::snowflake id, const Config& config) const; // Update json object with new config values
	void UpdateJsonMailerCases(json& guild, const Config& config) const; // Updating json object case basis for each IMailer child type
	bool WriteToConfigFile(json& configJson) const; // Write json file updates to disk
	void UpdateMapConfigPtr(dpp::snowflake id, Config config); // Allocate config unique ptr and swap into map

private:
	bool mFileStatus; // File load on construction boolean
	std::unordered_map<dpp::snowflake, ConfigPtr> mGuildIdToConfigMap;
	mutable std::mutex mMapMutex;  // Lock when accessing mGuildIdToConfigMap
	mutable std::mutex mJsonMutex; // Lock when reading and writing to json file
};

