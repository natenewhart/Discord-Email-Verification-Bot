// Nate Newhart - main.cpp

/*
* Library TODO notes:
* Possibly dont use cpr or the json library by the end of project if not needed
*
* TODO:
*
* FINAL PIPELINE:
* user does /start in the verify channel which sends a message with a button
* They pin this message because this is the verification message
*
* /start sends message vith verifcication button
* verification button creates a popup for your email address
* user enters email address and clicks submit
*
* Verification email then sent
*
* popup now shoes input box for a n-digit code with a submit button
*
* Successful verification leads to popup saying "You have been verified!" and the user is given the verified role
*
* SIMPLE PIPELINE:
* * user does /start in the verify channel which sends a message with instructions to verify their email address
*
* /verify command is used with the email address as an argument
* Verification email then sent to there email if it is correct domain and correctly formatted
*
* popup now shoes input box for a n-digit code with a submit button
*
* Successful verification leads to popup saying "You have been verified!" and the user is given the verified role
*
* TODO:
* Add verify roll FIRST which updates when you are verified on said server
* Add is verified check so no one can get verified twice
* 
* Add json data base per server
* hash map store guildId -> {server settings, MailerObject} and the mailer object stores mailer specific data (SMTP variables etc)
* This way each server can have a different IMailer object from there choosing, and store their variables on the stack
*
* 
* // SECURITY TODO:
* 1. timeouts for multiple users trying to verify at the same time. Prevents server attacks from tons of users trying to apply at the same time
*/

#include <print> // TODO: remove all print includes in whole file and prinlns
#include <iostream>
#include <format>

#include "VerifierBot.h"
#include "EnvLoader.h"

// TODO: timed removal of submissions, after least most submission set a 30 minute timer and after its over remove all submissions

int BotMain()
{
	if (!Env::load()) return -1;

    VerifierBot bot;
    if (!bot.GetStatus()) return -1; // File load check

    bot.Start();
    return 0;
}

int TestGuildRegistry()
{
    GuildRegistry gr;
    if (!gr.GetStatus()) return -1; // Config load failure

    const auto& guilds = gr.GetAll();

    std::println("\n========== GUILD REGISTRY ==========");
    std::println("Total Guilds: {}", guilds.size());

    for (const auto& [guildId, guild] : guilds)
    {
        std::println("\n-----------------------------------");
        std::println("Guild ID: {}", static_cast<uint64_t>(guildId));

        std::println("Allowed Domains:");
        for (const auto& domain : guild->domains)
        {
            std::println("  - {}", domain);
        }

        std::println("Verified Role ID: {}",
                     static_cast<uint64_t>(guild->verifiedRoleId));

        std::println("Mailer Type: {}",
                     guild->mailerType == Mailer::Type::SMTP ? "SMTP" : "Console");

        std::println("Mailer Initialized: {}",
                     guild->mailer ? "Yes" : "No");
    }

    std::println("\n========== END REGISTRY ==========");
    return 0;
}

using json = nlohmann::json;

namespace
{
	constexpr uint64_t kTestGuildId = 999000000000000001ULL;
	constexpr uint64_t kMissingId = 999000000000000099ULL; // Deliberately not in the file
	constexpr uint64_t kOriginalRole = 999000000000000002ULL;
	constexpr uint64_t kNewRole = 999000000000000003ULL;
	const std::string  kTestIdText = "999000000000000001";

	int gPassed = 0;
	int gFailed = 0;

	void Check(const std::string& name, bool ok)
	{
		std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << std::endl;
		ok ? ++gPassed : ++gFailed;
	}

	json ReadConfigFile()
	{
		std::ifstream file(Env::getVar("CONFIG_FILE"));
		return json::parse(file);
	}

	// Matches the JSON test entry, so the test leaves the file in its starting state
	GuildRegistry::Config MakeConsoleConfig()
	{
		return GuildRegistry::Config{
			std::vector<std::string>{ "test.example.edu" },
			std::make_unique<Mailer::Console>(),
			dpp::snowflake(kOriginalRole),
			Mailer::Type::Console
		};
	}

	GuildRegistry::Config MakeSmtpConfig()
	{
		return GuildRegistry::Config{
			std::vector<std::string>{ "smtp-test.edu", "second-domain.edu" },
			std::make_unique<Mailer::SMTP>("smtp.test.invalid", 587u, "tester@test.invalid",
										   "dummy-password", "Test Bot"),
			dpp::snowflake(kNewRole),
			Mailer::Type::SMTP
		};
	}

	bool IsOriginal(const GuildRegistry::ConfigPtr& guild)
	{
		return guild
			&& guild->mailerType == Mailer::Type::Console
			&& guild->domains == std::vector<std::string>{ "test.example.edu" }
		&& static_cast<uint64_t>(guild->verifiedRoleId) == kOriginalRole;
	}

	bool IsUpdated(const GuildRegistry::ConfigPtr& guild)
	{
		if (!guild || guild->mailerType != Mailer::Type::SMTP) return false;

		const auto* smtp = dynamic_cast<const Mailer::SMTP*>(guild->mailer.get());
		return smtp
			&& smtp->GetHost() == "smtp.test.invalid"
			&& smtp->GetPort() == 587
			&& smtp->GetUsername() == "tester@test.invalid"
			&& smtp->GetPassword() == "dummy-password"
			&& smtp->GetDisplayName() == "Test Bot"
			&& guild->domains == std::vector<std::string>{ "smtp-test.edu", "second-domain.edu" }
		&& static_cast<uint64_t>(guild->verifiedRoleId) == kNewRole;
	}
}

//int UpdateTests()
//{
//	if (!Env::load())
//	{
//		std::cerr << "Could not load .env\n";
//		return 1;
//	}
//
//	try
//	{
//		GuildRegistry registry;
//		if (!registry.GetStatus())
//		{
//			std::cerr << "Registry failed to load the config file\n";
//			return 1;
//		}
//
//		const dpp::snowflake testId(kTestGuildId);
//		if (!registry.Get(testId))
//		{
//			std::cerr << "Test guild " << kTestIdText << " isn't in the config file. Add the test entry first.\n";
//			return 1;
//		}
//
//		const json before = ReadConfigFile();
//
//		std::cout << "=== Starting state ===" << std::endl;
//		Check("test guild loaded with the entry's values", IsOriginal(registry.Get(testId)));
//
//		std::cout << "\n=== Unknown guild ===" << std::endl;
//		Check("update of an unknown guild returns false",
//			  !registry.UpdateGuild(dpp::snowflake(kMissingId), MakeConsoleConfig()));
//
//		std::cout << "\n=== Console -> SMTP ===" << std::endl;
//		Check("update to SMTP returns true", registry.UpdateGuild(testId, MakeSmtpConfig()));
//		Check("memory reflects the SMTP update", IsUpdated(registry.Get(testId)));
//		{
//			GuildRegistry reloaded; // A fresh registry reads the file from disk
//			Check("reloaded registry loads", reloaded.GetStatus());
//			Check("file on disk reflects the SMTP update", IsUpdated(reloaded.Get(testId)));
//		}
//
//		std::cout << "\n=== SMTP -> Console ===" << std::endl;
//		Check("update back to console returns true", registry.UpdateGuild(testId, MakeConsoleConfig()));
//		Check("memory reflects the console update", IsOriginal(registry.Get(testId)));
//
//		const json after = ReadConfigFile();
//		const json& mailerJson = after.at("guilds").at(kTestIdText).at("mailer");
//		Check("old SMTP keys were removed from the file",
//			  !mailerJson.contains("host") && !mailerJson.contains("port")
//			  && !mailerJson.contains("username") && !mailerJson.contains("password")
//			  && !mailerJson.contains("displayName"));
//		{
//			GuildRegistry reloaded;
//			Check("file on disk reflects the console update", IsOriginal(reloaded.Get(testId)));
//		}
//
//		std::cout << "\n=== Other entries ===" << std::endl;
//		bool othersUntouched = after.at("guilds").size() == before.at("guilds").size();
//		for (const auto& [key, value] : before.at("guilds").items())
//		{
//			if (key == kTestIdText) continue;
//			othersUntouched = othersUntouched
//				&& after.at("guilds").contains(key)
//				&& after.at("guilds").at(key) == value;
//		}
//		Check("every other guild in the file is unchanged", othersUntouched);
//
//		//bool update = registry.UpdateConfigFeild(testId, "allowedDomains", { "fieldTestDomain.domain" });
//		//std::println("Update Field Status = {}", update);
//
//	}
//	catch (const std::exception& e)
//	{
//		std::cerr << "Test aborted by exception: " << e.what() << '\n';
//		return 1;
//	}
//
//	std::cout << "\nPassed: " << gPassed << "   Failed: " << gFailed << std::endl;
//
//	return gFailed == 0 ? 0 : 1;
//}

int main()
{
	return BotMain();
}