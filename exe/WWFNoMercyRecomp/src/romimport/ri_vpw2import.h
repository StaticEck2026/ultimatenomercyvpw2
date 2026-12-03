#pragma once
#include "ri_roms.h"
#include <string>
#include <vector>

namespace ri {

// Imports VPW2 Freem Edition's roster into <out>\<sid>\ and returns the created folder names.
std::vector<std::string> vpw2_freem_folders(Roms& R, const fs::path& ri_data_dir, const fs::path& out);

}  // namespace ri