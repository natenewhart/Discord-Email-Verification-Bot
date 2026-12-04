#include "VerifierBot.h"

#include <vector>
#include <string>
#include <sstream>
#include "ConfigKeys.h"
#include "CommandNames.h"

// Helper forward declarations
// TODO: remove this
static inline std::string joinStrings(const std::vector<std::string>& strings);

// Discord input limits for the domains list option
static constexpr int64_t cMinDomainsInputLength = 3;   // shortest valid domain: a.b
static constexpr int64_t cMaxDomainsInputLength = 500; // roughly 20 domains

VerifierBot::VerifierBot()
	: mStatus(mGuildRegistry.GetStatus())
	, mBot(Env::getVar("BOT_TOKEN"))
{
	mBot.on_log         (dpp::utility::cout_logger());
	mBot.on_guild_create([this](const dpp::guild_create_t& event) { OnGuildCreate(event);  });
	mBot.on_guild_delete([this](const dpp::guild_delete_t& event) { OnGuildDelete(event);  });
	mBot.on_ready       ([this](const dpp::ready_t& event)        { OnReady(event);        });
	mBot.on_slashcommand([this](const dpp::slashcommand_t& event) { OnSlashCommand(event); });
}

bool VerifierBot::GetStatus() const
{
	return mStatus;
}

void VerifierBot::Start()
{
	mBot.start(dpp::st_wait);
}

// ------------------- On Ready & Slash Command Creation -------------------

void VerifierBot::OnGuildCreate(const dpp::guild_create_t& event)
{
	const dpp::guild& g = event.created;
	if (mGuildRegistry.DoesGuildExist(g.id) || g.system_channel_id.empty()) return; // Check if the guild is already registered or if the system channel is not a available on said guild

	mBot.message_create(dpp::message(g.system_channel_id, // Startup message for new servers
		"Thanks for adding me! An admin needs to run `/setup` to get started:\n"
		"`/setup console` for testing, or `/setup smtp` to send real emails.\n"
		"Then members can use `/verify` and `/confirm`."));
}

void VerifierBot::OnGuildDelete(const dpp::guild_delete_t& event)
{
	if (event.deleted.is_unavailable()) return; // Ignore temporary unavailability events

	const std::string id = event.guild_id.str();
	auto result = mGuildRegistry.DeleteConfig(event.guild_id);

	if (result) // Successful deletion
	{
		mBot.log(dpp::ll_info, "Removed from guild " + id + ", config deleted.");
		return;
	}
	
	// Deletion Error Handling
	const auto& error = result.error();
	if (error.code == GuildRegistry::ConfigErrorCode::GuildNotFound)
	{
		mBot.log(dpp::ll_info, "Removed from guild " + id + " (was never set up).");
		return;
	}
	std::string errorMsg = DescribeConfigErrorCode(error.code);
	if (!error.detail.empty()) errorMsg += " (" + error.detail + ")"; // Append detailed error message that came with failure
	mBot.log(dpp::ll_error, "Removed from guild " + id + ", but deleting its config failed: " + errorMsg);
}

void VerifierBot::OnReady(const dpp::ready_t& event)
{
	if (dpp::run_once<struct register_bot_commands>())
	{
		std::vector<dpp::slashcommand> commands{ BuildHelpCommand(), BuildSetupCommand(), BuildConfigCommand(), BuildVerifyCommand(), BuildConfirmCommand() };
		for (auto& command : commands) // Set all commands to only be usable in guilds
		{
			command.set_interaction_contexts({ dpp::itc_guild });
		}
		mBot.global_bulk_command_create(commands);
	}
}

// ------------------- Slash Command Builders -------------------

dpp::slashcommand VerifierBot::BuildHelpCommand() const
{
	return dpp::slashcommand(std::string(CommandNames::cHelp), "Show how to use the bot", mBot.me.id);
}

// ---- Setup and Config SMTP Input Helpers ----

namespace
{
	struct SMTPInput // Optional SMTP input struct for parsing the /setup smtp and /config email smtp sub commands
	{                // Fields are optional because user may only provide some members and the others need to default to their original values
		std::optional<std::string> host;
		std::optional<uint64_t>    port;
		std::optional<std::string> username;
		std::optional<std::string> displayName;
		std::optional<std::string> password;
	};

	void addSMTPCommandOptions(dpp::command_option& sub, bool isRequired)
	{
		sub.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cHost), "SMTP host", isRequired)
					   .set_min_length(3).set_max_length(static_cast<int64_t>(Verify::scMaxDomainLength)))
			.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cUsername), "Login / from address", isRequired)
						.set_min_length(3).set_max_length(static_cast<int64_t>(Verify::scMaxEmailLength)))
			.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cPassword), "Password", isRequired)
						.set_min_length(1).set_max_length(Mailer::Limits::cMaxPasswordLength))
			.add_option(dpp::command_option(dpp::co_integer, std::string(CommandNames::SMTPOption::cPort), std::format("SMTP port (default {})", Mailer::Defaults::cPort), false)
						.set_min_value(Mailer::Limits::cMinPort).set_max_value(Mailer::Limits::cMaxPort))
			.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cDisplayName), "Sender name (optional)", false)
						.set_min_length(1).set_max_length(Mailer::Limits::cMaxDisplayNameLength));
	}

	inline SMTPInput parseSMTPInput(const dpp::command_data_option& sub, bool useDefaults) // Parse the smtp command options from above into SMTPInput struct
	{
		SMTPInput input;
		for (const auto& opt : sub.options) // Iterate over possible sub options
		{
			if (opt.name == CommandNames::SMTPOption::cHost)        input.host = std::get<std::string>(opt.value);
			else if (opt.name == CommandNames::SMTPOption::cPort)        input.port = std::get<int64_t>(opt.value);
			else if (opt.name == CommandNames::SMTPOption::cUsername)    input.username = std::get<std::string>(opt.value);
			else if (opt.name == CommandNames::SMTPOption::cPassword)    input.password = std::get<std::string>(opt.value);
			else if (opt.name == CommandNames::SMTPOption::cDisplayName) input.displayName = std::get<std::string>(opt.value);
		}
		// Optional default setting
		if (useDefaults)
		{
			if (!input.port)        input.port = Mailer::Defaults::cPort;
			if (!input.displayName) input.displayName = Mailer::Defaults::cDisplayName;
		}
		return input;
	}
}

static void addSMTPCommandOptions(dpp::command_option& sub, bool isRequired)
{
	sub.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cHost), "SMTP host", isRequired)
				   .set_min_length(3).set_max_length(static_cast<int64_t>(Verify::scMaxDomainLength)))
		.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cUsername), "Login / from address", isRequired)
					.set_min_length(3).set_max_length(static_cast<int64_t>(Verify::scMaxEmailLength)))
		.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cPassword), "Password", isRequired)
					.set_min_length(1).set_max_length(Mailer::Limits::cMaxPasswordLength))
		.add_option(dpp::command_option(dpp::co_integer, std::string(CommandNames::SMTPOption::cPort), std::format("SMTP port (default {})", Mailer::Defaults::cPort), false)
					.set_min_value(Mailer::Limits::cMinPort).set_max_value(Mailer::Limits::cMaxPort))
		.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::SMTPOption::cDisplayName), "Sender name (optional)", false)
					.set_min_length(1).set_max_length(Mailer::Limits::cMaxDisplayNameLength));
}

static inline SMTPInput parseSMTPInput(const dpp::command_data_option& sub, bool useDefaults) // Parse the smtp command options from above into SMTPInput struct
{
	SMTPInput input;
	for (const auto& opt : sub.options) // Iterate over possible sub options
	{
		if      (opt.name == CommandNames::SMTPOption::cHost)        input.host        = std::get<std::string>(opt.value);
		else if (opt.name == CommandNames::SMTPOption::cPort)        input.port        = std::get<int64_t>    (opt.value);
		else if (opt.name == CommandNames::SMTPOption::cUsername)    input.username	   = std::get<std::string>(opt.value);
		else if (opt.name == CommandNames::SMTPOption::cPassword)    input.password	   = std::get<std::string>(opt.value);
		else if (opt.name == CommandNames::SMTPOption::cDisplayName) input.displayName = std::get<std::string>(opt.value);
	}
	// Optional default setting
	if (useDefaults)
	{
		if (!input.port)        input.port        = Mailer::Defaults::cPort;
		if (!input.displayName) input.displayName = Mailer::Defaults::cDisplayName;
	}
	return input;
}

// TODO:
//static struct SMTPInputValidation
//{
//	bool wasValid = false;
//	std::string errorMsg;
//};
//static inline bool validateSMTPInput(const SMTPInput& input)
//{
//}

// TODO: add checker which validates if the SMTPInput struct took valid inputs from the user (early stoppage)

// ---- ----

dpp::slashcommand VerifierBot::BuildSetupCommand() const
{
	dpp::slashcommand setup(std::string(CommandNames::cSetup), "Set up the bot for this server", mBot.me.id);
	setup.set_default_permissions(dpp::p_administrator).set_dm_permission(false); // Default admin permissions

	// Options every setup command must take
	auto addShared = [](dpp::command_option& sub) -> dpp::command_option&
	{
		return sub
			.add_option(dpp::command_option(dpp::co_role, std::string(CommandNames::Setup::Option::cRole), "Role given after verifying", true))
			.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::Setup::Option::cDomains), "Allowed domains, comma separated (e.g. school.edu,uni.edu)", true)
						.set_min_length(cMinDomainsInputLength)
						.set_max_length(cMaxDomainsInputLength));
	};

	// /setup console
	dpp::command_option console(dpp::co_sub_command, std::string(CommandNames::Setup::cConsole), "Print codes to the bot console (testing)");
	addShared(console);

	// /setup smtp
	dpp::command_option smtp(dpp::co_sub_command, std::string(CommandNames::Setup::cSmtp), "Send codes by email over SMTP");
	addShared(smtp);
	addSMTPCommandOptions(smtp, true);

	setup.add_option(console).add_option(smtp);
	return setup;
}

dpp::slashcommand VerifierBot::BuildConfigCommand() const
{
	dpp::slashcommand config(std::string(CommandNames::cConfig), "Change Settings", mBot.me.id);
	config.set_default_permissions(dpp::p_administrator).set_dm_permission(false); // Default admin permissions
	config.add_option(dpp::command_option(dpp::co_sub_command, std::string(CommandNames::Config::cRole), "Change the verified role")
					  .add_option(dpp::command_option(dpp::co_role, std::string(CommandNames::Config::Option::cRole), "New verified role", true)));
	config.add_option(dpp::command_option(dpp::co_sub_command, std::string(CommandNames::Config::cDomains), "Change the allowed email domains")
					  .add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::Config::Option::cDomains), "Comma separated", true)
								  .set_min_length(cMinDomainsInputLength)
								  .set_max_length(cMaxDomainsInputLength)));
	config.add_option(dpp::command_option(dpp::co_sub_command, std::string(CommandNames::Config::cShow), "Show the current settings"));

	dpp::command_option mailerSub(dpp::co_sub_command, std::string(CommandNames::Config::cEmail), "Set the email sender");

	mailerSub.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::Config::Email::cType), "Mailer type", true)
						 .add_choice(dpp::command_option_choice("SMTP", std::string(CommandNames::Config::Email::cSMTP)))
						 .add_choice(dpp::command_option_choice("Console", std::string(CommandNames::Config::Email::cConsole))));
	addSMTPCommandOptions(mailerSub, false);

	config.add_option(mailerSub);

	return config;
}

dpp::slashcommand VerifierBot::BuildVerifyCommand() const
{
	dpp::slashcommand verify(std::string(CommandNames::cVerify), "Enter your email", mBot.me.id);
	verify.add_option(
		dpp::command_option(dpp::co_string, std::string(CommandNames::Verify::cEmail), "Your email address", true)
		.set_min_length(5)                                                // shortest valid: a@b.c
		.set_max_length(static_cast<int64_t>(Verify::scMaxEmailLength)));
	return verify;
}

dpp::slashcommand VerifierBot::BuildConfirmCommand() const
{
	dpp::slashcommand confirm(std::string(CommandNames::cConfirm), "Enter the code you received by email", mBot.me.id);
	confirm.add_option(dpp::command_option(dpp::co_string, std::string(CommandNames::Confirm::cCode), "The code from your email", true)
					   .set_min_length(static_cast<int64_t>(Verify::scCodeLength))
					   .set_max_length(static_cast<int64_t>(Verify::scCodeLength)));
	return confirm;
}

// ------------------- Slash Command Handling -------------------

void VerifierBot::OnSlashCommand(const dpp::slashcommand_t& event)
{
	const std::string name = event.command.get_command_name();

	if (name == CommandNames::cSetup)  { HandleSetup  (event); return; }
	if (name == CommandNames::cHelp)   { HandleHelp   (event); return; }

	// Everything below requires server that has been set up
	GuildRegistry::ConfigPtr guild = mGuildRegistry.Find(event.command.guild_id);
	if (!guild)
	{
		event.reply(dpp::message("This server isn't set up yet. An admin needs to run /setup.").set_flags(dpp::m_ephemeral));
		return;
	}
	if (name == CommandNames::cConfig)  { HandleConfig (event, guild); return; }
	if (name == CommandNames::cVerify)  { HandleVerify (event, guild); return; }
	if (name == CommandNames::cConfirm) { HandleConfirm(event, guild); return; }
}

void VerifierBot::HandleHelp(const dpp::slashcommand_t& event)
{
	std::string msg = std::format(
		"**How to verify**\n"
		"1. `/verify email:you@school.edu` to get a code emailed to you.\n"
		"2. `/confirm code:<your_code>` to enter it. You'll get the verified role.\n"
		"Codes expire after {} minutes.",
		Verify::scVerificationLifetime.count());

	if (event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_administrator))
	{
		msg +=
			"\n\n**Admin commands**\n"
			"`/setup console|smtp`: first-time setup (role, allowed domains, email sender) (display name and port are optional and will be set to default values if not given)\n"
			"`/config role`: change the verified role\n"
			"`/config domains`: change allowed email domains\n"
			"`/config email`: switch or update the email sender\n"
			"`/config show`: view current settings";
	}

	event.reply(dpp::message(msg).set_flags(dpp::m_ephemeral));
}

static inline void setGuildJsonSMTPMembers(json& guild, const SMTPInput& smtp)
{
	guild[ConfigKeys::cMailer][ConfigKeys::Mailer::cType] = "smtp";

	if (smtp.host)        guild[ConfigKeys::cMailer][ConfigKeys::Mailer::SMTP::cHost]        = *smtp.host;
	if (smtp.port)        guild[ConfigKeys::cMailer][ConfigKeys::Mailer::SMTP::cPort]        = std::to_string(*smtp.port);
	if (smtp.username)    guild[ConfigKeys::cMailer][ConfigKeys::Mailer::SMTP::cUsername]    = *smtp.username;
	if (smtp.password)    guild[ConfigKeys::cMailer][ConfigKeys::Mailer::SMTP::cPassword]    = *smtp.password;
	if (smtp.displayName) guild[ConfigKeys::cMailer][ConfigKeys::Mailer::SMTP::cDisplayName] = *smtp.displayName;
}

void VerifierBot::HandleSetup(const dpp::slashcommand_t& event)
{
	if (!RequireAdminReply(event)) return; // User admin check and bot reply

	dpp::command_interaction cmd = event.command.get_command_interaction();
	auto& sub = cmd.options[0];   // the sub command they picked

	//// TODO: add checks for valid input index numbers (using number is unsafe for now)
	dpp::snowflake roleId  = sub.get_value<dpp::snowflake>(0);
	std::string    domains = sub.get_value<std::string>(1);

	std::vector<std::string> domainList = ParseDomains(domains);
	auto setBaseFields = [&domainList, &roleId](json& guild) // Guild fields which are set for all mailer implementations
	{
		guild[ConfigKeys::cVerifiedRoleId] = std::to_string(static_cast<uint64_t>(roleId));
		guild[ConfigKeys::cAllowedDomains] = domainList;
	};

	GuildRegistry::ConfigResult results;
	std::string mailerDetails;

	if (sub.name == CommandNames::Setup::cConsole)
	{
		results = mGuildRegistry.CreateConfig(event.command.guild_id, [setBaseFields](json& guild)
		{
			setBaseFields(guild);
			guild[ConfigKeys::cMailer] = json::object(); // Default mailer object
			guild[ConfigKeys::cMailer][ConfigKeys::Mailer::cType] = "console";
		});
	}
	else if (sub.name == CommandNames::Setup::cSmtp)
	{
		SMTPInput smtp = parseSMTPInput(sub, true);
		results = mGuildRegistry.CreateConfig(event.command.guild_id, [setBaseFields, &smtp](json& guild)
		{
			setBaseFields(guild);
			guild[ConfigKeys::cMailer] = json::object(); // Default mailer object
			setGuildJsonSMTPMembers(guild, smtp);
		});

		mailerDetails = "\nHost: `" + *smtp.host + ":" + std::to_string(*smtp.port) + "`"
			+ "\nSending as: " + *smtp.displayName + " <" + *smtp.username + ">";
	}
	else
	{
		event.reply(dpp::message("Unknown subcommand.").set_flags(dpp::m_ephemeral));
		return;
	}

	if (ReplyIfConfigFailed(event, results)) return;

	const auto& guildPtr = *results; // Most recently updated configPtr
	std::string msg = "**Set up with " + Mailer::TypeToString(guildPtr->mailerType) + " mode.**\n"
		+ "Verified role: <@&" + guildPtr->verifiedRoleId.str() + ">\n"
		+ "Allowed domains: " + joinStrings(guildPtr->domains)
		+ mailerDetails;

	event.reply(dpp::message(msg).set_flags(dpp::m_ephemeral));
}

void VerifierBot::HandleConfig(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild)
{
	if (!RequireAdminReply(event)) return; // User admin check and bot reply

	dpp::command_interaction cmd = event.command.get_command_interaction();
	auto& sub = cmd.options[0];   // the sub command they picked

	if (sub.name == CommandNames::Config::cRole)    { HandleConfigRole   (event, sub);        return; }
	if (sub.name == CommandNames::Config::cDomains) { HandleConfigDomains(event, sub);        return; }
	if (sub.name == CommandNames::Config::cEmail)   { HandleConfigEmail  (event, sub, guild); return; }
	if (sub.name == CommandNames::Config::cShow)    { HandleConfigShow   (event, guild);      return; }

	else event.reply(dpp::message("Unknown subcommand.").set_flags(dpp::m_ephemeral)); // Fallback reply
}

void VerifierBot::HandleConfigRole(const dpp::slashcommand_t& event, dpp::command_data_option& sub)
{
	dpp::snowflake roleId = sub.get_value<dpp::snowflake>(0);
	auto results = mGuildRegistry.UpdateConfig(event.command.guild_id, [&roleId](json& guild) {guild.at(ConfigKeys::cVerifiedRoleId) = std::to_string(static_cast<uint64_t>(roleId)); });
	ReplyConfigResult(event, results, "Verified role set to <@&" + std::to_string(static_cast<uint64_t>(roleId)) + ">.");
}

void VerifierBot::HandleConfigDomains(const dpp::slashcommand_t& event, dpp::command_data_option& sub)
{
	std::vector<std::string> domainList = ParseDomains(sub.get_value<std::string>(0)); // Split "a.com, b.com" into a trimmed list, skipping empty entries
	auto results = mGuildRegistry.UpdateConfig(event.command.guild_id, [&domainList](json& guild) {guild.at(ConfigKeys::cAllowedDomains) = domainList; });
	if (ReplyIfConfigFailed(event, results)) return;
	event.reply(dpp::message("Allowed domains set to: " + joinStrings(results.value()->domains))
				 .set_flags(dpp::m_ephemeral));
}

void VerifierBot::HandleConfigEmail(const dpp::slashcommand_t& event, dpp::command_data_option& sub, const GuildRegistry::ConfigPtr& guildPtr)
{
	std::string type;
	for (const auto& opt : sub.options)
		if (opt.name == CommandNames::Config::Email::cType) type = std::get<std::string>(opt.value);

	if (type == CommandNames::Config::Email::cConsole)
	{
		// Check if user inputted smtp options with console mode
		SMTPInput extra = parseSMTPInput(sub, false);
		if (extra.host || extra.port || extra.username || extra.password || extra.displayName)
		{
			event.reply(dpp::message("Console mode doesn't use SMTP settings. Run `/config email type:Console` with no other fields.")
						.set_flags(dpp::m_ephemeral));
			return;
		}
		// Early return if user is already in console mode
		if (guildPtr->mailerType == Mailer::Type::Console) { event.reply(dpp::message("Email mode is already **console**. Nothing changed.").set_flags(dpp::m_ephemeral)); return; }

		auto results = mGuildRegistry.UpdateConfig(event.command.guild_id, [](json& guild) { guild[ConfigKeys::cMailer].clear(); guild[ConfigKeys::cMailer][ConfigKeys::Mailer::cType] = "console"; });
		ReplyConfigResult(event, results, "Email mode set to **console**. Verification codes will be printed to the bot's console instead of emailed (testing only).");
	}
	else if (type == CommandNames::Config::Email::cSMTP)
	{
		const bool switchingToSMTP = guildPtr->mailerType != Mailer::Type::SMTP; // Check if user is switching from one mailer type to smtp
		SMTPInput smtp = parseSMTPInput(sub, switchingToSMTP);

		// Early return if no change
		if (!switchingToSMTP && !smtp.host && !smtp.port && !smtp.username && !smtp.password && !smtp.displayName) { event.reply(dpp::message("Already in **SMTP** mode and no fields were given. Nothing changed.").set_flags(dpp::m_ephemeral)); return; }

		if (switchingToSMTP && (!smtp.host || !smtp.username || !smtp.password)) // Make certain fields required if switching mailer types using config
		{
			event.reply(dpp::message("Missing required SMTP fields. Host, username, and password are required when switching to SMTP from another emailing mode.")
						.set_flags(dpp::m_ephemeral));
			return;
		}

		auto results = mGuildRegistry.UpdateConfig(event.command.guild_id, [&smtp](json& guild)
		{
			setGuildJsonSMTPMembers(guild, smtp);
		});
		if (ReplyIfConfigFailed(event, results)) return;
		
		// Custom reply based on updated fields
		std::string msg = switchingToSMTP ? "Email mode switched to **SMTP**." : "**SMTP** settings updated."; // Config mailer change
		if (smtp.host)        msg += "\nHost: `" + *smtp.host + "`";
		if (smtp.port)        msg += "\nPort: `" + std::to_string(*smtp.port) + "`";
		if (smtp.username)    msg += "\nUsername: `" + *smtp.username + "`";
		if (smtp.displayName) msg += "\nDisplay name: " + *smtp.displayName;
		if (smtp.password)    msg += "\nPassword: updated";   // never print the value

		event.reply(dpp::message(msg).set_flags(dpp::m_ephemeral));
	}
	else event.reply(dpp::message("Unknown subcommand options.").set_flags(dpp::m_ephemeral)); // Fallback
}

void VerifierBot::HandleConfigShow(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guildPtr)
{
	std::string settings = "**Current settings**\n";
	settings += "Verified role: " + (guildPtr->verifiedRoleId.empty()
									 ? std::string("not set")
									 : "<@&" + std::to_string(static_cast<uint64_t>(guildPtr->verifiedRoleId)) + ">") + "\n";
	settings += "Allowed domains: " + (guildPtr->domains.empty()
									   ? std::string("none")
									   : joinStrings(guildPtr->domains)) + "\n";
	settings += "Email mode: " + Mailer::TypeToString(guildPtr->mailerType);

	event.reply(dpp::message(settings).set_flags(dpp::m_ephemeral));
}

std::string VerifierBot::DescribeConfigErrorCode(GuildRegistry::ConfigErrorCode result)
{
	switch (result)
	{
	case GuildRegistry::ConfigErrorCode::FileReadFailure:
		return "Couldn't read the settings file. Check the bot logs.";
	case GuildRegistry::ConfigErrorCode::FileWriteFailure:
		return "Couldn't save the settings file. Check the bot logs.";
	case GuildRegistry::ConfigErrorCode::JsonException:
		return "The settings data was invalid. Check the bot logs.";
	case GuildRegistry::ConfigErrorCode::GuildInvalidInput:
		return "The guild config data you inputted was invalid.";
	case GuildRegistry::ConfigErrorCode::GuildNotFound:
		return "This server isn't set up yet. Run /setup first.";
	case GuildRegistry::ConfigErrorCode::GuildAlreadyExists:
		return "This server is already set up. Run /config to edit guild settings instead.";
	default:
		return "Unknown error. Check the bot logs.";
	}
}

bool VerifierBot::ReplyIfConfigFailed(const dpp::slashcommand_t& event, const GuildRegistry::ConfigResult& result, const std::string& failMsg)
{
	if (result) return false;

	std::string msg;
	const auto& err = result.error();
	std::string errorCode = DescribeConfigErrorCode(err.code);
	msg = err.detail.empty() ? errorCode : errorCode + " (" + err.detail + ")";
	msg = failMsg.empty() ? msg : failMsg + " " + msg;

	event.reply(dpp::message(msg).set_flags(dpp::m_ephemeral));
	return true;
}

void VerifierBot::ReplyConfigResult(const dpp::slashcommand_t& event, const GuildRegistry::ConfigResult& result, const std::string& successMsg, const std::string& failMsg)
{
	if (!ReplyIfConfigFailed(event, result, failMsg))
		event.reply(dpp::message(successMsg).set_flags(dpp::m_ephemeral));
}

void VerifierBot::HandleVerify(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild)
{
	auto userId    = event.command.usr.id;
	auto userEmail = std::get<std::string>(event.get_parameter(std::string(CommandNames::Verify::cEmail)));

	if (IsVerified(event.command.member, guild)) // Pass when user already has verified role
	{
		event.reply(dpp::message("You are already verified.")
					.set_flags(dpp::m_ephemeral)); // Hidden message only to user
		return;
	}

	auto codeResults = mVerifier.SubmitUser(guild->domains, userId, userEmail);
	if (!codeResults)
	{
		ReplyVerifierSubmitFail(event, codeResults.error(), guild->domains);
		return;
	}
	event.thinking(true);

	Mailer::SendResult emailResult = guild->mailer->Send(ConstructEmail(userEmail, *codeResults));

	if (emailResult)
	{
		event.edit_original_response(dpp::message(std::format(
			"Code sent to `{}`. Check your inbox, then run `/confirm <code>`.\n"
			"Codes expire in {} minutes. If it doesn't arrive, check the address above for typos and run /verify again.",
			userEmail, Verify::scVerificationLifetime.count())));
		return;
	}
	const auto& err = emailResult.error();
	mVerifier.RemoveUser(userId);

	std::string msg;
	if (err.code == Mailer::SendErrorCode::ServerError)
	{
		mBot.log(dpp::ll_error, "SMTP send failed for guild " + event.command.guild_id.str() + ": " + err.detail);
		msg = "Couldn't send the email. Please try again later, or tell a server admin.";
	}
	else if (err.code == Mailer::SendErrorCode::UserError)
	{
		mBot.log(dpp::ll_warning, "Recipient rejected for guild " + event.command.guild_id.str() + ": " + err.detail);
		msg = "Couldn't send to `" + userEmail + "`. That address was rejected. Check it and run /verify again.";
	}
	event.edit_original_response(dpp::message(msg));
}

bool VerifierBot::IsVerified(const dpp::guild_member& member, const GuildRegistry::ConfigPtr& guild) const
{
	const auto& roles = member.get_roles();
	return std::find(roles.begin(), roles.end(), guild->verifiedRoleId) != roles.end();
}

void VerifierBot::ReplyVerifierSubmitFail(const dpp::slashcommand_t& event, const Verify::SubmissionError& result, const std::vector<std::string>& allowedDomains)
{
	std::string msg;
	switch (result.code)
	{
	case Verify::SubmissionErrorCode::DomainError:
		msg = "Only emails from " + joinStrings(allowedDomains) + " can verify here.";
		break;
	case Verify::SubmissionErrorCode::NameError:
		msg = "That doesn't look like a valid email address. Example: you@school.edu";
		break;
	case Verify::SubmissionErrorCode::CooldownFailure:
		msg = std::format("You're doing that too fast. Please wait {}s and try again.", Verify::scSubmissionCooldown.count());
		break;
	default:
		msg = "Something went wrong. Please try again.";
		break;
	}
	event.reply(dpp::message(msg).set_flags(dpp::m_ephemeral));
}

void VerifierBot::HandleConfirm(const dpp::slashcommand_t & event, const GuildRegistry::ConfigPtr& guild)
{
	auto userId = event.command.usr.id;
	std::string verificationCode = std::get<std::string>(event.get_parameter(std::string(CommandNames::Confirm::cCode)));

	Verify::ConfirmationResult result = mVerifier.ConfirmUser(userId, verificationCode);
	if (result)
	{
		AddVerifiedRole(event, guild);
		event.reply(dpp::message("Confirmation successful!").set_flags(dpp::m_ephemeral));
		return;
	}

	// Handle error types
	std::string msg;
	switch (result.error().code)
	{
	case Verify::ConfirmationErrorCode::UserNotFound:
		msg = std::format("No active code. Codes expire after {} minutes, so use /verify to start over.", Verify::scVerificationLifetime.count());
		break;
	case Verify::ConfirmationErrorCode::WrongCode:
		msg = "Incorrect code.";
		break;
	case Verify::ConfirmationErrorCode::TooManyAttempts:
		msg = "Too many attempts. Start again with /verify.";
		break;
	}
	event.reply(dpp::message(msg).set_flags(dpp::m_ephemeral));
}

void VerifierBot::AddVerifiedRole(const dpp::slashcommand_t& event, const GuildRegistry::ConfigPtr& guild)
{
	auto userId = event.command.usr.id;
	dpp::snowflake guildId = event.command.guild_id;
	dpp::snowflake verifiedRoleId = guild->verifiedRoleId;

	mBot.guild_member_add_role(guildId, userId, verifiedRoleId, [event, this](const dpp::confirmation_callback_t& callback)
	{
		if (callback.is_error())
		{
			mBot.log(dpp::ll_error, "Failed to add role: " + callback.get_error().message);
			//event.reply("Failed to add role: " + callback.get_error().message);
		}
		//else
		//{
		//	event.reply("Role added successfully!");
		//}
	});
}

// ------------------- Helpers -------------------

std::vector<std::string> VerifierBot::ParseDomains(const std::string& domains)
{
	std::vector<std::string> domainList;
	std::stringstream input(domains);
	std::string domain;
	while (std::getline(input, domain, ','))
	{
		const auto first = domain.find_first_not_of(" \t");
		if (first == std::string::npos) continue;
		const auto last = domain.find_last_not_of(" \t");
		domainList.push_back(domain.substr(first, last - first + 1));
	}
	return domainList;
}

bool VerifierBot::RequireAdminReply(const dpp::slashcommand_t& event)
{
	if (event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_administrator))
		return true;

	event.reply(dpp::message("You need Administrator to use this.").set_flags(dpp::m_ephemeral));
	return false;
}

Mailer::Email VerifierBot::ConstructEmail(std::string to, std::string_view code)
{
	Mailer::Email email;
	email.to      = std::move(to);
	email.subject = "Discord Verification Code";
	email.body = std::format("Your verification code is: {}\n\nIt expires in {} minutes.",
							 code, Verify::scVerificationLifetime.count());
	return email;
}

//GuildRegistry::ConfigPtr VerifierBot::GetGuild(dpp::snowflake id) const
//{
//	return mGuildRegistry.Get(id);
//}

inline std::string joinStrings(const std::vector<std::string>& strings)
{
	if (strings.empty())
		return {};

	std::string delimiter = ", ";

	// Work out the final size first so the string allocates only once
	std::size_t total = delimiter.size() * (strings.size() - 1);
	for (const auto& s : strings)
		total += s.size();

	std::string result;
	result.reserve(total);

	result += strings[0];
	for (std::size_t i = 1; i < strings.size(); ++i)
	{
		result += delimiter;
		result += strings[i];
	}
	return result;
}