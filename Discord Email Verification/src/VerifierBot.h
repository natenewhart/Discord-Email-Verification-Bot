// Nate Newhart - VerifierBot.h

#pragma once

#include <print> // TODO: remove all print includes
#include <format>

#include <dpp/dpp.h>
#include "EnvLoader.h"
#include "Verify.h"
#include "Mailer.h"
#include "GuildRegistry.h"

/* TODO: update commands
* 
* Create /config command
*	/config <config field name from json>
* This command should edit one config variable at a time and check that user inputted a proper name
* This will run UpdateGuild() and update 1 field at atime
* This is for guilds who already have a complete config file but want to change there implementation themselves
* 
* NOTE: a function that takes in a json str name like "verifiedRoleId" and a value and then updates the json object
* and then constructs a Config object from the json data is a better direction than my UpdateGuild implementation
* 
* Create /setup command
* This is for guilds who have just started
* this command will tell them how to input all the relevant information to get there data successfully onto the json file
* This should build out a config file and then run AddGuild() with built out config and update to disk after
* This only is run once per guild
* if the guild inputs bad data they use /config command from above to fix it
*/

class VerifierBot
{
public:
	VerifierBot();
	bool GetStatus() const;

	void Start();

private:
	void OnReady(const dpp::ready_t& event);
	void OnSlashCommand(const dpp::slashcommand_t& event);

	// Slash Commands
	void HandleVerify(const dpp::slashcommand_t& event);
	bool IsVerified(const dpp::guild_member& member) const;

	void HandleConfirm(const dpp::slashcommand_t& event);
	void AddVerifiedRole(const dpp::slashcommand_t& event);

	void HandleConfig(const dpp::slashcommand_t& event);

	static Mailer::Email ConstructEmail(std::string to, std::string code);
	GuildRegistry::ConfigPtr GetGuild(dpp::snowflake id) const;

private:
	GuildRegistry mGuildData;
	bool mStatus; // Disk loading errors
	dpp::cluster mBot;
	Verify mVerifier;
};

