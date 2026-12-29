#include "part/reader.h"

#include "part/answer_file_bytes.h"

size_t part_file_size(void) { return answer_file_bytes[0] == 0 ? 0 : answer_file_bytes_len; }
