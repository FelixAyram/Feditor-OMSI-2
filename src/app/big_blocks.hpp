#pragma once
namespace omsi {
// Gives the large blocks nobody has asked for in this long back to Windows (see big_blocks.cpp). Not on the main thread.
void big_blocks_trim(unsigned older_than_ms);
} // namespace omsi
