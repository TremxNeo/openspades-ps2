// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "dots.h"

#include <algorithm>
#include <cmath>

#include "vu0.h"

namespace ps2 {
	bool MoveDot(Dot &dot, const DotStep &step) {
#if PS2_VU0
		long long change;
		asm volatile("lqc2     $vf1, 0x00(%1)\n" // place
		             "lqc2     $vf2, 0x10(%1)\n" // speed, time
		             "lqc2     $vf10, 0x00(%2)\n"
		             "lwc1     $f0, 0x30(%1)\n" // gravity
		             "lwc1     $f1, 0x0c(%2)\n"
		             "vmulaw.xyz  $ACC, $vf1, $vf0w\n"
		             "vmaddx.xyz  $vf4, $vf2, $vf10x\n"
		             "vaddz.xyz   $vf3, $vf1, $vf10z\n"
		             "mul.s    $f0, $f0, $f1\n"
		             "lqc2     $vf5, 0x20(%1)\n" // colour, drag
		             "vsubx.w  $vf2, $vf2, $vf10x\n"
		             "vaddz.xyz   $vf6, $vf4, $vf10z\n"
		             "mfc1     $8, $f0\n"
		             "vmulx.w  $vf5, $vf5, $vf10x\n"
		             "vftoi0.xyz  $vf3, $vf3\n"
		             "qmtc2    $8, $vf7\n" // what gravity adds, in x
		             "vmove.w  $vf4, $vf1\n"
		             "vftoi0.xyz  $vf6, $vf6\n"
		             "vaddx.z  $vf2, $vf2, $vf7x\n"
		             "qmfc2    $8, $vf3\n"
		             "qmfc2    $9, $vf6\n"
		             "vmulaw.xyz  $ACC, $vf2, $vf0w\n"
		             "vmsubw.xyz  $vf2, $vf2, $vf5w\n"
		             "ppach    $8, $9, $8\n" // the low half of each number
		             "pcpyud   $9, $8, $8\n"
		             "xor      %0, $8, $9\n"
		             "dsll     %0, %0, 16\n" // without w
		             : "=r"(change)
		             : "r"(&dot), "r"(&step)
		             : "$8", "$9", "$f0", "$f1", "memory");
		if (change)
			return false;
		asm volatile("sqc2     $vf4, 0x00(%0)\n"
		             "sqc2     $vf2, 0x10(%0)\n"
		             :
		             : "r"(&dot)
		             : "memory");
		return true;
#else
		const float x = dot.x + dot.velocityX * step.dt, y = dot.y + dot.velocityY * step.dt,
		            z = dot.z + dot.velocityZ * step.dt;
		// The console cuts numbers off, so 39.99999 + 64 is not 104 there, but it can be here.
		const auto cell = [](float v) { return floorf(v); };
		if (cell(x) != cell(dot.x) || cell(y) != cell(dot.y) || cell(z) != cell(dot.z))
			return false;
		dot.x = x;
		dot.y = y;
		dot.z = z;
		const float keep = 1.f - dot.drag * step.dt;
		dot.velocityX *= keep;
		dot.velocityY *= keep;
		dot.velocityZ = (dot.velocityZ + dot.gravity * step.fall) * keep;
		dot.timeLeft -= step.dt;
		return true;
#endif
	}

	DotView::DotView(const Camera &cam, const Atmosphere &atmosphere, float width, float height,
	                 float corner, float depth, float mostDepth) {
		/** How far beside the picture the middle of a dot may be, in halves of the picture. */
		constexpr float Margin = 1.2f;
		/** Nothing is closer than this. */
		constexpr float Near = 0.2f;
		const float across = 1.f / (cam.tanX * Margin), down = 1.f / (cam.tanY * Margin);
		// `Camera::Turn`. Both of the last two are how far ahead something is.
		const float turn[3][3] = {
		  {-cam.sinYaw, -cam.cosYaw * cam.sinPitch, cam.cosYaw * cam.cosPitch},
		  {cam.cosYaw, -cam.sinYaw * cam.sinPitch, cam.sinYaw * cam.cosPitch},
		  {0.f, cam.cosPitch, cam.sinPitch}};
		const float at[3] = {cam.x, cam.y, cam.z};
		for (float &v : origin)
			v = 0.f;
		for (int i = 0; i < 3; i++) {
			axes[i][0] = turn[i][0] * across;
			axes[i][1] = turn[i][1] * down;
			axes[i][2] = axes[i][3] = turn[i][2];
			for (int j = 0; j < 4; j++)
				origin[j] -= axes[i][j] * at[i];
			eye[i] = at[i];
		}
		// Then z is less than -w for all that is closer than `Near`, or behind.
		origin[2] -= Near * 2.f;
		eye[3] = 0.f;

		constexpr float Fractions = 16.f;
		scale[0] = width * 0.5f * Margin * Fractions;
		scale[1] = height * 0.5f * Margin * Fractions;
		scale[2] = depth;
		scale[3] = mostDepth;
		middle[0] = (corner + width * 0.5f) * Fractions;
		middle[1] = (corner + height * 0.5f) * Fractions;
		size[0] = width * 0.5f / cam.tanX * Fractions;
		size[1] = height * 0.5f / cam.tanY * Fractions;
		// Water that splashes up past the eye, or a piece of the block right in front of it,
		// would cover half of the picture otherwise.
		constexpr float LargestForDistance = 0.05f;
		size[2] = size[0] * LargestForDistance;
		size[3] = size[1] * LargestForDistance;
		middle[2] = middle[3] = 0.f;
		fog[0] = static_cast<float>(atmosphere.fogColor.x);
		fog[1] = static_cast<float>(atmosphere.fogColor.y);
		fog[2] = static_cast<float>(atmosphere.fogColor.z);
		fog[3] = 0.f;
		steps = atmosphere.stepsPerBlock;
		mostSteps = Atmosphere::Steps;
		smallest = Fractions; // two pixels across
		opaque = 128.f;
		seen = atmosphere.sides;
	}

	int DotView::Draw(const Dot *dots, int count, uint64_t *out) const {
		const uint64_t *const start = out;
#if PS2_VU0
		asm volatile("lqc2     $vf10, 0x00(%0)\n"
		             "lqc2     $vf11, 0x10(%0)\n"
		             "lqc2     $vf12, 0x20(%0)\n"
		             "lqc2     $vf13, 0x30(%0)\n"
		             "lqc2     $vf14, 0x40(%0)\n" // scale
		             "lqc2     $vf15, 0x50(%0)\n" // middle
		             "lqc2     $vf16, 0x60(%0)\n" // size
		             "lqc2     $vf17, 0x70(%0)\n" // eye
		             "lqc2     $vf18, 0x80(%0)\n" // fog
		             "lqc2     $vf19, 0x90(%0)\n" // steps
		             "vsub.xyzw   $vf8, $vf0, $vf0\n"
		             "vsub.xyzw   $vf9, $vf0, $vf0\n"
		             :
		             : "r"(this));
		for (const Dot *dot = dots, *const end = dots + count; dot != end; dot++) {
			int outside, step;
			asm volatile("lqc2     $vf1, 0x00(%1)\n" // place, radius
			             "lqc2     $vf2, 0x10(%1)\n" // speed, time
			             "lqc2     $vf3, 0x20(%1)\n" // colour
			             "vmulax.xyzw  $ACC, $vf10, $vf1x\n"
			             "vmadday.xyzw $ACC, $vf11, $vf1y\n"
			             "vmaddaz.xyzw $ACC, $vf12, $vf1z\n"
			             "vmaddw.xyzw  $vf4, $vf13, $vf0w\n" // where in the picture
			             "vsub.xy  $vf5, $vf1, $vf17\n"
			             "vsub.xyz $vf21, $vf3, $vf18\n"
			             "vminiw.w $vf21, $vf2, $vf0w\n"
			             "vclipw.xyz   $vf4, $vf4w\n"
			             "vdiv     $Q, $vf0w, $vf4w\n"
			             "vmul.xy  $vf5, $vf5, $vf5\n"
			             "vmulw.w  $vf21, $vf21, $vf19w\n"
			             "vnop\n"
			             "vnop\n"
			             "vaddy.x  $vf5, $vf5, $vf5y\n"
			             "cfc2     %0, $vi18\n"
			             : "=r"(outside)
			             : "r"(dot));
			if (outside & 0x3f)
				continue;
			asm volatile("vwaitq\n"
			             "vmulq.xyz   $vf6, $vf14, $Q\n"
			             "vmulq.xy    $vf7, $vf16, $Q\n"
			             "vsqrt    $Q, $vf5x\n" // how far away, on the map
			             "vmulaw.xy   $ACC, $vf15, $vf0w\n"
			             "vminiw.z    $vf6, $vf6, $vf14w\n"
			             "vmulw.xy    $vf7, $vf7, $vf1w\n" // half the size
			             "vmadd.xy    $vf20, $vf4, $vf6\n" // the middle
			             "vaddz.z  $vf8, $vf0, $vf6z\n"
			             "vaddz.z  $vf9, $vf0, $vf6z\n"
			             "vmaxz.xy $vf7, $vf7, $vf19z\n"
			             "vminiz.x $vf7, $vf7, $vf16z\n"
			             "vminiw.y $vf7, $vf7, $vf16w\n"
			             "vwaitq\n"
			             "vmulq.x  $vf5, $vf19, $Q\n"
			             "vsub.xy  $vf8, $vf20, $vf7\n"
			             "vadd.xy  $vf9, $vf20, $vf7\n"
			             "vminiy.x $vf5, $vf5, $vf19y\n"
			             "vftoi0.xyzw $vf8, $vf8\n"
			             "vftoi0.xyzw $vf9, $vf9\n"
			             "vftoi0.x $vf5, $vf5\n"
			             "qmfc2    $8, $vf8\n"
			             "qmfc2    $9, $vf9\n"
			             "ppach    $8, $9, $8\n" // the GS wants 16 bits of each
			             "qmfc2    %0, $vf5\n"
			             "sq       $8, 0x10(%1)\n"
			             "andi     %0, %0, 0xff\n"
			             : "=r"(step)
			             : "r"(out)
			             : "$8", "$9", "memory");
			asm volatile("lqc2     $vf22, 0x00(%0)\n"
			             "vmulaw.xyz  $ACC, $vf18, $vf0w\n"
			             "vmadd.xyz   $vf21, $vf21, $vf22\n"
			             "vftoi0.xyzw $vf21, $vf21\n"
			             "qmfc2    $8, $vf21\n"
			             "ppach    $8, $0, $8\n"
			             "ppacb    $8, $0, $8\n"
			             "sq       $8, 0x00(%1)\n"
			             :
			             : "r"(seen + step), "r"(out)
			             : "$8", "memory");
			out += 4;
		}
#else
		for (const Dot *dot = dots, *const end = dots + count; dot != end; dot++) {
			float at[4];
			for (int i = 0; i < 4; i++)
				at[i] = axes[0][i] * dot->x + axes[1][i] * dot->y + axes[2][i] * dot->z + origin[i];
			if (at[2] < -fabsf(at[3]) || fabsf(at[0]) > at[3] || fabsf(at[1]) > at[3])
				continue;
			const float q = 1.f / at[3];
			const float x = middle[0] + at[0] * scale[0] * q, y = middle[1] + at[1] * scale[1] * q;
			const float w = std::min(std::max(size[0] * q * dot->radius, smallest), size[2]),
			            h = std::min(std::max(size[1] * q * dot->radius, smallest), size[3]);
			const float dx = dot->x - eye[0], dy = dot->y - eye[1];
			const Atmosphere::Seen &s =
			  seen[static_cast<int>(std::min(sqrtf(dx * dx + dy * dy) * steps, mostSteps))];
			const auto part = [](float lit, float fog, float amount) {
				return static_cast<uint32_t>(static_cast<int>(fog + (lit - fog) * amount));
			};
			const auto fixed = [](float v) { return static_cast<uint32_t>(static_cast<int>(v)); };
			const uint32_t depth = fixed(std::min(scale[2] * q, scale[3]));
			out[0] = part(dot->r, fog[0], s.r) | (part(dot->g, fog[1], s.g) << 8) |
			         (part(dot->b, fog[2], s.b) << 16) |
			         (fixed(std::min(dot->timeLeft, 1.f) * opaque) << 24);
			out[1] = 0;
			out[2] = fixed(x - w) | (fixed(y - h) << 16) | (static_cast<uint64_t>(depth) << 32);
			out[3] = fixed(x + w) | (fixed(y + h) << 16) | (static_cast<uint64_t>(depth) << 32);
			out += 4;
		}
#endif
		return static_cast<int>((out - start) / 4);
	}
} // namespace ps2
