#include "VerifierBot.h"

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

		dpp::slashcommand config("config", "Enter config field to change", mBot.me.id);
		config.add_option(dpp::command_option(dpp::co_string, "field_name", "The name of config variable to change", true));
		config.add_option(dpp::command_option(dpp::co_string, "field_value", "The value of variable", true));

		const std::vector<dpp::slashcommand> commands{ verify, confirm, config};

		// TODO: bulk command create not per guild; this is placeholder for faster debugging
		for (const auto& [guildId, _] : mGuildData.GetAll()) // Add guild commands to each guild
			mBot.guild_bulk_command_create(commands, dpp::snowflake(guildId));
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
	auto fieldName  = std::get<std::string>(event.get_parameter("field_name"));
	std::string fieldValue = std::get<std::string>(event.get_parameter("field_value"));

	event.thinking(true);
	bool status = mGuildData.UpdateConfigFeild(event.command.guild_id, fieldName, fieldValue);

	if (status)
	{
		event.edit_original_response(dpp::message(
			"Field was successfully updated"));
		return;
	}
	event.edit_original_response(dpp::message(
		"Field failed to update"));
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
