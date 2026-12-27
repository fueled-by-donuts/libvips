/* Cast float images to uchar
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
#include <climits>

#include <vips/vips.h>
#include <vips/vector.h>
#include <vips/debug.h>
#include <vips/internal.h>

#include "pconversion.h"

#ifdef HAVE_HWY

#undef HWY_TARGET_INCLUDE
#define HWY_TARGET_INCLUDE "libvips/conversion/cast_hwy.cpp"
#include <hwy/foreach_target.h>
#include <hwy/highway.h>

namespace HWY_NAMESPACE {

using namespace hwy::HWY_NAMESPACE;

// Compat for Highway versions < 1.2.0
#if HWY_MAJOR == 1 && HWY_MINOR < 2
#undef ConvertInRangeTo
#define ConvertInRangeTo ConvertTo
#endif

using DF = ScalableTag<float>;
using DI32 = RebindToSigned<DF>;
using DI16 = RepartitionToNarrow<DI32>;
using DU8 = Repartition<uint8_t, DF>;
constexpr DF df;
constexpr DI32 di32;
constexpr DI16 di16;
constexpr DU8 du8;

#if HWY_TARGET != HWY_SCALAR

/* Negative values and NaN become zero, as they do in the C path on x86 and ARM.
 * Max() is not enough for this: what it returns for a NaN depends on the target,
 * and some compilers turn the compare and select into one. So clear the result
 * for NaN at the end.
 */
static HWY_ATTR HWY_INLINE Vec<DI32>
vips_cast_float_load(const float *p)
{
	auto pix = LoadU(df, p);
	auto positive = IfThenElseZero(Gt(pix, Zero(df)), pix);

	auto clipped = Min(positive, Set(df, UCHAR_MAX));
	auto valid = VecFromMask(df, Eq(pix, pix));

	return ConvertInRangeTo(di32, And(clipped, valid));
}

#endif /*HWY_TARGET != HWY_SCALAR*/

HWY_ATTR void
vips_cast_float_uchar_hwy(VipsPel *pout, VipsPel *pin, int32_t ne)
{
#if HWY_TARGET != HWY_SCALAR
	const int32_t N = Lanes(df);

	auto *HWY_RESTRICT p = (float *) pin;
	auto *HWY_RESTRICT q = (uint8_t *) pout;

	int32_t x = 0;
	for (; x + 4 * N <= ne; x += 4 * N) {
		auto lo = OrderedDemote2To(di16,
			vips_cast_float_load(p + x),
			vips_cast_float_load(p + x + N));
		auto hi = OrderedDemote2To(di16,
			vips_cast_float_load(p + x + 2 * N),
			vips_cast_float_load(p + x + 3 * N));

		StoreU(OrderedDemote2To(du8, lo, hi), du8, q + x);
	}

	/* `ne` was not a multiple of the vector length;
	 * proceed one by one.
	 */
	for (; x < ne; ++x)
		q[x] = VIPS_CLIP(0, (double) p[x], UCHAR_MAX);
#endif
}

} /*namespace HWY_NAMESPACE*/

#if HWY_ONCE
HWY_EXPORT(vips_cast_float_uchar_hwy);

void
vips_cast_float_uchar_hwy(VipsPel *pout, VipsPel *pin, int ne)
{
	/* clang-format off */
	HWY_DYNAMIC_DISPATCH(vips_cast_float_uchar_hwy)(pout, pin, ne);
	/* clang-format on */
}
#endif /*HWY_ONCE*/

#endif /*HAVE_HWY*/
