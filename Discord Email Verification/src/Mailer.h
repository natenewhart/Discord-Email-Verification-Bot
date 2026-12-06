// Nate Newhart - Mailer.h
// Virtual email sending parent 

// TODO
/*
* Make IMailer as the parent mailer class as purely virtual
* 
* Make mailer children classes which mail using different methods, one being the console and one using gmail, etc
* 
* Consider wrapper namespace so that all structs and enum classes sit under namespace
*/

#pragma once

#include <string>
#include <unordered_map>
#include <expected>

namespace Mailer
{
	namespace Defaults // Defualt values for SMTP mailer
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

		virtual SendResult Send(const Email& message) const = 0; // Send email virtual
	}; 

	// Simple console mailer which prints email to console
	class Console : public IMailer
	{
	public:
		SendResult Send(const Email& message) const override;
	};

	// TODO: move to new file because this uses a complete isolated library so should be isolated
	class SMTP : public IMailer
	{
	public:
		SMTP(const std::string& host, unsigned int port, const std::string& username,
			 const std::string& password, const std::string& displayName = "");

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

