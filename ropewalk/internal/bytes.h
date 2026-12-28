// Licensed under the MIT License. See the LICENSE file.

// The building blocks of everything that gets sent or saved.

#ifndef ROPEWALK_INTERNAL_BYTES_H_
#define ROPEWALK_INTERNAL_BYTES_H_

#include <cstdint>
#include <string>
#include <string_view>

namespace ropewalk::internal {

// Small numbers take one byte, bigger ones up to five.
void PutNumber(uint32_t number, std::string& out);

// Differences can be negative. Small ones take one byte in both directions.
void PutDifference(int from, int to, std::string& out);

void PutText(std::string_view text, std::string& out);

// Reads bytes from front to back. Once something is wrong, `ok` stays false and
// everything it reads is 0 or empty.
class Reader {
 public:
  explicit Reader(std::string_view bytes) : bytes_(bytes) {}

  uint32_t Bits();
  int Number();  // Fails if it is too big for an int.
  int Difference(int from);
  std::string_view Text();
  std::string_view Bytes(uint32_t count);
  std::string_view Rest();  // Everything that is left.
  void Fail();

  bool ok() const { return ok_; }
  bool done() const { return bytes_.empty(); }

 private:
  std::string_view bytes_;
  bool ok_ = true;
};

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_BYTES_H_
