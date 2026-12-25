// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#pragma once

namespace ps2 {
	/**
	 * Decides how smooth edges can be, so that the game keeps up with the TV's 60
	 * pictures a second where it can. A view through the sights has less in it, and needs
	 * smooth edges more, so it has a control of its own.
	 */
	class SmoothingControl {
	public:
		/** `first` samples per pixel to begin with, and up to `largest`. */
		SmoothingControl(int first, int largest) : samples(first), largest(largest) {}

		int GetSamples() const { return samples; }
		/** Averages in seconds. */
		float GetGameTime() const { return game; }
		float GetDrawTime() const { return draw; }
		/**
		 * An emulator can draw anything in no time by the console's clock, however long it
		 * really takes. `SetEmulated` says that this is one.
		 */
		void SetEmulated(bool on) { emulated = on; }
		/** Has to come when another one was in use before. */
		void Resume() { sinceChange = 0.f; }
		/**
		 * Times of the last frame, without waiting for the TV, and what `Pace` says.
		 * `numFaces` is for one sample.
		 */
		void Update(float gameTime, float drawTime, float elapsed, int numFaces, float pace);

	private:
		int samples, largest;
		bool emulated = false;
		float game = 0.f, draw = 0.012f, sinceChange = 0.f;
		/** Until the next try with more. It grows if it does not work out. */
		float wait = 1.f;

		/** How long it would take to draw with `n` samples. */
		float GetTimeWith(int n) const;
		void Change(int n);
	};
} // namespace ps2
