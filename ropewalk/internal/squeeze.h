// Licensed under the MIT License. See the LICENSE file.

// Makes bytes smaller, in much the same way as zip files. Parts that were there
// before become a reference to the earlier copy, and common bytes get shorter
// codes than rare ones.

#ifndef ROPEWALK_INTERNAL_SQUEEZE_H_
#define ROPEWALK_INTERNAL_SQUEEZE_H_

#include <string>
#include <string_view>

#include "ropewalk/internal/bytes.h"

namespace ropewalk::internal {

// Adds `bytes` to `out`, squeezed if that helps. `known` is something the
// reader will already have, so parts of it cost next to nothing.
void PutSqueezed(std::string_view bytes, std::string_view known,
                 std::string& out);

// Reads them back, given the same `known`.
std::string ReadSqueezed(std::string_view known, Reader& in);

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_SQUEEZE_H_
