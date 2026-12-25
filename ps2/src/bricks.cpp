// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "bricks.h"

#include <algorithm>
#include <cmath>

// see dots.cpp
#if defined(_EE) && !defined(PS2_DOTS_WITHOUT_VU0)
#define PS2_VU0 1
#else
#define PS2_VU0 0
#endif

using spades::MakeVector3;
using spades::SampleRandomFloat;
using spades::Vector3;

namespace ps2 {
	namespace {
		Vector3 RandomDirection() {
			const float x = SampleRandomFloat() - SampleRandomFloat();
			const float y = SampleRandomFloat() - SampleRandomFloat();
			const float z = SampleRandomFloat() - SampleRandomFloat();
			return MakeVector3(x, y, z);
		}
	} // namespace

#pragma mark - VU0

	bool MoveBrick(Brick &brick, const BrickStep &step) {
#if PS2_VU0
		long long change;
		asm volatile("lqc2     $vf1, 0x00(%1)\n" // place, time
		             "lqc2     $vf2, 0x10(%1)\n" // speed, gravity
		             "lqc2     $vf3, 0x20(%1)\n" // axis, drag
		             "lqc2     $vf4, 0x30(%1)\n" // axis
		             "lqc2     $vf5, 0x40(%1)\n" // spin, radius
		             "lqc2     $vf10, 0x00(%2)\n"
		             "lqc2     $vf9, 0x10(%2)\n"
		             "vmulaw.xyz  $ACC, $vf1, $vf0w\n"
		             "vmaddx.xyz  $vf6, $vf2, $vf10x\n" // the new place
		             "vaddz.xyz   $vf7, $vf1, $vf10z\n"
		             "vopmula.xyz $ACC, $vf5, $vf3\n"
		             "vopmsub.xyz $vf15, $vf3, $vf5\n" // spin x axis
		             "vopmula.xyz $ACC, $vf5, $vf4\n"
		             "vopmsub.xyz $vf16, $vf4, $vf5\n"
		             "vaddz.xyz   $vf8, $vf6, $vf10z\n"
		             "vaddw.xyz   $vf11, $vf7, $vf5w\n"
		             "vmulaw.xyz  $ACC, $vf3, $vf0w\n"
		             "vmaddx.xyz  $vf15, $vf15, $vf10x\n"
		             "vsubw.xyz   $vf12, $vf7, $vf5w\n"
		             "vmulaw.xyz  $ACC, $vf4, $vf0w\n"
		             "vmaddx.xyz  $vf16, $vf16, $vf10x\n"
		             "vaddw.xyz   $vf13, $vf8, $vf5w\n"
		             "vsubw.xyz   $vf14, $vf8, $vf5w\n"
		             "vmul.xyz    $vf17, $vf15, $vf15\n"
		             "vaddy.x     $vf19, $vf0, $vf9y\n"
		             "vmul.xyz    $vf18, $vf15, $vf16\n"
		             "vftoi0.xyz  $vf11, $vf11\n"
		             "vftoi0.xyz  $vf13, $vf13\n"
		             "vaddy.x     $vf17, $vf17, $vf17y\n"
		             "vftoi0.xyz  $vf12, $vf12\n"
		             "vaddy.x     $vf18, $vf18, $vf18y\n"
		             "vftoi0.xyz  $vf14, $vf14\n"
		             "qmfc2    $8, $vf11\n"
		             "qmfc2    $9, $vf13\n"
		             "vaddz.x     $vf17, $vf17, $vf17z\n"
		             "vaddz.x     $vf18, $vf18, $vf18z\n"
		             "qmfc2    $10, $vf12\n"
		             "qmfc2    $11, $vf14\n"
		             "pxor     $8, $8, $9\n"
		             "vmulx.x     $vf17, $vf17, $vf9x\n"
		             "pxor     $10, $10, $11\n"
		             "por      $8, $8, $10\n"
		             "ppach    $8, $0, $8\n" // the low half of each number
		             "vmove.w     $vf15, $vf3\n"
		             "vsub.x      $vf17, $vf19, $vf17\n"
		             "vmove.w     $vf16, $vf4\n"
		             "dsll     %0, $8, 16\n" // without w
		             "vmulx.xyz   $vf15, $vf15, $vf17x\n" // 1 long again, nearly
		             "vmulaw.xyz  $ACC, $vf16, $vf0w\n"
		             "vmsubx.xyz  $vf16, $vf15, $vf18x\n"
		             "vmul.xyz    $vf17, $vf16, $vf16\n"
		             "vaddy.x     $vf17, $vf17, $vf17y\n"
		             "vaddz.x     $vf17, $vf17, $vf17z\n"
		             "sqc2     $vf15, 0x20(%1)\n"
		             "vmulx.x     $vf17, $vf17, $vf9x\n"
		             "vsub.x      $vf17, $vf19, $vf17\n"
		             "vmulx.xyz   $vf16, $vf16, $vf17x\n"
		             "sqc2     $vf16, 0x30(%1)\n"
		             : "=r"(change)
		             : "r"(&brick), "r"(&step)
		             : "$8", "$9", "$10", "$11", "memory");
		if (change)
			return false;
		asm volatile("vmulw.w     $vf20, $vf2, $vf10w\n" // what gravity adds
		             "vmulx.w     $vf22, $vf3, $vf10x\n"
		             "vsubx.w     $vf6, $vf1, $vf10x\n"
		             "vmove.xyzw  $vf21, $vf2\n"
		             "vaddw.z     $vf21, $vf2, $vf20w\n"
		             "vmulaw.xyz  $ACC, $vf21, $vf0w\n"
		             "vmsubw.xyz  $vf21, $vf21, $vf22w\n"
		             "sqc2     $vf6, 0x00(%0)\n"
		             "sqc2     $vf21, 0x10(%0)\n"
		             :
		             : "r"(&brick)
		             : "memory");
		return true;
#else
		Vector3 x = MakeVector3(brick.axisX[0], brick.axisX[1], brick.axisX[2]),
		        y = MakeVector3(brick.axisY[0], brick.axisY[1], brick.axisY[2]);
		const Vector3 spin = MakeVector3(brick.spin[0], brick.spin[1], brick.spin[2]);
		x += Vector3::Cross(spin, x) * step.dt;
		y += Vector3::Cross(spin, y) * step.dt;
		const float both = Vector3::Dot(x, y);
		x = x * (step.more - Vector3::Dot(x, x) * step.half); // 1 long again, nearly
		y -= x * both;
		y = y * (step.more - Vector3::Dot(y, y) * step.half);
		brick.axisX[0] = x.x, brick.axisX[1] = x.y, brick.axisX[2] = x.z;
		brick.axisY[0] = y.x, brick.axisY[1] = y.y, brick.axisY[2] = y.z;

		const float from[3] = {brick.x, brick.y, brick.z};
		const float to[3] = {brick.x + brick.velocityX * step.dt, brick.y + brick.velocityY * step.dt,
		                     brick.z + brick.velocityZ * step.dt};
		for (int i = 0; i < 3; i++)
			for (float side : {-brick.radius, brick.radius})
				if (floorf(from[i] + side) != floorf(to[i] + side)) // see `MoveDot`
					return false;
		brick.x = to[0];
		brick.y = to[1];
		brick.z = to[2];
		const float keep = 1.f - brick.drag * step.dt;
		brick.velocityX *= keep;
		brick.velocityY *= keep;
		brick.velocityZ = (brick.velocityZ + brick.gravity * step.fall) * keep;
		brick.timeLeft -= step.dt;
		return true;
#endif
	}

	BrickView::BrickView(const Camera &cam, const Atmosphere &atmosphere, float width, float height,
	                     float corner, float depth, float mostDepth)
	    : DotView(cam, atmosphere, width, height, corner, depth, mostDepth), large(1.e10f),
	      bright(192.f / 256.f), slope(-0.707f * 62.f / 256.f), away(3.5f) {}

	int BrickView::Draw(const Brick *bricks, int count, uint64_t prim, uint64_t *out) const {
		const uint64_t *const start = out;
#if PS2_VU0
// one corner after the other, while the next division is still on its way
#define DIVIDE(corner) "vdiv     $Q, $vf0w, $vf" corner "w\n"
#define SCALE(scale)                                                                               \
	"vwaitq\n"                                                                                     \
	"vmulq.xyz   $vf" scale ", $vf14, $Q\n"
#define PLACE(at, corner, scale)                                                                   \
	"vmadd.xy    $vf" at ", $vf" corner ", $vf" scale "\n"                                         \
	"vminiw.z    $vf" at ", $vf" scale ", $vf14w\n"
#define ROUND(at) "vftoi0.xyz  $vf" at ", $vf" at "\n"
#define STORE(at, where)                                                                           \
	"qmfc2    $8, $vf" at "\n"                                                                     \
	"ppach    $8, $0, $8\n"                                                                        \
	"sd       $8, " where "(%0)\n"
		asm volatile("lqc2     $vf10, 0x00(%0)\n"
		             "lqc2     $vf11, 0x10(%0)\n"
		             "lqc2     $vf12, 0x20(%0)\n"
		             "lqc2     $vf13, 0x30(%0)\n"
		             "lqc2     $vf14, 0x40(%0)\n" // scale
		             "lqc2     $vf15, 0x50(%0)\n" // middle
		             "lqc2     $vf17, 0x70(%0)\n" // eye
		             "lqc2     $vf18, 0x80(%0)\n" // fog
		             "lqc2     $vf19, 0x90(%0)\n" // steps
		             "lqc2     $vf20, 0x00(%1)\n" // large, bright, slope, away
		             :
		             : "r"(this), "r"(&large));
		for (const Brick *brick = bricks, *const end = bricks + count; brick != end; brick++) {
			int outside, step;
			asm volatile("lqc2     $vf1, 0x00(%1)\n" // place, time
			             "lqc2     $vf6, 0x60(%1)\n" // colour, reach
			             "lqc2     $vf3, 0x20(%1)\n" // axes
			             "lqc2     $vf4, 0x30(%1)\n"
			             "lqc2     $vf5, 0x50(%1)\n" // half
			             "vmulax.xyzw  $ACC, $vf10, $vf1x\n"
			             "vmadday.xyzw $ACC, $vf11, $vf1y\n"
			             "vmaddaz.xyzw $ACC, $vf12, $vf1z\n"
			             "vmaddw.xyzw  $vf2, $vf13, $vf0w\n" // where in the picture
			             "vmulw.w      $vf7, $vf6, $vf20w\n"
			             "vsub.xyz     $vf9, $vf17, $vf1\n" // to the eye
			             "vopmula.xyz  $ACC, $vf3, $vf4\n"
			             "vopmsub.xyz  $vf7, $vf4, $vf3\n" // the third axis
			             "vsubw.z      $vf2, $vf2, $vf7w\n"
			             "vmul.xy      $vf8, $vf9, $vf9\n"
			             "vmul.xyz     $vf21, $vf3, $vf9\n"
			             "vmul.xyz     $vf22, $vf4, $vf9\n"
			             "vclipw.xyz   $vf2, $vf2w\n"
			             "vmul.xyz     $vf23, $vf7, $vf9\n"
			             "vaddy.x      $vf8, $vf8, $vf8y\n"
			             "vaddy.x      $vf21, $vf21, $vf21y\n"
			             "vaddx.y      $vf22, $vf22, $vf22x\n"
			             "vaddx.z      $vf23, $vf23, $vf23x\n"
			             "cfc2     %0, $vi18\n"
			             : "=r"(outside)
			             : "r"(brick));
			if (outside & 0x3f)
				continue;
			asm volatile("vsqrt    $Q, $vf8x\n" // how far away, on the map
			             "vaddz.x      $vf21, $vf21, $vf21z\n"
			             "vaddz.y      $vf22, $vf22, $vf22z\n"
			             "vaddy.z      $vf23, $vf23, $vf23y\n"
			             "vsubw.x      $vf25, $vf0, $vf0w\n"
			             "vmulx.x      $vf24, $vf21, $vf20x\n" // which side one can see: 1 or -1
			             "vmulx.y      $vf24, $vf22, $vf20x\n"
			             "vmulx.z      $vf24, $vf23, $vf20x\n"
			             "vwaitq\n"
			             "vmulq.x      $vf8, $vf19, $Q\n"
			             "vminiw.xyz   $vf24, $vf24, $vf0w\n"
			             "vaddz.y      $vf21, $vf3, $vf3z\n"
			             "vaddz.y      $vf22, $vf4, $vf4z\n"
			             "vaddz.y      $vf23, $vf7, $vf7z\n"
			             "vminiy.x     $vf8, $vf8, $vf19y\n"
			             "vmaxx.xyz    $vf24, $vf24, $vf25x\n"
			             "vaddy.x      $vf26, $vf0, $vf21y\n"
			             "vaddy.y      $vf26, $vf0, $vf22y\n"
			             "vaddy.z      $vf26, $vf0, $vf23y\n"
			             "vftoi0.x     $vf8, $vf8\n"
			             "vmul.xyz     $vf5, $vf5, $vf24\n"
			             "vmul.xyz     $vf26, $vf26, $vf24\n"
			             "qmfc2    %0, $vf8\n"
			             "vmulx.xyz    $vf3, $vf3, $vf5x\n" // from the middle to three sides
			             "vmuly.xyz    $vf4, $vf4, $vf5y\n"
			             "vmulz.xyz    $vf7, $vf7, $vf5z\n"
			             "vmulz.xyz    $vf26, $vf26, $vf20z\n"
			             "andi     %0, %0, 0xff\n"
			             "sll      %0, %0, 4\n"
			             "vmulax.xyzw  $ACC, $vf10, $vf3x\n"
			             "vmadday.xyzw $ACC, $vf11, $vf3y\n"
			             "vmaddz.xyzw  $vf21, $vf12, $vf3z\n"
			             "vmulax.xyzw  $ACC, $vf10, $vf4x\n"
			             "vmadday.xyzw $ACC, $vf11, $vf4y\n"
			             "vmaddz.xyzw  $vf22, $vf12, $vf4z\n"
			             "vmulax.xyzw  $ACC, $vf10, $vf7x\n"
			             "vmadday.xyzw $ACC, $vf11, $vf7y\n"
			             "vmaddz.xyzw  $vf23, $vf12, $vf7z\n"
			             "vaddy.xyz    $vf26, $vf26, $vf20y\n" // how bright they are
			             : "=r"(step));
			asm volatile("lqc2     $vf8, 0x00(%1)\n"
			             "vminiw.w     $vf1, $vf1, $vf0w\n"
			             "vadd.xyzw    $vf27, $vf2, $vf21\n"
			             "vadd.xyzw    $vf21, $vf21, $vf21\n"
			             "vmul.xyz     $vf6, $vf6, $vf8\n"
			             "vmulaw.xyz   $ACC, $vf18, $vf0w\n"
			             "vmsub.xyz    $vf9, $vf18, $vf8\n"
			             "vmulw.w      $vf1, $vf1, $vf19w\n"
			             "vadd.xyzw    $vf27, $vf27, $vf22\n"
			             "vadd.xyzw    $vf22, $vf22, $vf22\n"
			             "vmulaw.xyz   $ACC, $vf9, $vf0w\n"
			             "vmaddx.xyz   $vf3, $vf6, $vf26x\n" // three colours
			             "vmaddy.xyz   $vf4, $vf6, $vf26y\n"
			             "vmaddz.xyz   $vf5, $vf6, $vf26z\n"
			             "vadd.xyzw    $vf27, $vf27, $vf23\n" // the closest corner
			             "vadd.xyzw    $vf23, $vf23, $vf23\n"
			             "vmove.w      $vf3, $vf1\n"
			             "vmove.w      $vf4, $vf1\n"
			             "vmove.w      $vf5, $vf1\n"
			             "vsub.xyzw    $vf28, $vf27, $vf23\n" // and around it
			             "vsub.xyzw    $vf30, $vf27, $vf22\n"
			             "vsub.xyzw    $vf25, $vf27, $vf21\n"
			             "vftoi0.xyzw  $vf3, $vf3\n"
			             "vftoi0.xyzw  $vf4, $vf4\n"
			             "vftoi0.xyzw  $vf5, $vf5\n"
			             "vsub.xyzw    $vf29, $vf28, $vf22\n"
			             "vsub.xyzw    $vf31, $vf30, $vf21\n"
			             "vsub.xyzw    $vf26, $vf25, $vf23\n"
			             "qmfc2    $8, $vf3\n"
			             "qmfc2    $9, $vf4\n"
			             "ppach    $8, $9, $8\n"
			             "qmfc2    $9, $vf5\n"
			             "vsub.xyzw    $vf6, $vf0, $vf0\n"
			             "vsub.xyzw    $vf7, $vf0, $vf0\n"
			             "ppach    $9, $0, $9\n"
			             "ppacb    $8, $9, $8\n" // now 32 bits for each colour
			             "vsub.xyzw    $vf8, $vf0, $vf0\n"
			             "vmulaw.xy    $ACC, $vf15, $vf0w\n"
			             "sd       %2, 0x00(%0)\n"
			             "dsrl32   $9, $8, 0\n"
			             "sd       $8, 0x08(%0)\n"
			             "sd       $9, 0x48(%0)\n"
			             "pcpyud   $8, $8, $8\n"
			             "sd       $8, 0x30(%0)\n"
			             // the corners
			             DIVIDE("27") SCALE("16")
			             DIVIDE("28") PLACE("6", "27", "16") SCALE("24")
			             DIVIDE("29") PLACE("7", "28", "24") ROUND("6") SCALE("16")
			             DIVIDE("30") PLACE("8", "29", "16") ROUND("7") STORE("6", "0x10") SCALE("24")
			             DIVIDE("31") PLACE("6", "30", "24") ROUND("8")
			             "qmfc2    $8, $vf7\n" // it closes the circle, too
			             "ppach    $8, $0, $8\n"
			             "sd       $8, 0x18(%0)\n"
			             "sd       $8, 0x58(%0)\n"
			             SCALE("16")
			             DIVIDE("25") PLACE("7", "31", "16") ROUND("6") STORE("8", "0x20") SCALE("24")
			             DIVIDE("26") PLACE("8", "25", "24") ROUND("7") STORE("6", "0x28") SCALE("16")
			             PLACE("6", "26", "16") ROUND("8") STORE("7", "0x38") ROUND("6")
			             STORE("8", "0x40") STORE("6", "0x50")
			             :
			             : "r"(out), "r"(reinterpret_cast<const char *>(seen) + step), "r"(prim)
			             : "$8", "$9", "memory");
			out += Words;
		}
#undef DIVIDE
#undef SCALE
#undef PLACE
#undef ROUND
#undef STORE
#else
		struct Corner {
			float v[4];
			Corner operator+(const Corner &o) const {
				return {{v[0] + o.v[0], v[1] + o.v[1], v[2] + o.v[2], v[3] + o.v[3]}};
			}
			Corner operator-(const Corner &o) const {
				return {{v[0] - o.v[0], v[1] - o.v[1], v[2] - o.v[2], v[3] - o.v[3]}};
			}
		};
		const auto turn = [&](const Vector3 &v) {
			Corner c;
			for (int i = 0; i < 4; i++)
				c.v[i] = axes[0][i] * v.x + axes[1][i] * v.y + axes[2][i] * v.z;
			return c;
		};
		for (const Brick *brick = bricks, *const end = bricks + count; brick != end; brick++) {
			const Vector3 place = MakeVector3(brick->x, brick->y, brick->z);
			const Corner center = turn(place) + Corner{{origin[0], origin[1], origin[2], origin[3]}};
			if (center.v[2] - brick->reach * away < -fabsf(center.v[3]) ||
			    fabsf(center.v[0]) > center.v[3] || fabsf(center.v[1]) > center.v[3])
				continue;
			const Vector3 toEye = MakeVector3(eye[0], eye[1], eye[2]) - place;
			Vector3 side[3];
			side[0] = MakeVector3(brick->axisX[0], brick->axisX[1], brick->axisX[2]);
			side[1] = MakeVector3(brick->axisY[0], brick->axisY[1], brick->axisY[2]);
			side[2] = Vector3::Cross(side[0], side[1]);
			const Atmosphere::Seen &s = seen[static_cast<int>(
			  std::min(sqrtf(toEye.x * toEye.x + toEye.y * toEye.y) * steps, mostSteps))];
			const float lit[3] = {brick->r, brick->g, brick->b}, amount[3] = {s.r, s.g, s.b};
			uint64_t colors[3];
			Corner across[3];
			for (int i = 0; i < 3; i++) {
				// which side one can see: 1 or -1
				const float which =
				  std::max(std::min(Vector3::Dot(side[i], toEye) * large, 1.f), -1.f);
				const float light = bright + (side[i].y + side[i].z) * which * slope;
				colors[i] = static_cast<uint32_t>(std::min(brick->timeLeft, 1.f) * opaque) << 24;
				for (int k = 0; k < 3; k++)
					colors[i] |= static_cast<uint32_t>(fog[k] - fog[k] * amount[k] +
					                                   lit[k] * amount[k] * light)
					             << (k * 8);
				across[i] = turn(side[i] * (which * brick->half[i]));
			}
			const Corner closest = center + across[0] + across[1] + across[2];
			for (Corner &c : across)
				c = c + c;
			const Corner around[6] = {closest - across[2],
			                          closest - across[2] - across[1],
			                          closest - across[1],
			                          closest - across[1] - across[0],
			                          closest - across[0],
			                          closest - across[0] - across[2]};
			const auto place2 = [&](const Corner &c) {
				const float q = 1.f / c.v[3];
				const auto fixed = [](float v) { return static_cast<uint64_t>(static_cast<int>(v)); };
				return fixed(middle[0] + c.v[0] * scale[0] * q) |
				       (fixed(middle[1] + c.v[1] * scale[1] * q) << 16) |
				       (fixed(std::min(scale[2] * q, scale[3])) << 32);
			};
			out[0] = prim;
			out[1] = colors[0];
			out[2] = place2(closest);
			out[3] = out[11] = place2(around[0]);
			out[4] = place2(around[1]);
			out[5] = place2(around[2]);
			out[6] = colors[2];
			out[7] = place2(around[3]);
			out[8] = place2(around[4]);
			out[9] = colors[1];
			out[10] = place2(around[5]);
			out += Words;
		}
#endif
		return static_cast<int>((out - start) / Words);
	}

#pragma mark - The rest

	Brick &Bricks::Add(Vector3 position, Vector3 velocity, Vector3 half, uint32_t color, float time) {
		if (count == Max)
			oldest = (oldest + 1) % Max;
		Brick &b = bricks[count < Max ? count++ : oldest];
		b.x = position.x;
		b.y = position.y;
		b.z = position.z;
		b.timeLeft = time;
		b.velocityX = velocity.x;
		b.velocityY = velocity.y;
		b.velocityZ = velocity.z;
		b.gravity = 1.f;
		b.drag = .2f;
		b.noise = 0.f;
		// straight, as the blocks are
		for (int i = 0; i < 3; i++) {
			b.axisX[i] = i == 0;
			b.axisY[i] = i == 1;
		}
		const Vector3 spin = RandomDirection() * 14.f;
		b.spin[0] = spin.x;
		b.spin[1] = spin.y;
		b.spin[2] = spin.z;
		b.half[0] = half.x;
		b.half[1] = half.y;
		b.half[2] = half.z;
		b.radius = (half.x + half.y + half.z) * (1.f / 3.f);
		b.reach = half.GetLength();
		if (map.ClipWorld(b.x, b.y, b.z + b.radius) && !map.ClipWorld(b.x, b.y, b.z))
			b.z = floorf(b.z + b.radius) - b.radius - .001f; // on the ground, not in it
		b.color = color;
		Light(b);
		return b;
	}

	void Bricks::Light(Brick &b) const {
		const Vector3 light = surface.LightAt(MakeVector3(b.x, b.y, b.z));
		b.r = std::min(static_cast<float>(b.color & 0xff) * light.x, 255.f);
		b.g = std::min(static_cast<float>((b.color >> 8) & 0xff) * light.y, 255.f);
		b.b = std::min(static_cast<float>((b.color >> 16) & 0xff) * light.z, 255.f);
	}

	Bricks::Event Bricks::Move(Brick &b, const BrickStep &step, const spades::AABB3 *gone) {
		if (b.gravity == 0.f) {
			// it lies there, or nearly
			b.timeLeft -= step.dt;
			if (gone && gone->Contains(MakeVector3(b.x, b.y, b.z)))
				b.gravity = 1.f;
			else if (b.spin[0] != 0.f || b.spin[1] != 0.f || b.spin[2] != 0.f)
				Settle(b, step.dt);
			return Event::None;
		}
		if (!MoveBrick(b, step) && Hit(b, step.dt) && b.noise != 0.f) {
			b.timeLeft = std::max(b.timeLeft, .1f); // the caller still has to see it
			return Event::Noise;
		}
		if (b.z < 63.f)
			return Event::None;
		b.timeLeft = 0.f;
		return Event::Splash;
	}

	bool Bricks::Hit(Brick &b, float dt) {
		constexpr float Bounce = .32f, Slide = .72f, Skin = .001f, Slow = 1.4f, MostSpin = 14.f;
		float place[3] = {b.x, b.y, b.z};
		float speed[3] = {b.velocityX, b.velocityY, b.velocityZ};
		const float r = b.radius;
		const bool inside = map.ClipWorld(b.x, b.y, b.z);
		bool hit = false, down = false;
		// one direction at a time, so it slides along walls and the ground
		for (int i = 0; i < 3; i++) {
			const float way = speed[i] * dt, side = way < 0.f ? -r : r;
			float probe[3] = {place[0], place[1], place[2]};
			probe[i] += way + side;
			if (!map.ClipWorld(probe[0], probe[1], probe[2])) {
				place[i] += way;
				continue;
			}
			const float edge = floorf(probe[i]);
			const float next = way < 0.f ? edge + 1.f + r + Skin : edge - r - Skin;
			// this also gets it out of a wall, if only its side was in there
			if (!inside)
				place[i] = next;
			hit = true;
			down = down || (i == 2 && way > 0.f);
			speed[i] *= -Bounce;
		}
		if (hit) {
			if (down) {
				speed[0] *= Slide;
				speed[1] *= Slide;
				// now it rolls
				b.spin[0] = b.spin[0] * .4f + speed[1] / r * .6f;
				b.spin[1] = b.spin[1] * .4f - speed[0] / r * .6f;
				b.spin[2] *= .6f;
				// `MoveBrick` can keep the axes 1 long only if they turn less than that
				for (float &v : b.spin)
					v = std::max(-MostSpin, std::min(v, MostSpin));
			} else {
				for (float &s : b.spin)
					s *= -.6f;
			}
			if (down && speed[0] * speed[0] + speed[1] * speed[1] + speed[2] * speed[2] < Slow * Slow) {
				for (float &s : speed)
					s = 0.f;
				b.gravity = 0.f;
				b.spin[2] = 1.f;
			}
		}
		const float keep = 1.f - b.drag * dt;
		b.x = place[0];
		b.y = place[1];
		b.z = place[2];
		b.velocityX = speed[0] * keep;
		b.velocityY = speed[1] * keep;
		b.velocityZ = (speed[2] + (b.gravity != 0.f ? 32.f * b.gravity * dt : 0.f)) * keep;
		b.timeLeft -= dt;
		Light(b);
		return hit;
	}

	void Bricks::Settle(Brick &b, float dt) {
		const Vector3 x = MakeVector3(b.axisX[0], b.axisX[1], b.axisX[2]),
		              y = MakeVector3(b.axisY[0], b.axisY[1], b.axisY[2]),
		              z = Vector3::Cross(x, y);
		// the axis that is the closest to upright
		const float upright[3] = {fabsf(x.z), fabsf(y.z), fabsf(z.z)};
		const int i = upright[0] > upright[1] ? (upright[0] > upright[2] ? 0 : 2)
		                                      : (upright[1] > upright[2] ? 1 : 2);
		const Vector3 axis = i == 0 ? x : i == 1 ? y : z;
		const float way = axis.z < 0.f ? -1.f : 1.f;
		const Vector3 turn = MakeVector3(axis.y * way, -axis.x * way, 0.f);
		const float ground = floorf(b.z + b.radius + .3f);
		const float part = std::min(dt * 12.f, 1.f);
		if (map.ClipWorld(b.x, b.y, ground + .5f))
			b.z += (ground - b.half[i] - b.z) * part;
		const bool done = turn.GetPoweredLength() < .02f * .02f;
		b.spin[0] = done ? 0.f : turn.x * 12.f;
		b.spin[1] = done ? 0.f : turn.y * 12.f;
		b.spin[2] = 0.f;
		if (!done) {
			// only turn it
			const float speed[3] = {b.velocityX, b.velocityY, b.velocityZ};
			b.velocityX = b.velocityY = b.velocityZ = 0.f;
			const float time = b.timeLeft;
			MoveBrick(b, BrickStep(dt));
			b.timeLeft = time;
			b.velocityX = speed[0];
			b.velocityY = speed[1];
			b.velocityZ = speed[2];
		}
	}
} // namespace ps2
