#include "StringUtils.h"
#include <algorithm>
#include <cctype>

namespace StringUtils
{
	std::string toUpper(std::string str)
	{
		for (char& c : str)
			c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
		return str;
	}

	std::string toLower(std::string str)
	{
		for (char& c : str)
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		return str;
	}

	std::string trimString(std::string str)
	{
		const char* ws = " \t\r\n";
		str.erase(0, str.find_first_not_of(ws));
		str.erase(str.find_last_not_of(ws) + 1);
		return str;
	}

	std::string joinStrings(const std::vector<std::string>& strings)
	{
		std::string result;
		for (size_t i = 0; i < strings.size(); ++i)
		{
			if (i > 0) result += ", ";
			result += strings[i];
		}
		return result;
	}
}