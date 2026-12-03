// Nate Newhart - VerifierBot.h

#pragma once

#include <print> // TODO: remove all print includes
#include <format>

#include <dpp/dpp.h>
#include "EnvLoader.h"
#include "Verify.h"
#include "Mailer.h"
#include "GuildRegistry.h"

class VerifierBot
{
public:
	VerifierBot();
	bool GetStatus() const;

	void Start();
private:
	void OnGuildCreate(const dpp::guild_create_t& event);
	void OnGuildDelete(const dpp::guild_delete_t& event);
	void OnReady(const dpp::ready_t& event);

	// Slash Command Creation
	dpp::slashcommand BuildHelpCommand()    const;
	dpp::slashcommand BuildSetupCommand()   const;
	dpp::slashcommand BuildConfigCommand()  const;
	dpp::slashcommand BuildVerifyCommand()  const;
	dpp::slashcommand BuildConfirmCommand() const;

    // Slash Command Operations
	void OnSlashCommand(const dpp::slashcommand_t& event);

	void HandleHelp(const dpp::slashcommand_t& event);

	void HandleSetup(const dpp::slashcommand_t& event);
	void HandleConfig(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild);
	static std::string DescribeConfigFailure(GuildRegistry::ConfigResult result); // Describe the failure reason of a GuildRegistry::ConfigResult
	bool ReplyIfConfigFailed(const dpp::slashcommand_t& event, GuildRegistry::ConfigResult result, // Event reply if GuildRegistry::ConfigResult isn't Pass
							 const std::string& failMsg = "");
	void ReplyConfigResult(const dpp::slashcommand_t& event, GuildRegistry::ConfigResult result, // Reply to event with success or failure message based on GuildRegistry::ConfigResult
						   const std::string& successMsg, const std::string& failMsg = "");

	void HandleVerify(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild);
	bool IsVerified  (const dpp::guild_member& member, const GuildRegistry::ConfigPtr& guild) const;

	void HandleConfirm  (const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild);
	void AddVerifiedRole(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild);

	// Extra helpers
	static std::vector<std::string> ParseDomains(const std::string& domains);
	static bool RequireAdminReply(const dpp::slashcommand_t& event); // Check if user has admin perms and send discord bot reply if not (return false if not admin)
	static Mailer::Email ConstructEmail(std::string to, std::string code);
	//GuildRegistry::ConfigPtr GetGuild(dpp::snowflake id) const;

private:
	GuildRegistry mGuildRegistry;
	bool mStatus; // Disk loading errors
	dpp::cluster mBot;
	Verify mVerifier;
};

