#include <bdk.h>

#include "input.h"

void input_sticks_reset(input_sticks_t *sticks)
{
	sticks->left.calibrated = sticks->right.calibrated = false;
	sticks->left.dir = sticks->right.dir = 0;
}

int stick_vertical(stick_t *stick, u32 x, u32 y, bool connected, bool inverted)
{
	if (!connected)
	{
		stick->calibrated = false;
		stick->dir = 0;
		return 0;
	}

	if (!stick->calibrated)
	{
		if (x > STICK_CAL_MIN && x < STICK_CAL_MAX && y > STICK_CAL_MIN && y < STICK_CAL_MAX)
		{
			stick->cx = x;
			stick->cy = y;
			stick->calibrated = true;
			stick->dir = 0;
		}
		return 0;
	}

	int dy = (int)y - (int)stick->cy;
	if (inverted)
		dy = -dy;

	if (stick->dir == 0)
	{
		if (dy >= STICK_ENGAGE)
			stick->dir = 1;
		else if (dy <= -STICK_ENGAGE)
			stick->dir = -1;
	}
	else if (stick->dir > 0)
	{
		if (dy < STICK_RELEASE)
			stick->dir = dy <= -STICK_ENGAGE ? -1 : 0;
	}
	else if (dy > -STICK_RELEASE)
		stick->dir = dy >= STICK_ENGAGE ? 1 : 0;

	return stick->dir;
}

u32 input_mask(u8 buttons, const jc_gamepad_rpt_t *jc, input_sticks_t *sticks)
{
	u32 mask = 0;

	if (buttons & BTN_VOL_UP)
		mask |= IN_BIT_UP;
	if (buttons & BTN_VOL_DOWN)
		mask |= IN_BIT_DOWN;
	if (buttons & BTN_POWER)
		mask |= IN_BIT_SELECT;

	if (jc)
	{
		if (jc->up || jc->left || jc->zl || jc->x)
			mask |= IN_BIT_UP;
		if (jc->down || jc->right || jc->zr || jc->y)
			mask |= IN_BIT_DOWN;
		if (jc->a || jc->b || jc->plus || jc->minus)
			mask |= IN_BIT_SELECT;

		if (sticks)
		{
			int left = stick_vertical(&sticks->left, jc->lstick_x, jc->lstick_y, jc->conn_l, jc->sio_mode);
			int right = stick_vertical(&sticks->right, jc->rstick_x, jc->rstick_y, jc->conn_r, jc->sio_mode);
			if (left > 0 || right > 0)
				mask |= IN_BIT_UP;
			if (left < 0 || right < 0)
				mask |= IN_BIT_DOWN;
		}
	}

	return mask;
}

void input_prime(input_state_t *state, u32 mask)
{
	state->prev = mask;
	state->repeat_bit = 0;
	state->next_repeat = 0;
}

static input_event_t _arm(input_state_t *state, u32 bit, input_event_t event, u32 now_ms)
{
	state->prev |= bit;
	state->repeat_bit = bit;
	state->next_repeat = now_ms + IN_REPEAT_DELAY_MS;
	return event;
}

input_event_t input_step(input_state_t *state, u32 mask, u32 now_ms)
{
	u32 edges = mask & ~state->prev;
	state->prev &= mask;

	if ((mask & (IN_BIT_UP | IN_BIT_DOWN)) == (IN_BIT_UP | IN_BIT_DOWN))
		state->repeat_bit = 0;

	if (edges & IN_BIT_SELECT)
	{
		state->prev |= IN_BIT_SELECT;
		return IN_SELECT;
	}
	if (edges & IN_BIT_UP)
		return _arm(state, IN_BIT_UP, IN_UP, now_ms);
	if (edges & IN_BIT_DOWN)
		return _arm(state, IN_BIT_DOWN, IN_DOWN, now_ms);

	if (state->repeat_bit && !(mask & state->repeat_bit))
		state->repeat_bit = 0;

	if (state->repeat_bit && (s32)(now_ms - state->next_repeat) >= 0)
	{
		state->next_repeat = now_ms + IN_REPEAT_RATE_MS;
		return state->repeat_bit == IN_BIT_UP ? IN_UP : IN_DOWN;
	}

	return IN_NONE;
}
