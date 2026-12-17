#include "Verify.h"

#include <format>
#include <print>
#include <random>

#include "StringUtils.h"

//  --------------- std::unexpected return helper functions ---------------
static std::unexpected<Verify::SubmissionError> failSubmit(Verify::SubmissionError error)
{
	return std::unexpected<Verify::SubmissionError>(error);
}
static std::unexpected<Verify::SubmissionError> failSubmit(Verify::SubmissionErrorCode code)
{
	return std::unexpected<Verify::SubmissionError>({code});
}
static std::unexpected<Verify::ConfirmationError> failConfirm(Verify::ConfirmationErrorCode code)
{
	return std::unexpected<Verify::ConfirmationError>({ code });
}
static std::unexpected<Verify::ConfirmationError> failConfirm(Verify::ConfirmationError error)
{
	return std::unexpected<Verify::ConfirmationError>(error);
}

// ------------------------------ Main Public Functions ------------------------------
Verify::SubmissionResult Verify::SubmitUser(const std::vector<std::string>& validDomains, tUserId userId, std::string email)
{
	// Validate email first
	email = StringUtils::trimString(std::move(email));
	auto emailResults = VerifyEmail(validDomains, email);
	if (!emailResults) return std::unexpected(emailResults.error()); // Return error value from email verification

	// Lock and remove expired submissions
	std::lock_guard<std::mutex> lock(mMutex);
	RemoveExpiredSubmissionsLocked();

	const UserData* userData = FindUserDataLocked(userId);
	if (userData) // If user already exists; overwrite user's old verification data if they run back to back submissions
	{
		auto elapsed = std::chrono::steady_clock::now() - userData->timestamp;
		if (elapsed < scSubmissionCooldown)
		{
			auto remaining = std::chrono::ceil<std::chrono::seconds>(scSubmissionCooldown - elapsed);
			return failSubmit({ SubmissionErrorCode::CooldownFailure, remaining }); // Cooldown failure
		}
		//TODO: we don't actually need to remove the user before if add user is going to do an overwrite
		// This is only needed if we don't want a second entry into the time queue.
		RemoveUserLocked(userId); // Overwrite user when they double submit
	}
	return AddUserLocked(userId, email); // Add user and return their verification code
}

Verify::ConfirmationResult Verify::ConfirmUser(tUserId userId, const std::string& code)
{
	std::lock_guard<std::mutex> lock(mMutex);

	RemoveExpiredSubmissionsLocked();
	UserData* userData = FindUserDataLocked(userId);
	if (!userData) return failConfirm(ConfirmationErrorCode::UserNotFound); // User is not in system so fail

	std::string normCode = StringUtils::toUpper(code);
	normCode = StringUtils::trimString(std::move(normCode));
	if (userData->verificationCode == normCode)
	{
		RemoveUserLocked(userId);
		return {};
	}

	userData->confirmationAttempts++;
	if (userData->confirmationAttempts >= scMaxConfirmationAttempts)
	{
		RemoveUserLocked(userId);
		return failConfirm(ConfirmationErrorCode::TooManyAttempts);
	}

	return failConfirm({ ConfirmationErrorCode::WrongCode, scMaxConfirmationAttempts - userData->confirmationAttempts });
}

Verify::UserData* Verify::FindUserDataLocked(tUserId userId)
{
	auto it = mUserIdToVerificationData.find(userId);
	return it != mUserIdToVerificationData.end() ? &it->second : nullptr;
}

// ------------------------------ Private Helpers ------------------------------

std::string Verify::GenerateRandomCode()
{
	static_assert(scCodeLength >= 1 && scCodeLength <= 15, "code length out of range"); // Code length must match bounds
	
	static thread_local std::random_device rd;
	uint64_t bitLength = (1ULL << (4 * scCodeLength)) - 1;
	const uint64_t hi = rd();
	const uint64_t lo = rd();
	const uint64_t rand64 = (hi << 32) | lo;
	const uint64_t bits = rand64 & bitLength; // Preserve bottom bits to be converted to hexadecimal value

	return std::format("{:0{}X}", bits, scCodeLength);
}

void Verify::RemoveExpiredSubmissionsLocked()
{
	const auto now = std::chrono::steady_clock::now();

	while (!mTimeQueue.empty() &&
		   now - mTimeQueue.front().timestamp > scVerificationLifetime)
	{
		mUserIdToVerificationData.erase(mTimeQueue.front().userId);
		mTimeQueue.pop_front();
	}
}

std::string Verify::AddUserLocked(tUserId userId, const std::string& email)
{
	auto code = GenerateRandomCode();
	auto now  = std::chrono::steady_clock::now();
	int attempts = 0;
	mUserIdToVerificationData[userId] = { email, code, attempts, now };
	mTimeQueue.push_back({ userId, now }); // Timestamp queue

	return code;
}

void Verify::RemoveUserLocked(tUserId userId)
{
	RemoveUserFromQueueLocked(userId);
	mUserIdToVerificationData.erase(userId); // Remove user from pending verification list;
}

bool Verify::RemoveUser(tUserId userId)
{
	std::lock_guard<std::mutex> lock(mMutex);
	if (!FindUserDataLocked(userId)) return false;
	// TODO: do we need to check for queue existance aswell as map existance?

	RemoveUserLocked(userId);
	return true;
}

bool Verify::RemoveUserFromQueueLocked(tUserId userId)
{
	for (auto it = mTimeQueue.begin(); it != mTimeQueue.end(); it++)
	{
		if (it->userId == userId)
		{
			mTimeQueue.erase(it);
			return true;
		}
	}
	return false;
}

bool Verify::IsValidEmailFormat(std::string_view email) // Validate an email based on ruleset
{
	if (email.empty() || email.size() > scMaxEmailLength) return false;

	const size_t split = email.find('@');
	if (split == std::string_view::npos || email.find('@', split + 1) != std::string_view::npos)
		return false; // Exactly one '@'

	if (!IsValidUsername(email.substr(0, split))) return false;

	return IsValidDomain(StringUtils::toLower(std::string(email.substr(split + 1))));
}

std::expected<void, Verify::SubmissionError> Verify::VerifyEmail(const std::vector<std::string>& validDomains, std::string_view email)
{
	if (!IsValidEmailFormat(email))
		return failSubmit(SubmissionErrorCode::NameError);

	std::string domain = StringUtils::toLower(std::string(email.substr(email.find('@') + 1))); // Safe: format check guarantees one '@'
	if (!IsAllowedDomain(validDomains, domain)) // Verify that domain is in validDomains
		return failSubmit(SubmissionErrorCode::DomainError);

	return {};
}

bool Verify::IsValidUsername(std::string_view username)
{
	if (username.empty() || username.size() > scMaxEmailUsernameLength) return false;
	if (username.front() == '.' || username.back() == '.')              return false; // No leading/trailing dot

	char prev = '\0';
	for (char ch : username)
	{
		unsigned char c = static_cast<unsigned char>(ch);
		bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') // Verify only allowed characters (strict)
					|| c == '.' || c == '_' || c == '+' || c == '-';
		if (!allowed)                return false;
		if (c == '.' && prev == '.') return false; // No ".."
		prev = ch;
	}
	return true;
}

bool Verify::IsAllowedDomain(const std::vector<std::string>& validDomains, std::string_view domain)
{
	for (const auto& validDomain : validDomains)
	{
		if (domain == validDomain) return true;
	}
	return false;
}

std::expected<std::vector<std::string>, std::string> Verify::NormalizeAndValidateDomainList(const std::vector<std::string>& rawDomains)
{
	if (rawDomains.empty())
		return std::unexpected("No domains given. Example: school.edu, example.com");

	std::vector<std::string> normalizedDomainList;
	normalizedDomainList.reserve(rawDomains.size());
	for (const std::string& domain : rawDomains)
	{
		auto normDomain = NormalizeAndValidateDomain(domain);
		if (!normDomain)
			return std::unexpected("'" + domain + "' isn't a valid domain. Use the part after the @, like school.edu.");

		// skip duplicates check
		if (std::find(normalizedDomainList.begin(), normalizedDomainList.end(), *normDomain) == normalizedDomainList.end())
			normalizedDomainList.push_back(std::move(*normDomain));
	}
	return normalizedDomainList;
}

std::optional<std::string> Verify::NormalizeAndValidateDomain(std::string domain)
{
	domain = NormalizeDomain(std::move(domain));
	if (IsValidDomain(domain)) return domain;
	return std::nullopt;
}

std::string Verify::NormalizeDomain(std::string domain)
{
	domain = StringUtils::trimString(std::move(domain));

	// Forgive common admin typos: "@ucsb.edu" and "ucsb.edu."
	if (!domain.empty() && domain.front() == '@') domain.erase(0, 1);
	if (!domain.empty() && domain.back() == '.') domain.pop_back();

	return StringUtils::toLower(domain);
}

bool Verify::IsValidDomain(std::string_view domain)
{
	if (domain.empty() || domain.size() > scMaxDomainLength) return false;

	// Split each dot seperated label
	size_t labelCount = 0;
	size_t start = 0;
	while (start <= domain.size())
	{
		size_t end = domain.find('.', start);
		if (end == std::string_view::npos) end = domain.size();

		std::string_view label = domain.substr(start, end - start);
		if (label.empty() || label.size() > scMaxDomainLabelLength) return false; // catches ".." and leading '.'
		if (label.front() == '-' || label.back() == '-')     return false;
		for (char c : label)
			if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
				return false;

		++labelCount;
		start = end + 1;
	}

	return labelCount >= 2; // Reject bare TLDs like "edu" or "com" (no dot)
}