#include "Mailer.h"

#include <print>
#include <array>
#include <smtpclient/cpp/plaintextmessage.hpp>
#include <smtpclient/cpp/forcedsecuresmtpclient.hpp>
#include <smtpclient/cpp/opportunisticsecuresmtpclient.hpp>

namespace Mailer
{
    // ------------------------------ General ------------------------------
	namespace // Anonymous namespace
	{
		constexpr std::array scStringToMailerType = // Static array maps "string" -> "Mailer::Type"
		{
			std::pair{std::string_view{"console"}, Mailer::Type::Console},
			std::pair{std::string_view{"smtp"},    Mailer::Type::SMTP}
		};
	}
	Type StringToType(std::string_view type) // Use scStringToMailerType map to return Type enumerate from string
	{
		for (const auto& [name, value] : scStringToMailerType)
		{
			if (name == type)
				return value;
		}

		throw std::invalid_argument("Unknown mailer type: " + std::string(type));
	}
	std::string TypeToString(Type type)
	{
		for (const auto& [name, value] : scStringToMailerType)
		{
			if (value == type) return std::string(name);
		}
	}

    // ------------------------------ Console Mailer ------------------------------

	SendError Console::Send(const Email& message) const
	{
		std::println("\nTo: {}\nSubject: {}\n\n{}", message.to, message.subject, message.body);
		return { SendErrorCode::Pass, "" };
	}

	// ------------------------------ SMTP Mailer ------------------------------

	SMTP::SMTP(const std::string& host, unsigned int port, const std::string& username, const std::string& password, const std::string& displayName)
		: mHost(host)
		, mPort(port)
		, mUsername(username)
		, mPassword(password)
		, mDisplayName(displayName)
	{}

	SendError SMTP::Send(const Email& message) const
	{
		using namespace jed_utils::cpp;
		try
		{
			OpportunisticSecureSMTPClient client(mHost, mPort); // port 587: starts plain, upgrades to TLS
			client.setCredentials(Credential(mUsername, mPassword));

			PlaintextMessage msg(MessageAddress(mUsername, mDisplayName),
								 { MessageAddress(message.to, "") },
								 message.subject,
								 message.body);

			int error = client.sendMail(msg);
			auto sendStatus = ParseErrorNumber(error);
			return { sendStatus, client.getErrorMessage(error) + " (code " + std::to_string(error) + ")" };
		}
		catch (const std::exception& err) // bad addresses throw std::invalid_argument
		{
			return { SendErrorCode::ServerError, std::string(err.what()) + " std::exception thrown" };
		}
	}
	
	// ----------------------------- Getters -----------------------------

	unsigned int SMTP::GetPort() const
	{
		return mPort;
	}

	std::string SMTP::GetHost() const
	{
		return mHost;
	}

	std::string SMTP::GetUsername() const
	{
		return mUsername;
	}

	std::string SMTP::GetPassword() const
	{
		return mPassword;
	}

	std::string SMTP::GetDisplayName() const
	{
		return mDisplayName;
	}

	// ------------------------------- Helpers -------------------------------

	SendErrorCode SMTP::ParseErrorNumber(int error) const
	{
		switch (error)
		{
		case 0:   return SendErrorCode::Pass;
		case -87: return SendErrorCode::UserError; // RCPT TO rejected: the recipient address was refused
		default:  return SendErrorCode::ServerError;
		}
	}
}