#include "test_common.h"
#include "esp32_codec_test/bitexact.h"

static void golden(void)
{
	uint32_t h = bitexact_hash();
	CHECK(h == BITEXACT_EXPECTED, "hash is 0x%08x", (unsigned)h);
}

TEST_MAIN({ "golden", golden })
