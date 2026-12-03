// Nate Newhart - CommandNames.h
// Contains the name of all slash commands that VerifierBot uses and subcommands

#pragma once

#include <string_view>

namespace CommandNames
{
	// ---- Slash Commands ----
	inline constexpr std::string_view cHelp    = "help";
	inline constexpr std::string_view cSetup   = "setup";
	inline constexpr std::string_view cConfig  = "config";
	inline constexpr std::string_view cVerify  = "verify";
	inline constexpr std::string_view cConfirm = "confirm";

	// ---- Sub Commands and Options ----
	namespace Setup
	{
		// Sub Commands
		inline constexpr std::string_view cConsole = "console";
		inline constexpr std::string_view cSmtp    = "smtp";

		// Options
		namespace Option
		{
			inline constexpr std::string_view cRole    = "role";
			inline constexpr std::string_view cDomains = "domains";
		}
	}
	namespace Config
	{
		// Sub Commands
		inline constexpr std::string_view cRole    = "role";
		namespace Option { inline constexpr std::string_view cRole = "role"; }
		inline constexpr std::string_view cDomains = "domains";
		namespace Option { inline constexpr std::string_view cDomains = "domains"; }
		inline constexpr std::string_view cShow    = "show";

		inline constexpr std::string_view cEmail   = "email";
		namespace Email
		{
			inline constexpr std::string_view cType = "type"; // required option for email subcommand
			
			// The two choices for the email subcommand type option
			inline constexpr std::string_view cConsole = "console";
			inline constexpr std::string_view cSMTP    = "smtp";
		}
	}
	namespace SMTPOption
	{
		// Config and Setup shared options
		inline constexpr std::string_view cHost = "host";
		inline constexpr std::string_view cUsername = "username";
		inline constexpr std::string_view cPassword = "password";
		inline constexpr std::string_view cPort = "port";
		inline constexpr std::string_view cDisplayName = "display_name";
	}
	namespace Confirm
	{
		// Options
		inline constexpr std::string_view cCode = "code";
	}
	namespace Verify
	{
		// Options
		inline constexpr std::string_view cEmail = "email";
	}
}