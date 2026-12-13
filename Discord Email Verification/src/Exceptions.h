// Nate Newhart - Exceptions.h
// Namespace to hold exception handling functions like 

#pragma once

#include <string>
#include <exception>
#include <format>
#include <cassert>

#include <nlohmann/json.hpp>

namespace Exceptions
{
    // Return description string which describes excpetion types
    // Must be called from inside a catch block.
    // If called outside of a catch block it will assert to print error
    inline std::string describe()
    {
        assert(std::current_exception() && "Exceptions::describe must be called inside a catch block");

        std::string msg;
        try { throw; }
        catch (const nlohmann::json::parse_error&  e) { msg = std::format("JSON syntax error at byte {}: {}", e.byte, e.what()); } // Missing quotes, trailing commas
        catch (const nlohmann::json::out_of_range& e) { msg = std::string("Missing key: ") + e.what(); }                           // .at("key") not found
        catch (const nlohmann::json::type_error&   e) { msg = std::string("Type mismatch: ") + e.what(); }                         // nlohmann::json type doesn't match C++ type
        catch (const nlohmann::json::exception&    e) { msg = std::string("JSON error: ") + e.what(); }                            // Other nlohmann errors
        catch (const std::exception& e) { msg = std::string("Exception: ") + e.what(); }
        catch (...) { msg = "Unknown exception"; }

        return msg;
    }
}