// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "camera.h"

#include <cmath>

using spades::Vector3;

namespace ps2 {
	Camera Camera::Look(Vector3 eye, Vector3 front, float tanY, float aspect) {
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
		c.tanY = tanY;
		c.tanX = tanY * aspect;
		return c;
	}

	Vector3 Camera::ToView(Vector3 p) const {
		return Turn(spades::MakeVector3(p.x - x, p.y - y, p.z - z));
	}

	Vector3 Camera::Turn(Vector3 d) const {
		const float ahead = d.x * cosYaw + d.y * sinYaw;
		return spades::MakeVector3(-d.x * sinYaw + d.y * cosYaw, d.z * cosPitch - ahead * sinPitch,
		                           ahead * cosPitch + d.z * sinPitch);
	}

	void Camera::ViewToScreen(Vector3 v, float &sx, float &sy) const {
		const float inv = 1.f / v.z;
		sx = ViewW * 0.5f + v.x * inv * (ViewW * 0.5f) / tanX;
		sy = ViewH * 0.5f + v.y * inv * (ViewH * 0.5f) / tanY;
	}
} // namespace ps2
