// SPDX-License-Identifier: BSD-3-Clause
/*
 * TEST ONLY: run the MediaTek BL2 "FIP in UBI" path under QEMU
 *
 * The real UBI scan code, NAND core and MediaTek UBI glue run on an emulated
 * SPI NAND. The NAND contents are put into RAM by QEMU. The emulated chip
 * follows the operations of mtk_spi_nand.c (set ECC, load page, read status,
 * read from cache) and counts them, and adds up how long they would take.
 */

#include <inttypes.h>
#include <stdint.h>
#include <string.h>

#include <common/debug.h>
#include <drivers/io/io_storage.h>
#include <drivers/nand.h>
#include <lib/mmio.h>

#include "bl2_plat_setup.h"

static uint32_t test_crc32(const uint8_t *p, size_t len)
{
	uint32_t crc = 0xffffffff;
	int i;

	while (len--) {
		crc ^= *p++;
		for (i = 0; i < 8; i++)
			crc = (crc >> 1) ^ (0xedb88320 & -(crc & 1));
	}

	return ~crc;
}

/* Filled by the QEMU loader device */
struct test_cfg {
	uint32_t magic;		/* 0x55424954 "UBIT" */
	uint32_t page_size;
	uint32_t block_size;
	uint32_t size_mb;
	/* time model, in nanoseconds */
	uint32_t ns_op;		/* one SPI-mem operation: command, driver */
	uint32_t ns_load;	/* page load without ECC */
	uint32_t ns_load_ecc;	/* page load with ECC */
	uint32_t ns_byte;	/* one data byte */
	uint32_t nbad;
	uint32_t bad[16];
};

#define TEST_CFG	((const struct test_cfg *)0x5ff00000)
#define NAND_IMAGE	((const uint8_t *)0x60000000)
#define LOAD_ADDR	((uint8_t *)0x48000000)

static struct {
	uint64_t cfg_ops, loads, loads_ecc, xfers, bytes, ns;
	int ecc;
} st;

static void fake_read_page(unsigned int page, unsigned int offset, void *buf,
			   unsigned int len, int ecc)
{
	const struct test_cfg *c = TEST_CFG;

	if (ecc != st.ecc) {		/* spi_nand_ecc_enable() */
		st.ecc = ecc;
		st.cfg_ops++;
		st.ns += c->ns_op;
	}

	st.loads++;			/* load page + wait ready */
	st.loads_ecc += ecc;
	st.ns += 2 * c->ns_op + (ecc ? c->ns_load_ecc : c->ns_load);

	st.xfers++;			/* read from cache */
	st.bytes += len;
	st.ns += c->ns_op + (uint64_t)len * c->ns_byte;

	if (buf)
		memcpy(buf, NAND_IMAGE + (uint64_t)page * c->page_size + offset,
		       len);
}

static int fake_block_is_bad(unsigned int block)
{
	const struct test_cfg *c = TEST_CFG;
	uint32_t i;

	fake_read_page(block * (c->block_size / c->page_size), c->page_size,
		       NULL, 2, 0);

	for (i = 0; i < c->nbad; i++)
		if (c->bad[i] == block)
			return 1;

	return 0;
}

static int fake_read_page_full(struct nand_device *nand, unsigned int page,
			       uintptr_t buffer)
{
	fake_read_page(page, 0, (void *)buffer, nand->page_size, 1);
	return 0;
}

#ifndef UBI_TEST_NO_PART
static int fake_read_page_part(struct nand_device *nand, unsigned int page,
			       unsigned int offset, uintptr_t buffer,
			       unsigned int len)
{
	fake_read_page(page, offset, (void *)buffer, len, 1);
	return 0;
}
#endif

void plat_get_scratch_buffer(void **buffer_addr, size_t *buf_size)
{
	*buffer_addr = (void *)QSPI_BUF_OFFSET;
	*buf_size = QSPI_BUF_SIZE;
}

int mtk_plat_nand_setup(size_t *page_size, size_t *block_size, uint64_t *size)
{
	const struct test_cfg *c = TEST_CFG;
	struct nand_device *nand = get_nand_device();

	nand->page_size = c->page_size;
	nand->block_size = c->block_size;
	nand->size = (uint64_t)c->size_mb << 20;
	nand->mtd_block_is_bad = fake_block_is_bad;
	nand->mtd_read_page = fake_read_page_full;
#ifndef UBI_TEST_NO_PART
	nand->mtd_read_page_part = fake_read_page_part;
#endif

	*page_size = nand->page_size;
	*block_size = nand->block_size;
	*size = nand->size;

	return 0;
}

static void report(const char *what)
{
	NOTICE("UBITEST %s: cfg_ops=%" PRIu64 " loads=%" PRIu64 " (ecc %" PRIu64
	       ") xfers=%" PRIu64 " bytes=%" PRIu64 " model_ms=%" PRIu64 "\n",
	       what, st.cfg_ops, st.loads, st.loads_ecc, st.xfers, st.bytes,
	       st.ns / 1000000);
}

void ubi_scan_test(void)
{
	uintptr_t dev, spec, h;
	size_t size = 0, got = 0;
	int ret;

	if (TEST_CFG->magic != 0x55424954) {
		NOTICE("UBITEST: no test configuration\n");
		return;
	}

	st.ecc = -1;
	NOTICE("UBITEST start: %u MiB, page %u, block %u\n", TEST_CFG->size_mb,
	       TEST_CFG->page_size, TEST_CFG->block_size);

	ret = mtk_fip_image_setup(&dev, &spec);
	report("setup");
	if (ret) {
		NOTICE("UBITEST FAIL setup %d\n", ret);
		goto out;
	}

	ret = io_open(dev, spec, &h);
	if (!ret)
		ret = io_size(h, &size);
	report("fip found");
	if (ret) {
		NOTICE("UBITEST FAIL open/size %d\n", ret);
		goto out;
	}

	ret = io_seek(h, IO_SEEK_SET, 0);
	if (!ret)
		ret = io_read(h, (uintptr_t)LOAD_ADDR, size, &got);
	report("fip loaded");
	if (ret || got != size) {
		NOTICE("UBITEST FAIL read %d, %zu of %zu\n", ret, got, size);
		goto out;
	}

	NOTICE("UBITEST RESULT size=%zu crc32=%08x\n", size,
	       test_crc32(LOAD_ADDR, size));
out:
	NOTICE("UBITEST DONE\n");
	while (1)
		;
}
