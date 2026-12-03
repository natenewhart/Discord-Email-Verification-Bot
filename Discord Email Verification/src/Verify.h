// Nate Newhart - Verify.h

// Email verification object; stores user ids, timestamps, and verification requests
// Submit user id and then confirm them with the inputted code

#pragma once
#include <string>
#include <unordered_map>
#include <chrono>
#include <queue>
#include <mutex>

class Verify
{
public:
	enum class SubmissionResults // Result types for SubmitUser
	{
		Pass, CooldownFailure, EmailDomainError, EmailNameError
	};
	enum class ConfirmationResults // Result types for ConfirmUser
	{
		Pass, UserNotFound, WrongCode, TooManyAttempts,
	};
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

	// Verification Pipeline
	SubmissionResults SubmitUser(const std::vector<std::string>& validDomains, tUserId userId, std::string email, std::string& outCode); // Store user data and generate code for verification return true if user is not in system. If user is already in system return false and fail
	ConfirmationResults ConfirmUser(tUserId userId, const std::string& code); // Check if the provided code is correct and return true if passed
	
	// Getters
	std::string GetVerificationCode(tUserId userId); // Get the verification code tied to userId

	// Clean Up

	bool RemoveUser(tUserId userId); // Remove user return true if user is removed

private:
	bool IsSubmittedLocked(tUserId userId); // Has user been submitted but not confirmed [not thread safe]
	std::string GenerateRandomCode();

	void AddUserLocked(tUserId userId, const std::string& email); // Overwrite and add user [requires mutex lock before]

	void RemoveExpiredSubmissionsLocked(); // Remove all users who have been in the system longer than allowed lifetime [requires mutex lock before]
	bool RemoveUserLocked(tUserId userId); // Remove user return true if user is removed [requires mutex lock before]
	bool RemoveUserFromQueue(tUserId userId); // Move item in queue to the back of the queue

	SubmissionResults VerifyEmail(const std::vector<std::string>& validDomains, const std::string& email) const;
	static bool IsValidUsername(const std::string& username); // Checks if the username is valid based on safety ruleset
	static bool IsAllowedDomain(const std::vector<std::string>& validDomains, std::string_view domain); // Checks if the inputted domain is on the list of validDomains

    // String parsing helper functions
	static std::string ToUpper(std::string str);
	static std::string ToLower(std::string str); // TODO: make these void and edit the string not copy
	// TODO: one string parser header library used for both env loader and for verify
	static void TrimString(std::string& str);

private:
	std::unordered_map<tUserId, UserData> mUserIdToVerificationData; // Maps user IDs to their verification data
	std::deque<QueueEntry> mTimeQueue; // Queue to track the order of user submissions for verification
	std::mutex mMutex;

	// TODO: location of constexpr's maybe in nameesapce
	static constexpr size_t cMaxLocalPartLength = 64; // RFC 5321
	static constexpr size_t scMaxEmailLength = 254; // Practical email length limit
	static constexpr size_t scCodeLength     = 6; // Length of hexadecimal verification code (must be in range [1, 16])
	static constexpr size_t scMaxConfirmationAttempts = 5;
	static constexpr std::chrono::minutes scVerificationLifetime = std::chrono::minutes(3); // Lifetime of verification code
	static constexpr std::chrono::seconds scSubmissionCooldown   = std::chrono::seconds(20);
};