#include "Mailer.h"

#include <print>
#include <array>
#include <optional>
#include <smtpclient/cpp/plaintextmessage.hpp>
#include <smtpclient/cpp/opportunisticsecuresmtpclient.hpp>
#include <stdexcept>

// Error Constants
#include <smtpclient/smtpclienterrors.h>
#include <smtpclient/socketerrors.h>
#include <smtpclient/sslerrors.h>

static std::unexpected<Mailer::SendError> sendFail(Mailer::SendErrorCode code, std::string message = "")
{
	return std::unexpected(Mailer::SendError{ code, std::move(message) });
}
static std::optional<Mailer::SendError> describeSmtpError(int error, const std::string& libraryMsg); // Return the error status object optionally, don't return if there is no error

namespace Mailer
{
    // ------------------------------ General ------------------------------

	// IMailer children type names. This is source of truth for all files using mailer
	inline constexpr std::string_view cConsole = "console";
	inline constexpr std::string_view cSMTP    = "smtp";

	namespace // Anonymous namespace
	{
		constexpr std::array scStringToMailerType = // Static array maps "string" -> "Mailer::Type"
		{
			std::pair{std::string_view{cConsole}, Mailer::Type::Console},
			std::pair{std::string_view{cSMTP},    Mailer::Type::SMTP}
		};
	}
	Type StringToType(std::string_view type) // Use scStringToMailerType map to return Type enumerate from string
	{
		for (const auto& [name, value] : scStringToMailerType)
		{
			if (name == type)
				return value;
		}
		throw std::invalid_argument("Mailer::StringToType: unknown mailer type '" + std::string(type) + "'");
	}
	std::string TypeToString(Type type)
	{
		for (const auto& [name, value] : scStringToMailerType)
		{
			if (value == type) return std::string(name);
		}
		throw std::invalid_argument("Mailer::TypeToString: no name for mailer type " + std::to_string(static_cast<int>(type)));
	}

    // ------------------------------ Console Mailer ------------------------------

	SendResult Console::Send(const Email& message) const
	{
		std::println("\nTo: {}\nSubject: {}\n\n{}", message.to, message.subject, message.body);
		return {};
	}

	// ------------------------------ SMTP Mailer ------------------------------

	SMTP::SMTP(const std::string& host, unsigned int port, const std::string& username, const std::string& password, const std::string& displayName)
		: mHost(host)
		, mPort(port)
		, mUsername(username)
		, mPassword(password)
		, mDisplayName(displayName)
	{}

	SendResult SMTP::Send(const Email& message) const
	{
		using namespace jed_utils::cpp; // SMTP Sending library

		// Check for user input email address failure, the only failure that's the user's fault
		std::optional<MessageAddress> to;
		try { to.emplace(message.to, ""); }
		catch (const std::invalid_argument&)
		{
			return sendFail(SendErrorCode::UserError, "Invalid recipient address: " + message.to);
		}

		try // Everything below is server/config
		{
			MessageAddress from(mUsername, mDisplayName);
			OpportunisticSecureSMTPClient client(mHost, mPort);
			client.setCredentials(Credential(mUsername, mPassword));

			PlaintextMessage msg(from, { *to }, message.subject, message.body);

			int errorValue = client.sendMail(msg);
			if (auto errResults = describeSmtpError(errorValue, client.getErrorMessage(errorValue)))
				return std::unexpected(*errResults);

			return {}; // Success
		}
		catch (const std::invalid_argument& err) // bad host, username, password or From address
		{
			return sendFail(SendErrorCode::ServerError, std::string("Invalid SMTP config: ") + err.what() + " (username '" + mUsername + "')");
		}
		catch (const std::exception& err)
		{
			return sendFail(SendErrorCode::ServerError, err.what());
		}
	}
	
	// ----------------------------- Getter's -----------------------------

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
}

// Maps an SMTP library error to a SendError. SendError detail used for server side debugging, should be only viewed by server managers. nullopt means no error.
static std::optional<Mailer::SendError> describeSmtpError(int error, const std::string& libraryMsg)
{
	using Mailer::SendErrorCode;
	if (error == 0) return std::nullopt; // No Error Case

	SendErrorCode code = SendErrorCode::ServerError;
	std::string hint;

	switch (error)
	{
	case CLIENT_SENDMAIL_RCPTTO_ERROR:
		code = SendErrorCode::UserError;
		hint = "The recipient address was rejected.";
		break;

	case SMTPSERVER_CREDENTIALSINVALID_ERROR:
	case SMTPSERVER_AUTHENTICATIONTOOWEAK_ERROR:
	case SMTPSERVER_AUTHENTICATIONREQUIRED_ERROR:
	case SMTPSERVER_AUTHENTICATION_UNSUCCESSFUL_GMAIL_ERROR:
	case CLIENT_AUTHENTICATE_ERROR:
		hint = "Login failed. Check the SMTP username and password (Gmail and Outlook need an app password).";
		break;

	case CLIENT_SENDMAIL_MAILFROM_ERROR:
		hint = "The server refused to send from this account's address.";
		break;

	case SOCKET_INIT_SESSION_CONNECT_ERROR:
	case SOCKET_INIT_SESSION_CONNECT_TIMEOUT:
	case SOCKET_INIT_SESSION_GETHOSTBYNAME_ERROR:
		hint = "Couldn't reach the SMTP server. Check the host and port.";
		break;

	case SOCKET_INIT_CLIENT_SEND_STARTTLS_ERROR:
	case SOCKET_INIT_CLIENT_SEND_STARTTLS_TIMEOUT:
		hint = "STARTTLS failed. Port 587 expects STARTTLS; check the port matches the server.";
		break;

	case SSL_CLIENT_STARTTLS_BIO_CONNECT_ERROR:
	case SSL_CLIENT_STARTTLS_BIO_HANDSHAKE_ERROR:
	case SSL_CLIENT_STARTTLS_GET_CERTIFICATE_ERROR:
	case SSL_CLIENT_STARTTLS_VERIFY_RESULT_ERROR:
		hint = "TLS handshake or certificate check failed.";
		break;
	}

	std::string msg = libraryMsg + " (code " + std::to_string(error) + ")";
	if (!hint.empty()) msg += " " + hint;
	return Mailer::SendError{ code, std::move(msg) };
}