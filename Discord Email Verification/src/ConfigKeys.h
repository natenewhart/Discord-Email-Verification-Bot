// Nate Newhart - ConfigKeys.h
// Store all config.json key string values here. EX) jsonObj["key_name"] -> jsonObj[ConfigKeys::cKeyName]

#pragma once
#include <string_view>

namespace ConfigKeys
{
    inline constexpr std::string_view cGuilds = "guilds";

    // Per-guild keys
    inline constexpr std::string_view cVerifiedRoleId = "verifiedRoleId";
    inline constexpr std::string_view cAllowedDomains = "allowedDomains";
    inline constexpr std::string_view cMailer         = "mailer";

    namespace Mailer // Mailer specific keys
    {
        inline constexpr std::string_view cType = "type";

        namespace SMTP // SMTP specific keys
        {
            inline constexpr std::string_view cHost        = "host";
            inline constexpr std::string_view cPort        = "port";
            inline constexpr std::string_view cUsername    = "username";
            inline constexpr std::string_view cPassword    = "password";
            inline constexpr std::string_view cDisplayName = "displayName";
        }
    }
}
