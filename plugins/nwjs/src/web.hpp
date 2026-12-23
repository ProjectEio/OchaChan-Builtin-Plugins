#pragma once
#include "web_package.hpp"

namespace ocha::nwjs {
inline std::string renderer(const std::string &, const std::string &main) { return main; }
}
using WebPlayer = ocha::web::Desktop<ocha::nwjs::renderer>;
