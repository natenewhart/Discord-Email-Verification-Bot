// Nate Newhart - Verify.h

// Email verification object; stores user ids, timestamps, and verification requests
// Submit user id and then confirm them with the inputted code

#pragma once
#include <string>
#include <unordered_map>
#include <chrono>
#include <queue>
#include <mutex>
#include <expected>
#include <optional>
#include <algorithm>

class Verify
{
public:
	enum class SubmissionErrorCode
	{
		CooldownFailure, DomainError, NameError
	};
	struct SubmissionError
	{
		SubmissionErrorCode code;
	};
	using SubmissionResult = std::expected<std::string, SubmissionError>; // Expected value of code returned by SubmitUser method
	
	enum class ConfirmationErrorCode // Result types for ConfirmUser
	{
		UserNotFound, WrongCode, TooManyAttempts,
	};
	struct ConfirmationError
	{
		ConfirmationErrorCode code;
	};
	using ConfirmationResult = std::expected<void, ConfirmationError>;
private:
	using tUserId = uint64_t; // Integer type wrapper for user IDs
	struct UserData
	{
		//std::string email; // TODO: is this needed
		std::string email;
		std::string verificationCode;
		int confirmationAttempts = 0;
		std::chrono::steady_clock::time_point timestamp; // timestamp for submission cooldown
	};
	struct QueueEntry
	{
		tUserId userId;
		std::chrono::steady_clock::time_point timestamp;
	};

public:
	Verify() = default;

	// TODO: clarify this once fineshed
	SubmissionResult SubmitUser(const std::vector<std::string>& validDomains, tUserId userId, std::string email); // Store user data and create std::expected verification code; on failure return Result struct with relevant failure information.
	ConfirmationResult ConfirmUser(tUserId userId, const std::string& code); // Check if the provided code is correct and return true if passed
	
	// Getters
	std::string GetVerificationCode(tUserId userId); // Get the verification code tied to userId

	/* Domain Safety Checking
	* validDomains vector is not checked inside submit user so the Verify object requires you to have done this safety check yourself.
	*
	* NormalizeAndValidateDomainList:
	*	This method is provided so users can validate there entire domain list, it normalizes the entire input vector
	*	It returned std::expected with an error message upon failure
	*
	* NormalizeAndValidateDomain:
	*	static method is provided to users so that they can verify individual domains
	*/
	static std::expected<std::vector<std::string>, std::string> NormalizeAndValidateDomainList(const std::vector<std::string>& rawDomains);
	static std::optional<std::string> NormalizeAndValidateDomain(std::string domain);
	static bool IsValidEmailFormat(std::string_view email); // one '@', valid username, valid domain format; no allowed-list check
	static std::string TrimString(std::string str);

	// Clean Up
	bool RemoveUser(tUserId userId); // Remove user return true if user is removed

private:
	bool IsSubmittedLocked(tUserId userId); // Has user been submitted but not confirmed [not thread safe]
	std::string GenerateRandomCode();

	void AddUserLocked(tUserId userId, const std::string& email); // Overwrite and add user [requires mutex lock before]

	void RemoveExpiredSubmissionsLocked(); // Remove all users who have been in the system longer than allowed lifetime [requires mutex lock before]
	bool RemoveUserLocked(tUserId userId); // Remove user return true if user is removed [requires mutex lock before]
	bool RemoveUserFromQueue(tUserId userId); // Move item in queue to the back of the queue

	static std::expected<void, SubmissionError> VerifyEmail(const std::vector<std::string>& validDomains, std::string_view email);
	static bool IsValidUsername(std::string_view username); // Checks if the username is valid based on safety ruleset
	static bool IsAllowedDomain(const std::vector<std::string>& validDomains, std::string_view domain); // Checks if the inputted domain is on the list of validDomains

	// Domain verification helpers
	static std::string NormalizeDomain(std::string domain);      // Remove white space and force lowercase
	static bool        IsValidDomain  (std::string_view domain); // Rule set for domain checking, verifies case, character type, and length


    // String parsing helper functions
	static std::string ToUpper(std::string str);
	static std::string ToLower(std::string str); // TODO: make these void and edit the string not copy
	// TODO: one string parser header library used for both env loader and for verify

private:
	std::unordered_map<tUserId, UserData> mUserIdToVerificationData; // Maps user IDs to their verification data
	std::deque<QueueEntry> mTimeQueue; // Queue to track the order of user submissions for verification
	std::mutex mMutex;

    // ------------------- Constant Verifier Members -------------------
	static constexpr size_t scMaxEmailUsernameLength = 64;
	static constexpr size_t scMaxDomainLabelLength   = 63;  // Maximum length of labels between each "." in domain (e.g. @domain.edu.com)
public:
	static constexpr size_t scMaxDomainLength = 253; // Maximum length of whole domain
	static constexpr size_t scMaxEmailLength = 254; // Practical email length limit

	static constexpr size_t scCodeLength = 6; // Length of hexadecimal verification code (must be in range [1, 15])
	static constexpr size_t scMaxConfirmationAttempts = 5;
	static constexpr std::chrono::minutes scVerificationLifetime = std::chrono::minutes(3); // Lifetime of verification code
	static constexpr std::chrono::seconds scSubmissionCooldown   = std::chrono::seconds(20);
};