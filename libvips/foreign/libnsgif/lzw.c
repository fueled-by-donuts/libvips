/*
 * This file is part of NetSurf's LibNSGIF, http://www.netsurf-browser.org/
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * Copyright 2017 Michael Drake <michael.drake@codethink.co.uk>
 * Copyright 2021 Michael Drake <tlsa@netsurf-browser.org>
 */

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#include "lzw.h"

/**
 * \file
 * \brief LZW decompression (implementation)
 *
 * Decoder for GIF LZW data.
 */

/** Maximum number of lzw table entries. */
#define LZW_TABLE_ENTRY_MAX (1u << LZW_CODE_MAX)

/** Number of values held by each lzw table entry. Must be a power of two. */
#define LZW_CHUNK 8u

/**
 * Context for reading LZW data.
 *
 * LZW data is split over multiple sub-blocks.  Each sub-block has a
 * byte at the start, which says the sub-block size, and then the data.
 * Zero-size sub-blocks have no data, and the biggest sub-block size is
 * 255, which means there are 255 bytes of data following the sub-block
 * size entry.
 *
 * Note that an individual LZW code can be split over up to three sub-blocks.
 */
struct lzw_read_ctx {
	const uint8_t *restrict data; /**< Pointer to start of input data */
	size_t data_len;              /**< Input data length */
	size_t data_sb_next;          /**< Offset to sub-block size */

	const uint8_t *sb_data; /**< Pointer to current sub-block in data */
	size_t sb_bit;          /**< Current bit offset in sub-block */
	uint32_t sb_bit_count;  /**< Bit count in sub-block */
};

/**
 * LZW table entry.
 *
 * A record is the list of values for a code. It is stored in chunks of
 * LZW_CHUNK values, starting from its first value. An entry holds the last
 * chunk, which may be partly filled, and refers to the entry holding the
 * chunk before that. This lets us copy a chunk at a time, rather than
 * following a reference for every value.
 */
struct lzw_table_entry {
	uint8_t  chunk[LZW_CHUNK]; /**< Last chunk of values in record. */
	uint16_t count;   /**< Count of values in this entry's record. */
	uint16_t extends; /**< Table offset of entry for previous chunk. */
	uint32_t first;   /**< First value in entry's entire record. */
};

/**
 * LZW decompression context.
 */
struct lzw_ctx {
	struct lzw_read_ctx input; /**< Input reading context */

	uint16_t prev_code;       /**< Code read from input previously. */

	uint8_t  initial_code_size; /**< Starting LZW code size. */

	uint8_t  code_size; /**< Current LZW code size. */

	uint16_t clear_code; /**< Special Clear code value */
	uint16_t eoi_code;   /**< Special End of Information code value */

	uint16_t table_size; /**< Next position in table to fill. */

	uint32_t output_pos;  /**< Stack position of values not yet output. */
	uint32_t output_left; /**< Number of values not yet output. */

	bool     has_transparency;     /**< Whether the image is opaque. */
	uint8_t  transparency_idx;     /**< Index representing transparency. */
	const uint32_t *restrict colour_map; /**< Index to colour mapping. */

	/** LZW code table. Generated during decode. */
	struct lzw_table_entry table[LZW_TABLE_ENTRY_MAX];

	/**
	 * Output value stack.
	 *
	 * We output up to LZW_TABLE_ENTRY_MAX values at a time. Records are
	 * always written whole, so there must be space for the longest record
	 * after that, and for the unused part of its last chunk.
	 */
	uint8_t stack_base[2 * LZW_TABLE_ENTRY_MAX + LZW_CHUNK];
};

/* Exported function, documented in lzw.h */
lzw_result lzw_context_create(struct lzw_ctx **ctx)
{
	struct lzw_ctx *c = malloc(sizeof(*c));
	if (c == NULL) {
		return LZW_NO_MEM;
	}

	*ctx = c;
	return LZW_OK;
}

/* Exported function, documented in lzw.h */
void lzw_context_destroy(struct lzw_ctx *ctx)
{
	free(ctx);
}

/**
 * Advance the context to the next sub-block in the input data.
 *
 * \param[in] ctx  LZW reading context, updated on success.
 * \return LZW_OK or LZW_OK_EOD on success, appropriate error otherwise.
 */
static lzw_result lzw__block_advance(struct lzw_read_ctx *restrict ctx)
{
	size_t block_size;
	size_t next_block_pos = ctx->data_sb_next;
	const uint8_t *data_next = ctx->data + next_block_pos;

	if (next_block_pos >= ctx->data_len) {
		return LZW_NO_DATA;
	}

	block_size = *data_next;

	if ((next_block_pos + block_size) >= ctx->data_len) {
		return LZW_NO_DATA;
	}

	ctx->sb_bit = 0;
	ctx->sb_bit_count = block_size * 8;

	if (block_size == 0) {
		ctx->data_sb_next += 1;
		return LZW_OK_EOD;
	}

	ctx->sb_data = data_next + 1;
	ctx->data_sb_next += block_size + 1;

	return LZW_OK;
}

/**
 * Get the next LZW code of given size from the raw input data.
 *
 * Reads codes from the input data stream coping with GIF data sub-blocks.
 *
 * \param[in]  ctx        LZW reading context, updated.
 * \param[in]  code_size  Size of LZW code to get from data.
 * \param[out] code_out   Returns an LZW code on success.
 * \return LZW_OK or LZW_OK_EOD on success, appropriate error otherwise.
 */
static inline lzw_result lzw__read_code(
		struct lzw_read_ctx *restrict ctx,
		uint16_t code_size,
		uint16_t *restrict code_out)
{
	uint32_t code = 0;
	uint32_t current_bit = ctx->sb_bit & 0x7;

	if (ctx->sb_bit + 24 <= ctx->sb_bit_count) {
		/* Fast path: read three bytes from this sub-block */
		const uint8_t *data = ctx->sb_data + (ctx->sb_bit >> 3);
		code |= *data++ <<  0;
		code |= *data++ <<  8;
		code |= *data   << 16;
		ctx->sb_bit += code_size;
	} else {
		/* Slow path: code spans sub-blocks */
		uint8_t byte_advance = (current_bit + code_size) >> 3;
		uint8_t byte = 0;
		uint8_t bits_remaining_0 = (code_size < (8u - current_bit)) ?
				code_size : (8u - current_bit);
		uint8_t bits_remaining_1 = code_size - bits_remaining_0;
		uint8_t bits_used[3] = {
			[0] = bits_remaining_0,
			[1] = bits_remaining_1 < 8 ? bits_remaining_1 : 8,
			[2] = bits_remaining_1 - 8,
		};

		assert(byte_advance <= 2);

		while (true) {
			const uint8_t *data = ctx->sb_data;
			lzw_result res;

			/* Get any data from end of this sub-block */
			while (byte <= byte_advance &&
					ctx->sb_bit < ctx->sb_bit_count) {
				code |= data[ctx->sb_bit >> 3] << (byte << 3);
				ctx->sb_bit += bits_used[byte];
				byte++;
			}

			/* Check if we have all we need */
			if (byte > byte_advance) {
				break;
			}

			/* Move to next sub-block */
			res = lzw__block_advance(ctx);
			if (res != LZW_OK) {
				return res;
			}
		}
	}

	*code_out = (code >> current_bit) & ((1 << code_size) - 1);
	return LZW_OK;
}

/**
 * Handle clear code.
 *
 * \param[in]   ctx       LZW decompression context, updated.
 * \param[in]   input     LZW reading context, updated.
 * \param[out]  code_out  Returns next code after a clear code.
 * \return LZW_OK or error code.
 */
static inline lzw_result lzw__handle_clear(
		struct lzw_ctx *ctx,
		struct lzw_read_ctx *restrict input,
		uint16_t *code_out)
{
	uint16_t code;

	/* Reset table building context */
	ctx->code_size = ctx->initial_code_size;
	ctx->table_size = ctx->eoi_code + 1;

	/* There might be a sequence of clear codes, so process them all */
	do {
		lzw_result res = lzw__read_code(input,
				ctx->code_size, &code);
		if (res != LZW_OK) {
			return res;
		}
	} while (code == ctx->clear_code);

	/* The initial code must be from the initial table. */
	if (code > ctx->clear_code) {
		return LZW_BAD_ICODE;
	}

	*code_out = code;
	return LZW_OK;
}

/* Exported function, documented in lzw.h */
lzw_result lzw_decode_init(
		struct lzw_ctx *ctx,
		uint8_t minimum_code_size,
		const uint8_t *input_data,
		size_t input_length,
		size_t input_pos)
{
	struct lzw_table_entry *table = ctx->table;
	lzw_result res;
	uint16_t code;

	if (minimum_code_size >= LZW_CODE_MAX) {
		return LZW_BAD_ICODE;
	}

	/* Initialise the input reading context */
	ctx->input.data = input_data;
	ctx->input.data_len = input_length;
	ctx->input.data_sb_next = input_pos;

	ctx->input.sb_bit = 0;
	ctx->input.sb_bit_count = 0;

	/* Initialise the table building context */
	ctx->initial_code_size = minimum_code_size + 1;

	ctx->clear_code = (1 << minimum_code_size) + 0;
	ctx->eoi_code   = (1 << minimum_code_size) + 1;

	/* Initialise the standard table entries */
	for (uint16_t i = 0; i < ctx->clear_code; i++) {
		table[i].first = i;
		table[i].chunk[0] = i;
		table[i].count = 1;
	}

	res = lzw__handle_clear(ctx, &ctx->input, &code);
	if (res != LZW_OK) {
		return res;
	}

	/* Store details of this code as "previous code" to the context. */
	ctx->prev_code = code;

	/* Add code to context for immediate output. */
	ctx->stack_base[0] = ctx->table[code].first;
	ctx->output_pos = 0;
	ctx->output_left = 1;

	ctx->has_transparency = false;
	ctx->transparency_idx = 0;
	ctx->colour_map = NULL;

	return LZW_OK;
}

/* Exported function, documented in lzw.h */
lzw_result lzw_decode_init_map(
		struct lzw_ctx *ctx,
		uint8_t minimum_code_size,
		uint32_t transparency_idx,
		const uint32_t *colour_table,
		const uint8_t *input_data,
		size_t input_length,
		size_t input_pos)
{
	lzw_result res;

	if (colour_table == NULL) {
		return LZW_BAD_PARAM;
	}

	res = lzw_decode_init(ctx, minimum_code_size,
			input_data, input_length, input_pos);
	if (res != LZW_OK) {
		return res;
	}

	ctx->has_transparency = (transparency_idx <= 0xFF);
	ctx->transparency_idx = transparency_idx;
	ctx->colour_map = colour_table;

	return LZW_OK;
}

/**
 * Create new table entry, extending the record for an existing code.
 *
 * \param[in]  table      LZW code table, updated.
 * \param[in]  size       Table offset of the new entry.
 * \param[in]  prev_code  Code to extend the record of.
 * \param[in]  value      Last value for new table entry.
 */
static inline void lzw__table_add_entry(
		struct lzw_table_entry *table,
		uint32_t size,
		uint16_t prev_code,
		uint8_t value)
{
	const struct lzw_table_entry *prev = &table[prev_code];
	struct lzw_table_entry *entry = &table[size];
	uint32_t used = prev->count % LZW_CHUNK;

	/* Start a new chunk if the last chunk of the previous code is full.
	 * The values we copy in that case are never used. */
	memcpy(entry->chunk, prev->chunk, LZW_CHUNK);
	entry->chunk[used] = value;
	entry->extends = (used == 0) ? prev_code : prev->extends;
	entry->first = prev->first;
	entry->count = prev->count + 1;
}

/**
 * Write all the values for a code.
 *
 * This always writes whole chunks, so up to LZW_CHUNK - 1 values are written
 * after the end of the record.
 *
 * \param[in]  table   LZW code table.
 * \param[in]  code    LZW code to output values for.
 * \param[in]  output  Where to write the values.
 * \return Number of values in the record.
 */
static inline uint32_t lzw__write_record(
		const struct lzw_table_entry *restrict table,
		uint16_t code,
		uint8_t *restrict output)
{
	const struct lzw_table_entry *entry = &table[code];
	uint32_t count = entry->count;
	uint32_t pos = (count - 1) & ~(LZW_CHUNK - 1);

	memcpy(output + pos, entry->chunk, LZW_CHUNK);
	while (pos != 0) {
		entry = &table[entry->extends];
		pos -= LZW_CHUNK;
		memcpy(output + pos, entry->chunk, LZW_CHUNK);
	}

	return count;
}

/**
 * Fill the start of the output stack.
 *
 * Values that don't fit in `length` are kept on the stack for the next call.
 *
 * \param[in]  ctx      LZW decompression context, updated.
 * \param[in]  length   Number of values wanted, up to LZW_TABLE_ENTRY_MAX.
 * \param[out] written  Returns the number of values on the stack.
 * \return LZW_OK if there are `length` values, or appropriate error code.
 */
static lzw_result lzw__fill_stack(
		struct lzw_ctx *ctx,
		uint32_t length,
		uint32_t *restrict written)
{
	/* The compiler can't keep these in registers if we use the context
	 * directly, since writing to the stack could change them. */
	struct lzw_read_ctx input = ctx->input;
	uint32_t table_size = ctx->table_size;
	uint32_t prev_code = ctx->prev_code;
	uint32_t code_size = ctx->code_size;
	const uint32_t clear_code = ctx->clear_code;

	struct lzw_table_entry *table = ctx->table;
	uint32_t used = ctx->output_left;
	lzw_result res = LZW_OK;

	/* Output values left by the previous call first. */
	memmove(ctx->stack_base, ctx->stack_base + ctx->output_pos, used);

	while (used < length) {
		uint16_t code;

		/* Get a new code from the input */
		res = lzw__read_code(&input, code_size, &code);
		if (res != LZW_OK) {
			break;
		}

		/* Handle the new code */
		if (code > table_size) {
			/* Code is invalid */
			res = LZW_BAD_CODE;
			break;

		} else if (code - clear_code < 2) {
			/* Clear, or End of Information, which follows it */
			if (code != clear_code) {
				res = LZW_EOI_CODE;
				break;
			}

			res = lzw__handle_clear(ctx, &input, &code);
			code_size = ctx->code_size;
			table_size = ctx->table_size;
			if (res != LZW_OK) {
				break;
			}

		} else if (table_size < LZW_TABLE_ENTRY_MAX) {
			lzw__table_add_entry(table, table_size, prev_code,
					table[(code < table_size) ?
					code : prev_code].first);

			/* Ensure code size is increased, if needed. */
			if (table_size == (1u << code_size) - 1 &&
			    code_size < LZW_CODE_MAX) {
				code_size++;
			}
			table_size++;
		}

		used += lzw__write_record(table, code, ctx->stack_base + used);
		prev_code = code;
	}

	ctx->input = input;
	ctx->table_size = table_size;
	ctx->prev_code = prev_code;
	ctx->code_size = code_size;

	*written = (used < length) ? used : length;
	ctx->output_pos = *written;
	ctx->output_left = used - *written;

	return res;
}

/* Exported function, documented in lzw.h */
lzw_result lzw_decode(struct lzw_ctx *ctx,
		const uint8_t *restrict *const restrict output_data,
		uint32_t *restrict                      output_written)
{
	*output_data = ctx->stack_base;

	return lzw__fill_stack(ctx, LZW_TABLE_ENTRY_MAX, output_written);
}

/**
 * Write colour mapped values to the output.
 *
 * \param[in]  ctx     LZW reading context.
 * \param[in]  output  Array to write colours into.
 * \param[in]  count   Number of values to take from the output stack.
 */
static inline void lzw__map_write(
		const struct lzw_ctx *ctx,
		uint32_t *restrict output,
		uint32_t count)
{
	const uint32_t *restrict colour_map = ctx->colour_map;
	const uint8_t *restrict value = ctx->stack_base;

	if (ctx->has_transparency) {
		const uint8_t transparency_idx = ctx->transparency_idx;

		for (uint32_t i = 0; i < count; i++) {
			uint32_t colour = colour_map[value[i]];

			/* No branch, since it would be hard to predict. */
			output[i] = (value[i] == transparency_idx) ?
					output[i] : colour;
		}
	} else {
		for (uint32_t i = 0; i < count; i++) {
			output[i] = colour_map[value[i]];
		}
	}
}

/* Exported function, documented in lzw.h */
lzw_result lzw_decode_map(struct lzw_ctx *ctx,
		uint32_t *restrict output_data,
		uint32_t           output_length,
		uint32_t *restrict output_written)
{
	*output_written = 0;

	if (ctx->colour_map == NULL) {
		return LZW_NO_COLOUR;
	}

	while (*output_written != output_length) {
		uint32_t length = output_length - *output_written;
		uint32_t count;
		lzw_result res;

		if (length > LZW_TABLE_ENTRY_MAX) {
			length = LZW_TABLE_ENTRY_MAX;
		}

		res = lzw__fill_stack(ctx, length, &count);
		lzw__map_write(ctx, output_data + *output_written, count);
		*output_written += count;
		if (res != LZW_OK) {
			return res;
		}
	}

	return LZW_OK;
}
