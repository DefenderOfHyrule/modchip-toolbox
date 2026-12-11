#ifndef _INPUT_H_
#define _INPUT_H_

#include <bdk.h>

#define IN_BIT_UP     1u
#define IN_BIT_DOWN   2u
#define IN_BIT_SELECT 4u

#define IN_REPEAT_DELAY_MS 450
#define IN_REPEAT_RATE_MS  120

typedef enum
{
	IN_NONE = 0,
	IN_UP = 1,
	IN_DOWN = 2,
	IN_SELECT = 3
} input_event_t;

#define STICK_CAL_MIN 0x400
#define STICK_CAL_MAX 0xC00
#define STICK_ENGAGE  0x380
#define STICK_RELEASE 0x1C0

typedef struct _stick_t
{
	bool calibrated;
	u32 cx;
	u32 cy;
	int dir;
} stick_t;

typedef struct _input_sticks_t
{
	stick_t left;
	stick_t right;
} input_sticks_t;

typedef struct _input_state_t
{
	u32 prev;
	u32 repeat_bit;
	u32 next_repeat;
} input_state_t;

void input_sticks_reset(input_sticks_t *sticks);
int stick_vertical(stick_t *stick, u32 x, u32 y, bool connected, bool inverted);
u32 input_mask(u8 buttons, const jc_gamepad_rpt_t *jc, input_sticks_t *sticks);
void input_prime(input_state_t *state, u32 mask);
input_event_t input_step(input_state_t *state, u32 mask, u32 now_ms);

#endif
