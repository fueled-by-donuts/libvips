/* Multiply the pels of a uchar image by a scale that depends on their alpha,
 * for premultiply and unpremultiply
 */

/*

	This file is part of VIPS.

	VIPS is free software; you can redistribute it and/or modify
	it under the terms of the GNU Lesser General Public License as published by
	the Free Software Foundation; either version 2 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU Lesser General Public License for more details.

	You should have received a copy of the GNU Lesser General Public License
	along with this program; if not, write to the Free Software
	Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA
	02110-1301  USA

 */

/*

	These files are distributed with VIPS - http://www.vips.ecs.soton.ac.uk

 */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif /*HAVE_CONFIG_H*/
#include <glib/gi18n-lib.h>

#include <cstdint>

#include <vips/vips.h>
#include <vips/vector.h>
#include <vips/debug.h>
#include <vips/internal.h>

#include "pconversion.h"

#ifdef HAVE_HWY

#undef HWY_TARGET_INCLUDE
#define HWY_TARGET_INCLUDE "libvips/conversion/premultiply_hwy.cpp"
#include <hwy/foreach_target.h>
#include <hwy/highway.h>

namespace HWY_NAMESPACE {

using namespace hwy::HWY_NAMESPACE;

#if HWY_TARGET != HWY_SCALAR

constexpr FixedTag<float, 4> df4;

/* The vectors we work in: two RGBA pels with 256-bit vectors, or one.
 */
#undef PREMULTIPLY_WIDE
#if HWY_ARCH_X86 && HWY_TARGET <= HWY_AVX2
#define PREMULTIPLY_WIDE
constexpr FixedTag<float, 8> df;
#else
constexpr FixedTag<float, 4> df;
#endif

using VF = Vec<decltype(df)>;

/* Fetch the scales for the next vector of pels.
 */
static HWY_ATTR HWY_INLINE const float *
vips_premultiply_scale(const float *scale, uint8_t alpha)
{
	return scale + (size_t) alpha * 4;
}

static HWY_ATTR HWY_INLINE VF
vips_premultiply_scale_rgba(const float *scale, const uint8_t *p)
{
#ifdef PREMULTIPLY_WIDE
	return Combine(df,
		LoadU(df4, vips_premultiply_scale(scale, p[7])),
		LoadU(df4, vips_premultiply_scale(scale, p[3])));
#else
	return LoadU(df4, vips_premultiply_scale(scale, p[3]));
#endif
}

static HWY_ATTR HWY_INLINE Vec<decltype(df4)>
vips_premultiply_scale_two(const float *scale, const uint8_t *p)
{
	const float *scale0 = vips_premultiply_scale(scale, p[1]) + 2;
	const float *scale1 = vips_premultiply_scale(scale, p[3]) + 2;

#if HWY_ARCH_RVV
	/* There's no Combine() for these vectors on RVV.
	 */
	HWY_ALIGN float two[4] = { scale0[0], scale0[1], scale1[0], scale1[1] };

	return Load(df4, two);
#else
	constexpr FixedTag<float, 2> df2;

	return Combine(df4, LoadU(df2, scale1), LoadU(df2, scale0));
#endif
}

static HWY_ATTR HWY_INLINE VF
vips_premultiply_scale_greya(const float *scale, const uint8_t *p)
{
#ifdef PREMULTIPLY_WIDE
	return Combine(df,
		vips_premultiply_scale_two(scale, p + 4),
		vips_premultiply_scale_two(scale, p));
#else
	return vips_premultiply_scale_two(scale, p);
#endif
}

#endif /*HWY_TARGET != HWY_SCALAR*/

HWY_ATTR void
vips_premultiply_uchar_hwy(VipsPel *pout, VipsPel *pin,
	int32_t width, int32_t bands, const float *HWY_RESTRICT scale)
{
#if HWY_TARGET != HWY_SCALAR
	constexpr RebindToSigned<decltype(df)> di32;
	constexpr Rebind<uint8_t, decltype(df)> du8;

	const int32_t N = Lanes(df);
	const int32_t ne = width * bands;

	auto *HWY_RESTRICT p = (uint8_t *) pin;
	auto *HWY_RESTRICT q = (float *) pout;

	int32_t x = 0;
	for (; x + N <= ne; x += N) {
		auto pel = ConvertTo(df, PromoteTo(di32, LoadU(du8, p + x)));
		auto pel_scale = bands == 4
			? vips_premultiply_scale_rgba(scale, p + x)
			: vips_premultiply_scale_greya(scale, p + x);

		StoreU(Mul(pel, pel_scale), df, q + x);
	}

	/* The remaining pels.
	 */
	for (; x < ne; x += bands) {
		const float *pel_scale =
			vips_premultiply_scale(scale, p[x + bands - 1]) + 4 - bands;

		for (int32_t i = 0; i < bands; ++i)
			q[x + i] = p[x + i] * pel_scale[i];
	}
#endif
}

} /*namespace HWY_NAMESPACE*/

#if HWY_ONCE
HWY_EXPORT(vips_premultiply_uchar_hwy);

void
vips_premultiply_uchar_hwy(VipsPel *pout, VipsPel *pin,
	int width, int bands, const float *restrict scale)
{
	/* clang-format off */
	HWY_DYNAMIC_DISPATCH(vips_premultiply_uchar_hwy)(pout, pin,
		width, bands, scale);
	/* clang-format on */
}
#endif /*HWY_ONCE*/

#endif /*HAVE_HWY*/
