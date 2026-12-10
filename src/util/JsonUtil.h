#pragma once

#include <string>
#include <vector>

namespace funshi::mcp::util {

std::string jsonEscape(const std::string& s);

std::string jsonGetStringField(const std::string& json, const std::string& key);

bool jsonExtractObjectByKey(const std::string& json, const std::string& key, std::string& outObject);

bool jsonExtractArrayByKey(const std::string& json, const std::string& key, std::string& outArray);

bool jsonHasKey(const std::string& json, const std::string& key);

} // namespace funshi::mcp::util