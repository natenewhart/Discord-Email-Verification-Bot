// Nate Newhart - Mailer.h
// Virtual email sending object IMailer along with IMailer::SMTP and IMailer::Console
// Parent object can be configured with any child type to send emails

#pragma once

#include <string>
#include <unordered_map>
#include <expected>
#include <string_view>
#include <cstdint>

namespace Mailer
{
	namespace Defaults // Default values for SMTP mailer
	{
		inline constexpr unsigned int cPort = 587;
		inline constexpr std::string_view cDisplayName = "Mailer";
	}
	namespace Limits // Input limits for SMTP settings
	{
		inline constexpr int64_t cMaxPasswordLength = 256;
		inline constexpr int64_t cMaxDisplayNameLength = 64;
		inline constexpr int64_t cMinPort = 1;
		inline constexpr int64_t cMaxPort = 65535;
	}

	// IMailer children type names. This is source of truth for all files using mailer
	enum class Type // Enumerate to express IMailer children types
	{
		Console,
		SMTP
	};
	inline constexpr std::string_view cConsole = "console";
	inline constexpr std::string_view cSMTP    = "smtp";

	Type StringToType(std::string_view type); // Convert mailer type string to type [EX: "smtp" -> Type::SMTP]
	std::string TypeToString(Type type);

	struct Email
	{
		std::string to; // Receiving email address
		std::string subject;
		std::string body;
	};

	enum class SendErrorCode // Email send status results
	{
		UserError,   // Error from bad to address (receiving email address)
		ServerError  // Server side error from host, from address, password, etc
	};
	struct SendError // Error object which stores error code and detail (error message) string
	{
		SendErrorCode code;
		std::string   detail;
	};
	using SendResult = std::expected<void, SendError>;

	class IMailer
	{
	public:
		IMailer() = default;
		virtual ~IMailer() = default;

		virtual Type GetType() const = 0;
		std::string GetTypeStr() const { return TypeToString(GetType()); }

		virtual SendResult Send(const Email& message) const = 0; // Send email virtual
	}; 

	// Simple console mailer which prints email to console
	class Console : public IMailer
	{
	public:
		Type GetType() const override { return Type::Console; }

		SendResult Send(const Email& message) const override;
	};

	// TODO: move to new file because this uses a complete isolated library so should be isolated
	class SMTP : public IMailer
	{
	public:
		SMTP(const std::string& host, unsigned int port, const std::string& username,
			 const std::string& password, const std::string& displayName = "");

		Type GetType() const override { return Type::SMTP; }

		SendResult Send(const Email& message) const override;

		// Getter's
		unsigned int GetPort() const;
		std::string  GetHost() const;
		std::string  GetUsername() const;
		std::string  GetPassword() const;
		std::string  GetDisplayName() const;

	private:
		unsigned int mPort;
		std::string mHost;
		std::string mUsername;
		std::string mPassword;
		std::string mDisplayName;
	};
}

