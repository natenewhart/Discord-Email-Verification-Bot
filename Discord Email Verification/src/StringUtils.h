// Nate Newhart - StringUtils.h
// Simple string helper functions 

#pragma once

#include <string>
#include <vector>

namespace StringUtils
{
	std::string toUpper(std::string str);
	std::string toLower(std::string str);
	std::string trimString(std::string str);
	std::string joinStrings(const std::vector<std::string>& strings);
};

