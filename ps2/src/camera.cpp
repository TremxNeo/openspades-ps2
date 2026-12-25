// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "camera.h"

#include <cmath>

using spades::Vector3;

namespace ps2 {
	Camera Camera::Look(Vector3 eye, Vector3 front, float zoom) {
		Camera c;
		c.x = eye.x;
		c.y = eye.y;
		c.z = eye.z;
		const float flat = sqrtf(front.x * front.x + front.y * front.y);
		const float length = sqrtf(flat * flat + front.z * front.z);
		if (flat > 0.0001f) {
			c.cosYaw = front.x / flat;
			c.sinYaw = front.y / flat;
		}
		c.yaw = atan2f(c.sinYaw, c.cosYaw);
		if (length > 0.0001f) {
			c.cosPitch = flat / length;
			c.sinPitch = front.z / length;
		}
		c.tanY = 0.67451f / zoom; // tan(68 / 2 degrees)
		c.tanX = c.tanY * (4.f / 3.f);
		return c;
	}

	Vector3 Camera::ToView(Vector3 p) const {
		const float dx = p.x - x, dy = p.y - y, dz = p.z - z;
		const float ahead = dx * cosYaw + dy * sinYaw;
		return spades::MakeVector3(-dx * sinYaw + dy * cosYaw, dz * cosPitch - ahead * sinPitch,
		                           ahead * cosPitch + dz * sinPitch);
	}

	void Camera::ViewToScreen(Vector3 v, float &sx, float &sy) const {
		const float inv = 1.f / v.z;
		sx = ViewW * 0.5f + v.x * inv * (ViewW * 0.5f) / tanX;
		sy = ViewH * 0.5f + v.y * inv * (ViewH * 0.5f) / tanY;
	}
} // namespace ps2
