// Nate Newhart - GuildRegistry.h
// GuildRegistry object to store guildIds and per guild data

#pragma once

#include <memory>
#include <unordered_map>
#include <dpp/dpp.h>

#include "Mailer.h"
using json = nlohmann::json; // TODO: possibly remove this and clean up file

/* Multithread TODO:
* mutex which locks when pulling from map
* Map returns shared_ptr copy to GuildData
* When updating GuildData make a copy and then lock only when you std::move the shared ptr data over into the map
* When updating the map by adding a new guild mutex lock the whole block so that no threads can access map during this duration
*/

class GuildRegistry
{
public:
	struct GuildData // Per guild configuration variables
	{
		std::vector<std::string> domains;              // Valid email domains
		std::unique_ptr<const Mailer::IMailer> mailer; // Mailer object stored
		dpp::snowflake verifiedRoleId;
		Mailer::Type mailerType;                       // SMTP, Console, etc
	};

public:
	GuildRegistry();
	bool GetStatus() const;

	const GuildData& Get(dpp::snowflake guildId) const; // Return guild data given inputted guild id
	const auto& GetAll() const { return mGuildIdToConfigMap; }
	void AddGuild(dpp::snowflake event); // Add guild to JSON file and map
	void UpdateGuild(dpp::snowflake id, const GuildData& newGuildData);

private:
	std::unique_ptr<const Mailer::IMailer> AllocateMailer(const json& guildJson, Mailer::Type type) const;
	dpp::snowflake ConvertJsonId(const json& jsonItem) const;

private:
	bool mFileStatus;
	std::unordered_map<dpp::snowflake, GuildData> mGuildIdToConfigMap;
	std::mutex mMutex;
};

