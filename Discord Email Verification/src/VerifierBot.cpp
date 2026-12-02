#include "VerifierBot.h"

#include <vector>
#include <string>
#include <sstream>

// Helper forward declarations
// TODO: remove this
static inline std::string joinStrings(const std::vector<std::string>& strings);

VerifierBot::VerifierBot()
	: mStatus(mGuildData.GetStatus())
	, mBot(Env::getVar("BOT_TOKEN"))
{
	mBot.on_log(dpp::utility::cout_logger());
	mBot.on_ready([this](const dpp::ready_t& event) { OnReady(event); });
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

// ------------------- Main -------------------

void VerifierBot::OnReady(const dpp::ready_t& event)
{
	if (dpp::run_once<struct register_bot_commands>())
	{
		// TODO: make sure that the verify input has 254 character max or whatever
		// limit the confirm max to the 6 digit code limit. Also make the constants in Verify.h accessable somehow publicly idk
		dpp::slashcommand verify("verify", "Enter your email", mBot.me.id);
		verify.add_option(dpp::command_option(dpp::co_string, "email", "Your email address", true));

		dpp::slashcommand confirm("confirm", "Enter the code you received by email", mBot.me.id);
		confirm.add_option(dpp::command_option(dpp::co_string, "code", "The code from your email", true));

		dpp::slashcommand config("config", "Change Settings", mBot.me.id);
		config.set_default_permissions(dpp::p_administrator).set_dm_permission(false); // Default admin permissions
		config.add_option(dpp::command_option(dpp::co_sub_command, "role", "Change the verified role")
						  .add_option(dpp::command_option(dpp::co_role, "role", "New verified role", true)));
		config.add_option(dpp::command_option(dpp::co_sub_command, "domains", "Change the allowed email domains")
						  .add_option(dpp::command_option(dpp::co_string, "domains", "Comma separated", true)));
		config.add_option(dpp::command_option(dpp::co_sub_command, "show", "Show the current settings"));

		dpp::command_option mailerSub(dpp::co_sub_command, "email", "Set the email sender");

		mailerSub.add_option(dpp::command_option(dpp::co_string, "type", "Mailer type", true)
							 .add_choice(dpp::command_option_choice("SMTP", std::string("smtp")))
							 .add_choice(dpp::command_option_choice("Console", std::string("console"))));
		                     
		mailerSub.add_option(dpp::command_option(dpp::co_string, "host", "SMTP host", false));
		mailerSub.add_option(dpp::command_option(dpp::co_integer, "port", "SMTP port (default value 587)", false)
							 .set_min_value(1).set_max_value(65535));
		mailerSub.add_option(dpp::command_option(dpp::co_string, "username", "Login / from address", false));
		mailerSub.add_option(dpp::command_option(dpp::co_string, "display_name", "Sender name (optional)", false));
		mailerSub.add_option(dpp::command_option(dpp::co_string, "password", "Password", false));
		config.add_option(mailerSub);


		const std::vector<dpp::slashcommand> commands{ verify, confirm, config };

		// TODO: bulk command create not per guild; this is placeholder for faster debugging
		for (const auto& [id, _] : mGuildData.GetAll()) // Add guild commands to each guild
			mBot.guild_bulk_command_create(commands, dpp::snowflake(id));
	}
}

void VerifierBot::OnSlashCommand(const dpp::slashcommand_t & event)
{
	const std::string name = event.command.get_command_name();
	if (name == "verify")  HandleVerify(event);
	if (name == "confirm") HandleConfirm(event);
	if (name == "config")  HandleConfig(event);
}

void VerifierBot::HandleVerify(const dpp::slashcommand_t& event)
{
	auto userId = event.command.usr.id;
	auto userEmail = std::get<std::string>(event.get_parameter("email"));

	if (IsVerified(event.command.member)) // Pass when user already has verified role
	{
		event.reply(dpp::message("You are already verified.")
					.set_flags(dpp::m_ephemeral)); // Hidden message only to user
		return;
	}

	std::string verificationCode = "fallback"; // Verification code given by SubmitUser
	switch (mVerifier.SubmitUser(GetGuild(event.command.guild_id)->domains, userId, userEmail, verificationCode))
	{
	case Verify::SubmissionResults::Pass:
	{
		event.thinking(true);

		Mailer::SendResult emailResult = GetGuild(event.command.guild_id)->mailer->Send(ConstructEmail(userEmail, verificationCode));

		if (emailResult.sendStatus == Mailer::SendStatus::Pass)
		{
			event.edit_original_response(dpp::message(
				"Check your inbox, then run /confirm <code>. If it doesn't arrive in a few minutes, "
				"check the spelling of your address and run /verify again."));
		}
		else // TODO: take user and server errors handled differently from mailer
		{
			mVerifier.RemoveUser(userId);
			mBot.log(dpp::ll_error, "email send failed: " + emailResult.errorMessage);
			event.edit_original_response(dpp::message(
				"Couldn't send the email. Please try again later."));
		}
		break;
	}
	case Verify::SubmissionResults::CooldownFailure:
		event.reply(dpp::message("Verification cooldown, wait 20s between /verify calls")
					.set_flags(dpp::m_ephemeral)); // Hidden message only to user
		break;
	case Verify::SubmissionResults::EmailDomainError:
		event.reply(dpp::message("Verification Failure: email domain is invalid")
					.set_flags(dpp::m_ephemeral)); // Hidden message only to user
		break;
	case Verify::SubmissionResults::EmailNameError:
		event.reply(dpp::message("Verification Failure: email name error")
					.set_flags(dpp::m_ephemeral)); // Hidden message only to user
		break;
	}
}

bool VerifierBot::IsVerified(const dpp::guild_member& member) const
{
	const auto& roles = member.get_roles();
	return std::find(roles.begin(), roles.end(), GetGuild(member.guild_id)->verifiedRoleId) != roles.end();
}

void VerifierBot::HandleConfirm(const dpp::slashcommand_t & event)
{
	auto userId = event.command.usr.id;
	std::string verificationCode = std::get<std::string>(event.get_parameter("code"));

	switch (mVerifier.ConfirmUser(userId, verificationCode))
	{
	case Verify::ConfirmationResults::Pass: // TODO: add roll creation here for passing
	{
		event.reply(dpp::message("Confirmation successful!").set_flags(dpp::m_ephemeral));
		AddVerifiedRole(event);
		break;
	}
	case Verify::ConfirmationResults::UserNotFound:
		event.reply(dpp::message("No active code. Codes expire after 3 minutes, so use /verify to start over.")
					.set_flags(dpp::m_ephemeral));
		break;
	case Verify::ConfirmationResults::WrongCode:
		event.reply(dpp::message("Incorrect code.").set_flags(dpp::m_ephemeral));
		break;
	case Verify::ConfirmationResults::TooManyAttempts:
		event.reply(dpp::message("Too many attempts. Start again with /verify.")
					.set_flags(dpp::m_ephemeral));
		break;
	}
}

void VerifierBot::AddVerifiedRole(const dpp::slashcommand_t& event)
{
	auto userId = event.command.usr.id;
	dpp::snowflake guildId = event.command.guild_id;
	dpp::snowflake verifiedRoleId = GetGuild(guildId)->verifiedRoleId; // Replace with your Role ID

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

void VerifierBot::HandleConfig(const dpp::slashcommand_t& event)
{
	// Check if user is admin
	dpp::permission perms = event.command.get_resolved_permission(event.command.usr.id);
	if (!perms.can(dpp::p_administrator))
	{
		event.reply(dpp::message("You need Administrator to use this.").set_flags(dpp::m_ephemeral));
		return;
	}

	dpp::command_interaction cmd = event.command.get_command_interaction();
	auto& sub = cmd.options[0];   // the sub command they picked

	if (sub.name == "role")
	{
		dpp::snowflake roleId = sub.get_value<dpp::snowflake>(0);
		auto results = mGuildData.UpdateConfig(event.command.guild_id, [&roleId](json& guild) {guild.at("verifiedRoleId") = std::to_string(static_cast<uint64_t>(roleId)); });

		event.reply(dpp::message((results == GuildRegistry::UpdateResults::Pass)
			? "Verified role set to <@&" + std::to_string(static_cast<uint64_t>(roleId)) + ">."
			: "Couldn't update the verified role. Check the bot logs.")
			.set_flags(dpp::m_ephemeral));
	}
	else if (sub.name == "domains")
	{
		// Split "a.com, b.com" into a trimmed list, skipping empty entries
		std::vector<std::string> domainList;
		std::stringstream input(sub.get_value<std::string>(0));
		std::string domain;
		while (std::getline(input, domain, ','))
		{
			const auto first = domain.find_first_not_of(" \t");
			if (first == std::string::npos) continue;
			const auto last = domain.find_last_not_of(" \t");
			domainList.push_back(domain.substr(first, last - first + 1));
		}
		if (domainList.empty())
		{
			event.reply(dpp::message("No domains given. Example: /config domains school.edu, example.com")
						.set_flags(dpp::m_ephemeral));
			return;
		}

		// UpdateConfigFeild parses allowedDomains as a JSON array
		auto results = mGuildData.UpdateConfig(event.command.guild_id, [&domainList](json& guild) {guild.at("allowedDomains") = domainList; });

		event.reply(dpp::message((results == GuildRegistry::UpdateResults::Pass)
			? "Allowed domains set to: " + joinStrings(domainList)
			: "Couldn't update the allowed domains. Check the bot logs.")
			.set_flags(dpp::m_ephemeral));
	}
	else if (sub.name == "email")
	{
		std::string type;
		for (const auto& opt : sub.options)
			if (opt.name == "type") type = std::get<std::string>(opt.value);

		if (type == "console")
		{
			auto results = mGuildData.UpdateConfig(event.command.guild_id, [](json& guild) { guild["mailer"].clear(); guild["mailer"]["type"] = "console"; });

			event.reply(dpp::message((results == GuildRegistry::UpdateResults::Pass)
				? "Email mode set to **console**. Verification codes will be printed to the bot's console instead of emailed (testing only)."
				: "Couldn't update the email mode. Check the bot logs.")
				.set_flags(dpp::m_ephemeral));
		}
		else if (type == "smtp")
		{
			std::string host, username, password, displayName;
			int64_t port = 587; // default

			// TODO: user input checks for empty strings etc

			for (const auto& opt : sub.options) // Iterate over possible sub options
			{
				if      (opt.name == "host")         host        = std::get<std::string>(opt.value);
				else if (opt.name == "port")         port        = std::get<int64_t>(opt.value);
				else if (opt.name == "username")     username    = std::get<std::string>(opt.value);
				else if (opt.name == "password")     password    = std::get<std::string>(opt.value);
				else if (opt.name == "display_name") displayName = std::get<std::string>(opt.value);
			}

			auto results = mGuildData.UpdateConfig(event.command.guild_id,
			[&host, &port, &username, &password, &displayName](json& guild)
			{
				guild["mailer"]["type"] = "smtp";

				guild["mailer"]["host"] = host;
				guild["mailer"]["port"] = std::to_string(port);
				guild["mailer"]["username"] = username;
				guild["mailer"]["password"] = password;
				guild["mailer"]["displayName"] = displayName;
			});

			event.reply(dpp::message((results == GuildRegistry::UpdateResults::Pass)
				? "Email mode set to **SMTP**. Sending from `" + username + "` via `" + host + ":" + std::to_string(port) + "`."
				: "Couldn't update the email settings. Check the bot logs.")
				.set_flags(dpp::m_ephemeral));
		}
		else
		{
			event.reply(dpp::message("Unknown subcommand options.").set_flags(dpp::m_ephemeral));
		}
	}
	else if (sub.name == "show")
	{
		GuildRegistry::ConfigPtr guild = GetGuild(event.command.guild_id);
		if (!guild)
		{
			event.reply(dpp::message("This server has no configuration yet.").set_flags(dpp::m_ephemeral));
			return;
		}

		std::string settings = "**Current settings**\n";
		settings += "Verified role: " + (guild->verifiedRoleId.empty()
			? std::string("not set")
			: "<@&" + std::to_string(static_cast<uint64_t>(guild->verifiedRoleId)) + ">") + "\n";
		settings += "Allowed domains: " + (guild->domains.empty()
			? std::string("none")
			: joinStrings(guild->domains)) + "\n";
		settings += "Mailer: " + Mailer::TypeToString(guild->mailerType);

		event.reply(dpp::message(settings).set_flags(dpp::m_ephemeral));
	}
	else
	{
		event.reply(dpp::message("Unknown subcommand.").set_flags(dpp::m_ephemeral));
	}
}

// ------------------- Helpers -------------------

Mailer::Email VerifierBot::ConstructEmail(std::string to, std::string code)
{
	Mailer::Email email;
	email.to      = to;
	email.subject = "Discord Verification Code";
	email.body    = "Your verification code is " + code + "\nThis code expires in 3m.";
	return email;
}

GuildRegistry::ConfigPtr VerifierBot::GetGuild(dpp::snowflake id) const
{
	return mGuildData.Get(id);
}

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