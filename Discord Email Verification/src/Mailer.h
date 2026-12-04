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

namespace Mailer
{
	namespace Defaults // Defualt values for SMTP mailer
	{
		inline constexpr unsigned int cPort = 587;
		inline constexpr std::string_view cDisplayName = "Mailer";
	}
	enum class Type
	{
		Console,
		SMTP
	};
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
		Pass,        // Successful send
		UserError,   // Error from bad to address (receiving email address)
		ServerError  // Server side error from host, from address, password, etc
	};
	struct SendError // Result of send function
	{
		SendErrorCode  sendStatus;
		std::string errorMessage;
	};
	//using CommDlg_FindReplace_SendResult = ;

	class IMailer
	{
	public:
		IMailer() = default;
		virtual ~IMailer() = default;

		virtual SendError Send(const Email& message) const = 0; // Send email
	};

	// Simple console mailer which prints email to console
	class Console : public IMailer
	{
	public:
		SendError Send(const Email& message) const override;
	};

	// TODO: move to new file because this uses a complete isolated library so should be isolated
	class SMTP : public IMailer
	{
	public:
		SMTP(const std::string& host, unsigned int port, const std::string& username,
			 const std::string& password, const std::string& displayName = "");

		SendError Send(const Email& message) const override;

		// Getters
		unsigned int GetPort() const;
		std::string  GetHost() const;
		std::string  GetUsername() const;
		std::string  GetPassword() const;
		std::string  GetDisplayName() const;

	private:
		SendErrorCode ParseErrorNumber(int error) const; // Return correct send status based on SMTP error number

	private:
		unsigned int mPort;
		std::string mHost;
		std::string mUsername;
		std::string mPassword;
		std::string mDisplayName;
	};
}

