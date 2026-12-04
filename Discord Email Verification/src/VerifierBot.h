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
	// ---------------- Events ----------------
	void OnReady       (const dpp::ready_t& event);
	void OnGuildCreate (const dpp::guild_create_t& event);
	void OnGuildDelete (const dpp::guild_delete_t& event);
	void OnSlashCommand(const dpp::slashcommand_t& event);

	// ---------------- /help ----------------
	dpp::slashcommand BuildHelpCommand() const;
	void HandleHelp(const dpp::slashcommand_t& event);

	// ---------------- /setup ----------------
	dpp::slashcommand BuildSetupCommand() const;
	void HandleSetup(const dpp::slashcommand_t& event);

	// ---------------- /config ----------------
	dpp::slashcommand BuildConfigCommand() const;
	void HandleConfig       (const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild);
	void HandleConfigRole   (const dpp::slashcommand_t& event, dpp::command_data_option& sub);
	void HandleConfigDomains(const dpp::slashcommand_t& event, dpp::command_data_option& sub);
	void HandleConfigEmail  (const dpp::slashcommand_t& event, dpp::command_data_option& sub, const GuildRegistry::ConfigPtr& guildPtr);
	void HandleConfigShow   (const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guildPtr);

	// ---------------- /verify ----------------
	dpp::slashcommand BuildVerifyCommand() const;
	void HandleVerify(const dpp::slashcommand_t& event,  const GuildRegistry::ConfigPtr& guild);
	bool IsVerified  (const dpp::guild_member&   member, const GuildRegistry::ConfigPtr& guild) const;
	static void ReplyVerifierSubmitFail(const dpp::slashcommand_t& event, const Verify::SubmissionError& result, const std::vector<std::string>& allowedDomains);

	// ---------------- /confirm ----------------
	dpp::slashcommand BuildConfirmCommand() const;
	void HandleConfirm  (const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild);
	void AddVerifiedRole(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild);

	// ---------------- Config result replies (used by /setup and /config) ----------------
	//static std::string DescribeConfigFailure(GuildRegistry::ConfigResult result); // Describe the failure reason of a GuildRegistry::ConfigResult
	//static bool ReplyIfConfigFailed(const dpp::slashcommand_t& event, GuildRegistry::ConfigResult result,   // Event reply if GuildRegistry::ConfigResult isn't Pass
	//						 const std::string& failMsg = "");
	//static void ReplyConfigResult(const dpp::slashcommand_t& event, GuildRegistry::ConfigResult result,   // Reply with success or failure message based on GuildRegistry::ConfigResult
	//					   const std::string& successMsg, const std::string& failMsg = "");

	static std::string DescribeConfigErrorCode(GuildRegistry::ConfigErrorCode result); // Describe the failure reason of a GuildRegistry::ConfigResult
	static void ReplyConfigResult(const dpp::slashcommand_t& event, const GuildRegistry::ConfigResult& result, const std::string& successMsg, const std::string& failMsg = "");
	static bool ReplyIfConfigFailed(const dpp::slashcommand_t& event, const GuildRegistry::ConfigResult& result, const std::string& failMsg = "");
		//static void ReplyConfigResult(const dpp::slashcommand_t& event, GuildRegistry::ConfigResult result,   // Reply with success or failure message based on GuildRegistry::ConfigResult
	//							  const std::string& successMsg, const std::string& failMsg = "");

    // ---------------- Shared helpers ----------------
	static bool RequireAdminReply(const dpp::slashcommand_t& event); // Check if user has admin perms and send reply if not (return false if not admin)
	static std::vector<std::string> ParseDomains(const std::string& domains);
	static Mailer::Email ConstructEmail(std::string to, std::string_view code);

private:
	GuildRegistry mGuildRegistry;
	bool mStatus; // Disk loading errors
	dpp::cluster mBot;
	Verify mVerifier;
};

