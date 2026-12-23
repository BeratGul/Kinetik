#pragma once

#include "core/model.h"

#include <string>

namespace kinetik {

bool SaveProject(const Project& project, const std::string& path, std::string* outError = nullptr);
bool LoadProject(const std::string& path, Project* outProject, std::string* outError = nullptr);

} // namespace kinetik
