/*
 * Wolfenstein: Enemy Territory GPL Source Code
 * Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company.
 *
 * ET: Legacy
 * Copyright (C) 2012-2024 ET:Legacy team <mail@etlegacy.com>
 *
 * This file is part of ET: Legacy - http://www.etlegacy.com
 *
 * ET: Legacy is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * ET: Legacy is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with ET: Legacy. If not, see <http://www.gnu.org/licenses/>.
 *
 * In addition, Wolfenstein: Enemy Territory GPL Source Code is also
 * subject to certain additional terms. You should have received a copy
 * of these additional terms immediately following the terms and conditions
 * of the GNU General Public License which accompanied the source code.
 * If not, please request a copy in writing from id Software at the address below.
 *
 * id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.
 */
/**
 * @file cl_input.c
 * @brief Builds an intended movement command to send to the server
 */

#include "client.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

double  frame_msec;
int64_t frame_usec;
int64_t old_com_frameTimeUS;

/*
===============================================================================

KEY BUTTONS

Continuous button event tracking is complicated by the fact that two different
input sources (say, mouse button 1 and the control key) can both press the
same button, but the button should only be released when both of the
pressing key have been released.

When a key event issues a button command (+forward, +attack, etc), it appends
its key number as argv(1) so it can be matched up with the release.

argv(2) will be set to the time the event happened, which allows exact
control even at low framerates when the down and up events may both get qued
at the same time.

===============================================================================
*/

static kbutton_t kb[NUM_BUTTONS];
#ifdef __EMSCRIPTEN__
static int etjsMoveForward;
static int etjsMoveRight;
static int etjsMoveUp;
#endif

// doubleTap button mapping
static kbuttons_t dtmapping[] =
{
	KB_NONE,            // DT_NONE
	KB_MOVELEFT,        // DT_MOVELEFT
	KB_MOVERIGHT,       // DT_MOVERIGHT
	KB_FORWARD,         // DT_FORWARD
	KB_BACK,            // DT_BACK
	KB_WBUTTONS4,       // DT_LEANLEFT
	KB_WBUTTONS5,       // DT_LEANRIGHT
	KB_UP               // DT_UP
};

/**
 * @brief IN_MLookDown
 */
void IN_MLookDown(void)
{
	kb[KB_MLOOK].active = qtrue;
}

/**
 * @brief IN_MLookUp
 */
void IN_MLookUp(void)
{
	kb[KB_MLOOK].active = qfalse;
}

/**
 * @brief IN_KeyDown
 * @param[in,out] b
 */
void IN_KeyDown(kbutton_t *b)
{
	int  k;
	char *c;

	c = Cmd_Argv(1);
	if (c[0])
	{
		k = Q_atoi(c);
	}
	else
	{
		k = -1;     // typed manually at the console for continuous down
	}

	if (k == b->down[0] || k == b->down[1])
	{
		return;     // repeating key
	}

	if (!b->down[0])
	{
		b->down[0] = k;
	}
	else if (!b->down[1])
	{
		b->down[1] = k;
	}
	else
	{
		Com_Printf("Three keys down for a button!\n");
		return;
	}

	if (b->active)
	{
		return;     // still down
	}

	// save timestamp for partial frame summing
	c           = Cmd_Argv(2);
	b->downtime = strtoll(c, NULL, 10);

	b->active     = qtrue;
	b->wasPressed = qtrue;
}

/**
 * @brief IN_KeyUp
 * @param[in,out] b
 */
void IN_KeyUp(kbutton_t *b)
{
	int     k;
	char    *c;
	int64_t uptime;

	c = Cmd_Argv(1);
	if (c[0])
	{
		k = Q_atoi(c);
	}
	else
	{
		// typed manually at the console, assume for unsticking, so clear all
		b->down[0] = b->down[1] = 0;
		b->active  = qfalse;
		return;
	}

	if (b->down[0] == k)
	{
		b->down[0] = 0;
	}
	else if (b->down[1] == k)
	{
		b->down[1] = 0;
	}
	else
	{
		return;     // key up without coresponding down (menu pass through)
	}
	if (b->down[0] || b->down[1])
	{
		return;     // some other key is still holding it down
	}

	b->active = qfalse;

	// save timestamp for partial frame summing
	c      = Cmd_Argv(2);
	uptime = strtoll(c, NULL, 10);
	if (uptime)
	{
		b->usec += uptime - b->downtime;
	}
	else
	{
		b->usec += frame_usec / 2;
	}

	b->active = qfalse;
}

/**
 * @brief CL_KeyState
 * @param key
 * @return The fraction of the frame that the key was down
 */
float CL_KeyState(kbutton_t *key)
{
	float   val;
	int64_t usec = key->usec;

	key->usec = 0;

	if (key->active)
	{
		// still down
		if (!key->downtime)
		{
			usec = com_frameTimeUS;
		}
		else
		{
			usec += com_frameTimeUS - key->downtime;
		}
		key->downtime = com_frameTimeUS;
	}

#if 0
	if (usec)
	{
		Com_Printf("%i ", usec);
	}
#endif

	val = (float)usec / frame_usec;
	if (val < 0)
	{
		val = 0;
	}
	if (val > 1)
	{
		val = 1;
	}

	return val;
}

/**
 * @brief IN_UpDown
 */
void IN_UpDown(void)
{
	IN_KeyDown(&kb[KB_UP]);
}

/**
 * @brief IN_UpUp
 */
void IN_UpUp(void)
{
	IN_KeyUp(&kb[KB_UP]);
}

/**
 * @brief IN_DownDown
 */
void IN_DownDown(void)
{
	IN_KeyDown(&kb[KB_DOWN]);
}

/**
 * @brief IN_DownUp
 */
void IN_DownUp(void)
{
	IN_KeyUp(&kb[KB_DOWN]);
}

/**
 * @brief IN_LeftDown
 */
void IN_LeftDown(void)
{
	IN_KeyDown(&kb[KB_LEFT]);
}

/**
 * @brief IN_LeftUp
 */
void IN_LeftUp(void)
{
	IN_KeyUp(&kb[KB_LEFT]);
}

/**
 * @brief IN_RightDown
 */
void IN_RightDown(void)
{
	IN_KeyDown(&kb[KB_RIGHT]);
}

/**
 * @brief IN_RightUp
 */
void IN_RightUp(void)
{
	IN_KeyUp(&kb[KB_RIGHT]);
}

/**
 * @brief IN_ForwardDown
 */
void IN_ForwardDown(void)
{
	IN_KeyDown(&kb[KB_FORWARD]);
}

/**
 * @brief IN_ForwardUp
 */
void IN_ForwardUp(void)
{
	IN_KeyUp(&kb[KB_FORWARD]);
}

/**
 * @brief IN_BackDown
 */
void IN_BackDown(void)
{
	IN_KeyDown(&kb[KB_BACK]);
}

/**
 * @brief IN_BackUp
 */
void IN_BackUp(void)
{
	IN_KeyUp(&kb[KB_BACK]);
}

/**
 * @brief IN_LookupDown
 */
void IN_LookupDown(void)
{
	IN_KeyDown(&kb[KB_LOOKUP]);
}

/**
 * @brief IN_LookupUp
 */
void IN_LookupUp(void)
{
	IN_KeyUp(&kb[KB_LOOKUP]);
}

/**
 * @brief IN_LookdownDown
 */
void IN_LookdownDown(void)
{
	IN_KeyDown(&kb[KB_LOOKDOWN]);
}

/**
 * @brief IN_LookdownUp
 */
void IN_LookdownUp(void)
{
	IN_KeyUp(&kb[KB_LOOKDOWN]);
}

/**
 * @brief IN_MoveleftDown
 */
void IN_MoveleftDown(void)
{
	IN_KeyDown(&kb[KB_MOVELEFT]);
}

/**
 * @brief IN_MoveleftUp
 */
void IN_MoveleftUp(void)
{
	IN_KeyUp(&kb[KB_MOVELEFT]);
}

/**
 * @brief IN_MoverightDown
 */
void IN_MoverightDown(void)
{
	IN_KeyDown(&kb[KB_MOVERIGHT]);
}

/**
 * @brief IN_MoverightUp
 */
void IN_MoverightUp(void)
{
	IN_KeyUp(&kb[KB_MOVERIGHT]);
}

/**
 * @brief IN_SpeedDown
 */
void IN_SpeedDown(void)
{
	IN_KeyDown(&kb[KB_SPEED]);
}

/**
 * @brief IN_SpeedUp
 */
void IN_SpeedUp(void)
{
	IN_KeyUp(&kb[KB_SPEED]);
}

/**
 * @brief IN_StrafeDown
 */
void IN_StrafeDown(void)
{
	IN_KeyDown(&kb[KB_STRAFE]);
}

/**
 * @brief IN_StrafeUp
 */
void IN_StrafeUp(void)
{
	IN_KeyUp(&kb[KB_STRAFE]);
}

/**
 * @brief IN_Button0Down
 */
void IN_Button0Down(void)
{
	IN_KeyDown(&kb[KB_BUTTONS0]);
}

/**
 * @brief IN_Button0Up
 */
void IN_Button0Up(void)
{
	IN_KeyUp(&kb[KB_BUTTONS0]);
}

/**
 * @brief IN_Button1Down
 */
void IN_Button1Down(void)
{
	IN_KeyDown(&kb[KB_BUTTONS1]);
}

/**
 * @brief IN_Button1Up
 */
void IN_Button1Up(void)
{
	IN_KeyUp(&kb[KB_BUTTONS1]);
}

/**
 * @brief IN_UseItemDown
 */
void IN_UseItemDown(void)
{
	IN_KeyDown(&kb[KB_BUTTONS2]);
}

/**
 * @brief IN_UseItemUp
 */
void IN_UseItemUp(void)
{
	IN_KeyUp(&kb[KB_BUTTONS2]);
}

/**
 * @brief IN_Button3Down
 */
void IN_Button3Down(void)
{
	IN_KeyDown(&kb[KB_BUTTONS3]);
}

/**
 * @brief IN_Button3Up
 */
void IN_Button3Up(void)
{
	IN_KeyUp(&kb[KB_BUTTONS3]);
}

/*
 * @brief IN_Button4Down
 *
 * @note Unused
void IN_Button4Down(void)
{
    IN_KeyDown(&kb[KB_BUTTONS4]);
}
*/

/*
 * @brief IN_Button4Up
 *
 * @note Unused
void IN_Button4Up(void)
{
    IN_KeyUp(&kb[KB_BUTTONS4]);
}
*/

/**
 * @brief IN_ActivateDown
 */
void IN_ActivateDown(void)
{
	IN_KeyDown(&kb[KB_BUTTONS6]);
}

/**
 * @brief IN_ActivateUp
 */
void IN_ActivateUp(void)
{
	IN_KeyUp(&kb[KB_BUTTONS6]);
}

/**
 * @brief IN_SprintDown
 */
void IN_SprintDown(void)
{
	IN_KeyDown(&kb[KB_BUTTONS5]);
}

/**
 * @brief IN_SprintUp
 */
void IN_SprintUp(void)
{
	IN_KeyUp(&kb[KB_BUTTONS5]);
}

/**
 * @brief wbuttons (wolf buttons)
 */
void IN_Wbutton0Down(void)
{
	IN_KeyDown(&kb[KB_WBUTTONS0]);         // secondary fire button
}

/**
 * @brief IN_Wbutton0Up
 */
void IN_Wbutton0Up(void)
{
	IN_KeyUp(&kb[KB_WBUTTONS0]);
}

/**
 * @brief IN_ZoomDown
 */
void IN_ZoomDown(void)
{
	IN_KeyDown(&kb[KB_WBUTTONS1]);         // zoom key
}

/**
 * @brief IN_ZoomUp
 */
void IN_ZoomUp(void)
{
	IN_KeyUp(&kb[KB_WBUTTONS1]);
}

/**
 * @brief IN_ReloadDown
 */
void IN_ReloadDown(void)
{
	IN_KeyDown(&kb[KB_WBUTTONS3]);         // manual weapon re-load
}

/**
 * @brief IN_ReloadUp
 */
void IN_ReloadUp(void)
{
	IN_KeyUp(&kb[KB_WBUTTONS3]);
}

/**
 * @brief IN_LeanLeftDown
 */
void IN_LeanLeftDown(void)
{
	IN_KeyDown(&kb[KB_WBUTTONS4]);         // lean left
}

/**
 * @brief IN_LeanLeftUp
 */
void IN_LeanLeftUp(void)
{
	IN_KeyUp(&kb[KB_WBUTTONS4]);
}

/**
 * @brief IN_LeanRightDown
 */
void IN_LeanRightDown(void)
{
	IN_KeyDown(&kb[KB_WBUTTONS5]);         // lean right
}

/**
 * @brief IN_LeanRightUp
 */
void IN_LeanRightUp(void)
{
	IN_KeyUp(&kb[KB_WBUTTONS5]);
}

/**
 * @brief IN_ProneDown
 * Kick
 * now wbutton prone
 */
void IN_ProneDown(void)
{
	IN_KeyDown(&kb[KB_WBUTTONS7]);
}

/**
 * @brief IN_ProneUp
 */
void IN_ProneUp(void)
{
	IN_KeyUp(&kb[KB_WBUTTONS7]);
}

/*
 * @brief IN_ButtonDown
 *
 * @note Unused
void IN_ButtonDown(void)
{
    IN_KeyDown(&kb[KB_BUTTONS1]);
}
*/

/*
 * @brief IN_ButtonUp
 *
 * @note Unused
void IN_ButtonUp(void)
{
    IN_KeyUp(&kb[KB_BUTTONS1]);
}
*/

/**
 * @brief IN_Help
 */
void IN_Help(void)
{
	if (cls.state == CA_ACTIVE && !clc.demo.playing)
	{
		VM_Call(uivm, UI_SET_ACTIVE_MENU, UIMENU_HELP);          // startup help system
	}
}

//==========================================================================
cvar_t *cl_yawspeed;
cvar_t *cl_pitchspeed;
cvar_t *cl_run;
cvar_t *cl_anglespeedkey;
cvar_t *cl_recoilPitch;
cvar_t *cl_bypassMouseInput;
cvar_t *cl_doubletapdelay;

/**
 * @brief Moves the local angle positions
 */
void CL_AdjustAngles(void)
{
	float speed;

	if (kb[KB_SPEED].active)
	{
		speed = 0.001f * cls.frametime * cl_anglespeedkey->value;
	}
	else
	{
		speed = 0.001f * cls.frametime;
	}

	if (!kb[KB_STRAFE].active)
	{
		cl.viewangles[YAW] -= speed * cl_yawspeed->value * CL_KeyState(&kb[KB_RIGHT]);
		cl.viewangles[YAW] += speed * cl_yawspeed->value * CL_KeyState(&kb[KB_LEFT]);
	}

	cl.viewangles[PITCH] -= speed * cl_pitchspeed->value * CL_KeyState(&kb[KB_LOOKUP]);
	cl.viewangles[PITCH] += speed * cl_pitchspeed->value * CL_KeyState(&kb[KB_LOOKDOWN]);
}

/**
 * @brief Sets the usercmd_t based on key states
 * @param cmd
 */
void CL_KeyMove(usercmd_t *cmd)
{
	int movespeed;
	int forward = 0, side = 0, up = 0;

	// adjust for speed key / running
	// the walking flag is to keep animations consistant
	// even during acceleration and develeration

	if (kb[KB_SPEED].active ^ cl_run->integer)
	{
		movespeed     = 127;
		cmd->buttons &= ~BUTTON_WALKING;
	}
	else
	{
		cmd->buttons |= BUTTON_WALKING;
		movespeed     = 64;
	}

	if (kb[KB_STRAFE].active)
	{
		side += movespeed * CL_KeyState(&kb[KB_RIGHT]);
		side -= movespeed * CL_KeyState(&kb[KB_LEFT]);
	}

	side += movespeed * CL_KeyState(&kb[KB_MOVERIGHT]);
	side -= movespeed * CL_KeyState(&kb[KB_MOVELEFT]);

	if (cmd->buttons & BUTTON_ACTIVATE)
	{
		if (side > 0)
		{
			cmd->wbuttons |= WBUTTON_LEANRIGHT;
		}
		else if (side < 0)
		{
			cmd->wbuttons |= WBUTTON_LEANLEFT;
		}

		side = 0;   // disallow the strafe when holding 'activate'
	}

	up += movespeed * CL_KeyState(&kb[KB_UP]);
	up -= movespeed * CL_KeyState(&kb[KB_DOWN]);

	forward += movespeed * CL_KeyState(&kb[KB_FORWARD]);
	forward -= movespeed * CL_KeyState(&kb[KB_BACK]);

#ifdef __EMSCRIPTEN__
	/* Browser holds are applied here so they cannot be lost to key-timing. */
	if (etjsMoveForward > 0)
	{
		forward += movespeed;
	}
	else if (etjsMoveForward < 0)
	{
		forward -= movespeed;
	}
	if (etjsMoveRight > 0)
	{
		side += movespeed;
	}
	else if (etjsMoveRight < 0)
	{
		side -= movespeed;
	}
	if (etjsMoveUp > 0)
	{
		up += movespeed;
	}
	else if (etjsMoveUp < 0)
	{
		up -= movespeed;
	}
#endif

	cmd->forwardmove = ClampChar(forward);
	cmd->rightmove   = ClampChar(side);
	cmd->upmove      = ClampChar(up);
#ifdef __EMSCRIPTEN__
	Cvar_Set("etjs_fwd", va("%d", (int)cmd->forwardmove));
	Cvar_Set("etjs_right", va("%d", (int)cmd->rightmove));
	Cvar_Set("etjs_up", va("%d", (int)cmd->upmove));
#endif

	// double tap
	cmd->doubleTap = DT_NONE; // reset
	if (com_frameTime - cl.doubleTap.lastdoubleTap > cl_doubletapdelay->integer + 150 + cls.frametime)       // double tap only once every 500 msecs (add
	{   // frametime for low(-ish) fps situations)
		int      i;
		qboolean key_down;

		for (i = 1; i < DT_NUM; i++)
		{
			key_down = kb[dtmapping[i]].active || kb[dtmapping[i]].wasPressed;

			if (key_down && !cl.doubleTap.pressedTime[i])
			{
				cl.doubleTap.pressedTime[i] = com_frameTime;
			}
			else if (!key_down && !cl.doubleTap.releasedTime[i]
			         && (com_frameTime - cl.doubleTap.pressedTime[i]) < (cl_doubletapdelay->integer + cls.frametime))
			{
				cl.doubleTap.releasedTime[i] = com_frameTime;
			}
			else if (key_down && (com_frameTime - cl.doubleTap.pressedTime[i]) < (cl_doubletapdelay->integer + cls.frametime)
			         && (com_frameTime - cl.doubleTap.releasedTime[i]) < (cl_doubletapdelay->integer + cls.frametime))
			{
				cl.doubleTap.pressedTime[i] = cl.doubleTap.releasedTime[i] = 0;
				cmd->doubleTap              = i;
				cl.doubleTap.lastdoubleTap  = com_frameTime;
			}
			else if (!key_down && (cl.doubleTap.pressedTime[i] || cl.doubleTap.releasedTime[i]))
			{
				if (com_frameTime - cl.doubleTap.pressedTime[i] >= (cl_doubletapdelay->integer + cls.frametime))
				{
					cl.doubleTap.pressedTime[i] = cl.doubleTap.releasedTime[i] = 0;
				}
			}
		}
	}
}

/**
 * @brief Scale the mouse event to match that of the windowing system
 * @param[in] dx horizontal mouse movement in pixels
 * @param[in] dy vertical mouse movement in pixels
 * @param[out] mdx aspect ratio scaled horizontal mouse movement in game internal pixels
 * @param[out] mdy aspect ratio scaled vertical mouse movement in game internal pixels
 */
static ID_INLINE void CL_MouseEventScale(int dx, int dy, float *mdx, float *mdy)
{
	static float mouseBuffer[2] = { 0, 0 };
	float        ratio          = 1.f;

	if (cls.glconfig.windowAspect > RATIO43)
	{
		ratio = cls.glconfig.windowAspect * RPRATIO43;
	}

	mouseBuffer[0] += (float) dx * (SCREEN_WIDTH_F / (float) cls.glconfig.windowWidth) * ratio;
	mouseBuffer[1] += (float) dy * (SCREEN_HEIGHT_F / (float) cls.glconfig.windowHeight) * ratio;
	mouseBuffer[0]  = modff(mouseBuffer[0], mdx);
	mouseBuffer[1]  = modff(mouseBuffer[1], mdy);
}

/**
 * @brief CL_MouseEvent
 * @param[in] dx
 * @param[in] dy
 * @param time - unused
 */
void CL_MouseEvent(int dx, int dy, int time)
{
	float mdx, mdy;

	if (cls.keyCatchers & KEYCATCH_UI)
	{
		// if we just want to pass it along to game
		if (cl_bypassMouseInput->integer == 1)
		{
			cl.mouseDx[cl.mouseIndex] += dx;
			cl.mouseDy[cl.mouseIndex] += dy;
		}
		else
		{
			CL_MouseEventScale(dx, dy, &mdx, &mdy);
			VM_Call(uivm, UI_MOUSE_EVENT, (int)mdx, (int)mdy);
		}
	}
	else if (cls.keyCatchers & KEYCATCH_CGAME)
	{
		if (cl_bypassMouseInput->integer == 1)
		{
			cl.mouseDx[cl.mouseIndex] += dx;
			cl.mouseDy[cl.mouseIndex] += dy;
		}
		else
		{
			CL_MouseEventScale(dx, dy, &mdx, &mdy);
			VM_Call(cgvm, CG_MOUSE_EVENT, (int)mdx, (int)mdy);
		}
	}
	else
	{
		cl.mouseDx[cl.mouseIndex] += dx;
		cl.mouseDy[cl.mouseIndex] += dy;
	}
}

/**
 * @brief Joystick values stay set until changed
 * @param[in] axis
 * @param[in] value
 * @param time - unused
 */
void CL_JoystickEvent(int axis, int value, int time)
{
	if (axis < 0 || axis >= MAX_JOYSTICK_AXIS)
	{
		Com_Error(ERR_DROP, "CL_JoystickEvent: bad axis %i", axis);
	}
	cl.joystickAxis[axis] = value;
}

/**
 * @brief CL_JoystickMove
 * @param[in,out] cmd
 */
void CL_JoystickMove(usercmd_t *cmd)
{
	float anglespeed;

	float yaw     = j_yaw->value * cl.joystickAxis[j_yaw_axis->integer];
	float right   = j_side->value * cl.joystickAxis[j_side_axis->integer];
	float forward = j_forward->value * cl.joystickAxis[j_forward_axis->integer];
	float pitch   = j_pitch->value * cl.joystickAxis[j_pitch_axis->integer];
	float up      = j_up->value * cl.joystickAxis[j_up_axis->integer];

	if (!(kb[KB_SPEED].active ^ cl_run->integer))
	{
		cmd->buttons |= BUTTON_WALKING;
	}

	if (kb[KB_SPEED].active)
	{
		anglespeed = 0.001 * cls.frametime * cl_anglespeedkey->value;
	}
	else
	{
		anglespeed = 0.001 * cls.frametime;
	}

	if (!kb[KB_STRAFE].active)
	{
		cl.viewangles[YAW] += anglespeed * yaw;
		cmd->rightmove      = ClampChar(cmd->rightmove + (int)right);
	}
	else
	{
		cl.viewangles[YAW] += anglespeed * right;
		cmd->rightmove      = ClampChar(cmd->rightmove + (int)yaw);
	}

	if (kb[KB_MLOOK].active)
	{
		cl.viewangles[PITCH] += anglespeed * forward;
		cmd->forwardmove      = ClampChar(cmd->forwardmove + (int)pitch);
	}
	else
	{
		cl.viewangles[PITCH] += anglespeed * pitch;
		cmd->forwardmove      = ClampChar(cmd->forwardmove + (int)forward);
	}

	cmd->upmove = ClampChar(cmd->upmove + (int)up);
}

/**
 * @brief CL_MouseMove
 * @param[in,out] cmd
 */
void CL_MouseMove(usercmd_t *cmd)
{
	float mx, my;
	float accelSensitivity;
	float rate;
	float deltaStrafeSensitivity;

	// allow mouse smoothing
	if (m_filter->integer)
	{
		mx = (cl.mouseDx[0] + cl.mouseDx[1]) * 0.5f;
		my = (cl.mouseDy[0] + cl.mouseDy[1]) * 0.5f;
	}
	else
	{
		mx = cl.mouseDx[cl.mouseIndex];
		my = cl.mouseDy[cl.mouseIndex];
	}
	cl.mouseIndex            ^= 1;
	cl.mouseDx[cl.mouseIndex] = 0;
	cl.mouseDy[cl.mouseIndex] = 0;

	rate             = (float)(sqrt((double)(mx * mx + my * my)) / frame_msec);
	accelSensitivity = cl_sensitivity->value + rate * cl_mouseAccel->value;

	// scale by FOV
	accelSensitivity *= cl.cgameSensitivity;

	if (rate != 0.f && cl_showMouseRate->integer)
	{
		Com_Printf("%f : %f\n", (double)rate, (double)accelSensitivity);
	}

	mx *= accelSensitivity;
	my *= accelSensitivity;

	if (mx == 0.f && my == 0.f)
	{
		return;
	}

	// normalize '+strafe' sensitivity to 125FPS
	deltaStrafeSensitivity = 0.008f * (1000.0f / (float)frame_msec);

	// add mouse X/Y movement to cmd
	if (kb[KB_STRAFE].active)
	{
		cmd->rightmove = ClampChar(cmd->rightmove + m_side->value * deltaStrafeSensitivity * mx);
	}
	else
	{
		cl.viewangles[YAW] -= m_yaw->value * mx;
	}

	if ((kb[KB_MLOOK].active || cl_freelook->integer) && !kb[KB_STRAFE].active)
	{
		cl.viewangles[PITCH] += m_pitch->value * my;
	}
	else
	{
		cmd->forwardmove = ClampChar(cmd->forwardmove - m_forward->value * deltaStrafeSensitivity * my);
	}
}

/**
 * @brief CL_CmdButtons
 * @param[in,out] cmd
 */
void CL_CmdButtons(usercmd_t *cmd)
{
	int i;

	// figure button bits
	// send a button bit even if the key was pressed and released in
	// less than a frame
	for (i = 0 ; i < 7 ; i++)
	{
		if (kb[KB_BUTTONS0 + i].active || kb[KB_BUTTONS0 + i].wasPressed)
		{
			cmd->buttons |= 1 << i;
		}
		kb[KB_BUTTONS0 + i].wasPressed = qfalse;
	}

	for (i = 0 ; i < 8 ; i++)         // this was i < 7, but there are 8 wbuttons
	{
		if (kb[KB_WBUTTONS0 + i].active || kb[KB_WBUTTONS0 + i].wasPressed)
		{
			cmd->wbuttons |= 1 << i;
		}
		kb[KB_WBUTTONS0 + i].wasPressed = qfalse;
	}

#ifdef __EMSCRIPTEN__
	/* In browser builds, do not set BUTTON_TALK from leftover catchers.
	 * Leftover CGAME state after limbo made pmove zero movement. Drop only
	 * that leftover — do not clear
	 * KEYCATCH_UI or Escape / the in-game menu can never stay up. */
	if (cls.state == CA_ACTIVE && !(cls.keyCatchers & KEYCATCH_CONSOLE))
	{
		if (!Cvar_VariableIntegerValue("etjs_limbo")
		    && !Cvar_VariableIntegerValue("etjs_intermission"))
		{
			cls.keyCatchers &= ~KEYCATCH_CGAME;
		}
	}
	else
#endif
	if (cls.keyCatchers && !cl_bypassMouseInput->integer)
	{
		cmd->buttons |= BUTTON_TALK;
	}

	// allow the game to know if any key at all is
	// currently pressed, even if it isn't bound to anything
	if (anykeydown && (!cls.keyCatchers || cl_bypassMouseInput->integer))
	{
		cmd->buttons |= BUTTON_ANY;
	}

	// clear 'waspressed' from double tap buttons
	for (i = 1; i < DT_NUM; i++)
	{
		kb[dtmapping[i]].wasPressed = qfalse;
	}
#ifdef __EMSCRIPTEN__
	Cvar_Set("etjs_atk", (cmd->buttons & BUTTON_ATTACK) ? "1" : "0");
#endif
}

/**
 * @brief CL_FinishMove
 * @param[out] cmd
 */
void CL_FinishMove(usercmd_t *cmd)
{
	int i;

	// copy the state that the cgame is currently sending
	cmd->weapon = cl.cgameUserCmdValue;

	cmd->flags = cl.cgameFlags;

	cmd->identClient = cl.cgameMpIdentClient;

	// send the current server time so the amount of movement
	// can be determined without allowing cheating
	cmd->serverTime = cl.serverTime;

#ifdef __EMSCRIPTEN__
	if (Cvar_VariableIntegerValue("etjs_resetlook"))
	{
		cl.viewangles[PITCH] = 0.f;
		Cvar_Set("etjs_resetlook", "0");
	}
#endif
	for (i = 0 ; i < 3 ; i++)
	{
		cmd->angles[i] = ANGLE2SHORT(cl.viewangles[i]);
	}
}

#define MASK_CGAMEFLAGS_SERVERTIMEDELTA 0x6 // 0b00000110

/**
 * @brief CL_CreateCmd
 * @return
 */
usercmd_t CL_CreateCmd(void)
{
	usercmd_t cmd;
	vec3_t    oldAngles;
	float     recoilAdd;

	VectorCopy(cl.viewangles, oldAngles);

	// keyboard angle adjustment
	CL_AdjustAngles();

	Com_Memset(&cmd, 0, sizeof(cmd));

	CL_CmdButtons(&cmd);

	// get basic movement from keyboard
	CL_KeyMove(&cmd);

	// get basic movement from mouse
	CL_MouseMove(&cmd);

	// get basic movement from joystick
	CL_JoystickMove(&cmd);

	// check to make sure the angles haven't wrapped
	if (cl.viewangles[PITCH] - oldAngles[PITCH] > 90)
	{
		cl.viewangles[PITCH] = oldAngles[PITCH] + 90;
	}
	else if (oldAngles[PITCH] - cl.viewangles[PITCH] > 90)
	{
		cl.viewangles[PITCH] = oldAngles[PITCH] - 90;
	}

	// set the kickAngles so aiming is effected
	recoilAdd = cl_recoilPitch->value;
	if (Q_fabs(cl.viewangles[PITCH] + recoilAdd) < 40)
	{
		cl.viewangles[PITCH] += recoilAdd;
	}
	// the recoilPitch has been used, so clear it out
	cl_recoilPitch->value = 0;

	// store out the final values
	CL_FinishMove(&cmd);

	// the flags for serverTimeDelta have been used, so clear them
	cl.cgameFlags &= ~MASK_CGAMEFLAGS_SERVERTIMEDELTA_FORWARD;
	cl.cgameFlags &= ~MASK_CGAMEFLAGS_SERVERTIMEDELTA_BACKWARD;

	// draw debug graphs of turning for mouse testing
	if (cl_debugMove->integer)
	{
		if (cl_debugMove->integer == 1)
		{
			SCR_DebugGraph(fabsf(cl.viewangles[YAW] - oldAngles[YAW]));
		}
		if (cl_debugMove->integer == 2)
		{
			SCR_DebugGraph(fabsf(cl.viewangles[PITCH] - oldAngles[PITCH]));
		}
	}

	return cmd;
}

/**
 * @brief Create a new usercmd_t structure for this frame
 */
void CL_CreateNewCommands(void)
{
	int cmdNum;

#ifdef __EMSCRIPTEN__
	if (cl.cmdMask <= 0 || cl.cmdBackup <= 0 || cl.cmdBackup > CMD_BACKUP_ETL)
	{
		cl.cmdBackup = CMD_BACKUP_ETL;
		cl.cmdMask   = CMD_MASK_ETL;
	}
#endif

	// no need to create usercmds until we have a gamestate
	if (cls.state < CA_PRIMED)
	{
		return;
	}

	frame_usec = com_frameTimeUS - old_com_frameTimeUS;
	frame_msec = frame_usec / 1000.0;

	// force at least 1 usec frametime to avoid divide by 0 in CL_KeyState and CL_MouseMove
	if (frame_usec < 1)
	{
		frame_usec = 1;
		frame_msec = 0.001;
	}

	// if running less than 5fps, truncate the extra time to prevent
	// unexpected moves after a hitch
	if (frame_usec > 200000)
	{
		frame_usec = 200000;
		frame_msec = 200.0;
	}

	old_com_frameTimeUS = com_frameTimeUS;

	// generate a command for this frame
	cl.cmdNumber++;
	cmdNum          = cl.cmdNumber & cl.cmdMask;
	cl.cmds[cmdNum] = CL_CreateCmd();
}

/**
 * @brief CL_ReadyToSendPacket
 *
 * @details Returns qfalse if we are over the maxpackets limit
 * and should choke back the bandwidth a bit by not sending
 * a packet this frame.  All the commands will still get
 * delivered in the next packet, but saving a header and
 * getting more delta compression will reduce total bandwidth.
 *
 * @return
 */
qboolean CL_ReadyToSendPacket(void)
{
	int oldPacketNum;
	int delta;

	// don't send anything if playing back a demo
	if (clc.demo.playing || cls.state == CA_CINEMATIC)
	{
		return qfalse;
	}

	// If we are downloading, we send no less than 50ms between packets
	if (*cls.download.downloadTempName &&
	    cls.realtime - clc.lastPacketSentTime < 50)
	{
		return qfalse;
	}

	// if we don't have a valid gamestate yet, only send
	// one packet a second
	if (cls.state != CA_ACTIVE &&
	    cls.state != CA_PRIMED &&
	    !*cls.download.downloadTempName &&
	    cls.realtime - clc.lastPacketSentTime < 1000)
	{
		return qfalse;
	}

	// send every frame for loopbacks
	if (clc.netchan.remoteAddress.type == NA_LOOPBACK)
	{
		return qtrue;
	}

	// send every frame for LAN
	if (Sys_IsLANAddress(&clc.netchan.remoteAddress))
	{
		return qtrue;
	}

	// check for exceeding cl_maxpackets
	if (cl_maxpackets->integer < 15)
	{
		Cvar_Set("cl_maxpackets", "15");
	}
	else if (cl_maxpackets->integer > 125)
	{
		Cvar_Set("cl_maxpackets", "125");
	}
	oldPacketNum = (clc.netchan.outgoingSequence - 1) & PACKET_MASK;
	delta        = cls.realtime -  cl.outPackets[oldPacketNum].p_realtime;
	if (delta < 1000 / cl_maxpackets->integer)
	{
		// the accumulated commands will go out in the next packet
		return qfalse;
	}

	return qtrue;
}

/**
 * @brief Create and send the command packet to the server
 * Including both the reliable commands and the usercmds
 *
 * @details During normal gameplay, a client packet will contain something like:
 *
 * 4   sequence number
 * 2   qport
 * 4   serverid
 * 4   acknowledged sequence number
 * 4   clc.serverCommandSequence
 * \<optional reliable commands\>
 * 1   clc_move or clc_moveNoDelta
 * 1   command count
 * \<count * usercmds\>
 */
void CL_WritePacket(void)
{
	msg_t     buf;
#ifdef __EMSCRIPTEN__
	static byte data[MAX_MSGLEN] __attribute__((aligned(16)));
#else
	byte      data[MAX_MSGLEN] __attribute__((aligned(16)));
#endif
	int       i, j;
	usercmd_t *cmd, *oldcmd;
	usercmd_t nullcmd;
	int       packetNum;
	int       oldPacketNum;
	int       count, key;

#ifdef __EMSCRIPTEN__
	if (cl.cmdMask <= 0 || cl.cmdBackup <= 0 || cl.cmdBackup > CMD_BACKUP_ETL)
	{
		cl.cmdBackup = CMD_BACKUP_ETL;
		cl.cmdMask   = CMD_MASK_ETL;
	}
	if (clc.reliableSequence - clc.reliableAcknowledge > MAX_RELIABLE_COMMANDS)
	{
		clc.reliableAcknowledge = clc.reliableSequence;
	}
#endif

	// don't send anything if playing back a demo
	if (clc.demo.playing || cls.state == CA_CINEMATIC)
	{
		return;
	}

	Com_Memset(&nullcmd, 0, sizeof(nullcmd));
	oldcmd = &nullcmd;

	MSG_Init(&buf, data, sizeof(data));

	if (!Com_IsCompatible(&clc.agent, 0x1))
	{
		MSG_EnableCharStrip(&buf);
	}

	MSG_Bitstream(&buf);
	// write the current serverId so the server
	// can tell if this is from the current gameState
	MSG_WriteLong(&buf, cl.serverId);

	// write the last message we received, which can
	// be used for delta compression, and is also used
	// to tell if we dropped a gamestate
	MSG_WriteLong(&buf, clc.serverMessageSequence);

	// write the last reliable message we received
	MSG_WriteLong(&buf, clc.serverCommandSequence);

	// write any unacknowledged clientCommands
	// NOTE: if you verbose this, you will see that there are quite a few duplicates
	// typically several unacknowledged cp or userinfo commands stacked up
	for (i = clc.reliableAcknowledge + 1 ; i <= clc.reliableSequence ; i++)
	{
#ifdef __EMSCRIPTEN__
		if (i - clc.reliableAcknowledge > 8)
		{
			break;
		}
#endif
		MSG_WriteByte(&buf, clc_clientCommand);
		MSG_WriteLong(&buf, i);
		MSG_WriteString(&buf, clc.reliableCommands[i & (MAX_RELIABLE_COMMANDS - 1)]);
	}

	// we want to send all the usercmds that were generated in the last
	// few packet, so even if a couple packets are dropped in a row,
	// all the cmds will make it to the server
	if (cl_packetdup->integer < 0)
	{
		Cvar_Set("cl_packetdup", "0");
	}
	else if (cl_packetdup->integer > 5)
	{
		Cvar_Set("cl_packetdup", "5");
	}
	oldPacketNum = (clc.netchan.outgoingSequence - 1 - cl_packetdup->integer) & PACKET_MASK;
	count        = cl.cmdNumber - cl.outPackets[oldPacketNum].p_cmdNumber;
#ifdef __EMSCRIPTEN__
	count = (cl.cmdNumber > 0) ? 1 : 0;
#endif
	if (count > MAX_PACKET_USERCMDS)
	{
		Com_DPrintf("WARNING: exceeded max usercmds per packet limit %i/%i\n", count, MAX_PACKET_USERCMDS);
		count = MAX_PACKET_USERCMDS;
	}
	if (count >= 1)
	{
		if (cl_showSend->integer)
		{
			Com_Printf("(%i)", count);
		}

		// begin a client move command
#ifdef __EMSCRIPTEN__
		MSG_WriteByte(&buf, clc_moveNoDelta);
#else
		if (cl_nodelta->integer || !cl.snap.valid || clc.demo.waiting
		    || clc.serverMessageSequence != cl.snap.messageNum)
		{
			MSG_WriteByte(&buf, clc_moveNoDelta);
		}
		else
		{
			MSG_WriteByte(&buf, clc_move);
		}
#endif

		// write the command count
		MSG_WriteByte(&buf, count);

		// use the checksum feed in the key
		key = clc.checksumFeed;
		// also use the message acknowledge
		key ^= clc.serverMessageSequence;
		// also use the last acknowledged server command in the key
		key ^= MSG_HashKey(clc.serverCommands[clc.serverCommandSequence & (MAX_RELIABLE_COMMANDS - 1)], 32, 0);

		// write all the commands, including the predicted command
		for (i = 0 ; i < count ; i++)
		{
			j   = (cl.cmdNumber - count + i + 1) & cl.cmdMask;
#ifdef __EMSCRIPTEN__
			if (j < 0 || j >= CMD_BACKUP_ETL)
			{
				continue;
			}
#endif
			cmd = &cl.cmds[j];
			MSG_WriteDeltaUsercmdKey(&buf, key, oldcmd, cmd);
			oldcmd = cmd;
#ifdef __EMSCRIPTEN__
			if (buf.overflowed)
			{
				break;
			}
#endif
		}
	}

	// deliver the message
	packetNum                             = clc.netchan.outgoingSequence & PACKET_MASK;
	cl.outPackets[packetNum].p_realtime   = cls.realtime;
	cl.outPackets[packetNum].p_serverTime = oldcmd->serverTime;
	cl.outPackets[packetNum].p_cmdNumber  = cl.cmdNumber;
	clc.lastPacketSentTime                = cls.realtime;

	if (cl_showSend->integer)
	{
		Com_Printf("%i ", buf.cursize);
	}
#ifdef __EMSCRIPTEN__
	{
		static int etjsWriteLog;
		if (etjsWriteLog < 8)
		{
			Com_DPrintf("ETJS WritePacket state=%d size=%d overflow=%d countReady=%d\n",
			           cls.state, buf.cursize, (int)buf.overflowed, cl.cmdNumber);
			etjsWriteLog++;
		}
	}
#endif
	CL_Netchan_Transmit(&clc.netchan, &buf);

	// clients never really should have messages large enough
	// to fragment, but in case they do, fire them all off
	// at once
	// - this causes a packet burst, which is bad karma for winsock
	// added a WARNING message, we'll see if there are legit situations where this happens
	while (clc.netchan.unsentFragments)
	{
		if (cl_showSend->integer)
		{
			Com_Printf("WARNING: unsent fragments (not supposed to happen!)\n");
		}
		CL_Netchan_TransmitNextFragment(&clc.netchan);
	}
}

/**
 * @brief Called every frame to builds and sends a command packet to the server.
 */
void CL_SendCmd(void)
{
	// don't send any message if not connected
	if (cls.state < CA_CONNECTED)
	{
		return;
	}

	// don't send commands if paused
	if (com_sv_running->integer && sv_paused->integer && cl_paused->integer)
	{
		return;
	}

	// we create commands even if a demo is playing,
	CL_CreateNewCommands();

	// don't send a packet if the last packet was sent too recently
	if (!CL_ReadyToSendPacket())
	{
		if (cl_showSend->integer)
		{
			Com_Printf(". ");
		}
		return;
	}

	CL_WritePacket();
}

#ifdef __EMSCRIPTEN__
void ETJS_AddLook(float yaw, float pitch);

/**
 * @brief Turn the local view by argv(1) degrees. Used by the browser harness
 * to drive a visible look without depending on SDL key mapping.
 */
static void CL_ETJSYaw_f(void)
{
	float delta = (float)atof(Cmd_Argv(1));

	if (delta == 0.f)
	{
		delta = 30.f;
	}
	ETJS_AddLook(delta, 0.f);
	Com_DPrintf("ETJS yaw now %.1f (delta %.1f)\n", cl.viewangles[YAW], delta);
}
#endif

/**
 * @brief CL_InitInput
 */
void CL_InitInput(void)
{
	Cmd_AddCommand("+moveup", IN_UpDown);
	Cmd_AddCommand("-moveup", IN_UpUp);
	Cmd_AddCommand("+movedown", IN_DownDown);
	Cmd_AddCommand("-movedown", IN_DownUp);
	Cmd_AddCommand("+left", IN_LeftDown);
	Cmd_AddCommand("-left", IN_LeftUp);
#ifdef __EMSCRIPTEN__
	Cmd_AddCommand("etjsyaw", CL_ETJSYaw_f);
#endif
	Cmd_AddCommand("+right", IN_RightDown);
	Cmd_AddCommand("-right", IN_RightUp);
	Cmd_AddCommand("+forward", IN_ForwardDown);
	Cmd_AddCommand("-forward", IN_ForwardUp);
	Cmd_AddCommand("+back", IN_BackDown);
	Cmd_AddCommand("-back", IN_BackUp);
	Cmd_AddCommand("+lookup", IN_LookupDown);
	Cmd_AddCommand("-lookup", IN_LookupUp);
	Cmd_AddCommand("+lookdown", IN_LookdownDown);
	Cmd_AddCommand("-lookdown", IN_LookdownUp);
	Cmd_AddCommand("+strafe", IN_StrafeDown);
	Cmd_AddCommand("-strafe", IN_StrafeUp);
	Cmd_AddCommand("+moveleft", IN_MoveleftDown);
	Cmd_AddCommand("-moveleft", IN_MoveleftUp);
	Cmd_AddCommand("+moveright", IN_MoverightDown);
	Cmd_AddCommand("-moveright", IN_MoverightUp);
	Cmd_AddCommand("+speed", IN_SpeedDown);
	Cmd_AddCommand("-speed", IN_SpeedUp);

	Cmd_AddCommand("+attack", IN_Button0Down);     // ---- id   (primary firing)
	Cmd_AddCommand("-attack", IN_Button0Up);

	Cmd_AddCommand("+button1", IN_Button1Down);
	Cmd_AddCommand("-button1", IN_Button1Up);

	Cmd_AddCommand("+useitem", IN_UseItemDown);
	Cmd_AddCommand("-useitem", IN_UseItemUp);

	Cmd_AddCommand("+salute", IN_Button3Down);
	Cmd_AddCommand("-salute", IN_Button3Up);

	Cmd_AddCommand("+activate", IN_ActivateDown);
	Cmd_AddCommand("-activate", IN_ActivateUp);

	Cmd_AddCommand("+prone", IN_ProneDown);
	Cmd_AddCommand("-prone", IN_ProneUp);

	Cmd_AddCommand("+sprint", IN_SprintDown);
	Cmd_AddCommand("-sprint", IN_SprintUp);

	// wolf buttons
	Cmd_AddCommand("+attack2", IN_Wbutton0Down);          // secondary firing
	Cmd_AddCommand("-attack2", IN_Wbutton0Up);
	Cmd_AddCommand("+zoom", IN_ZoomDown);
	Cmd_AddCommand("-zoom", IN_ZoomUp);
	Cmd_AddCommand("+reload", IN_ReloadDown);
	Cmd_AddCommand("-reload", IN_ReloadUp);
	Cmd_AddCommand("+leanleft", IN_LeanLeftDown);
	Cmd_AddCommand("-leanleft", IN_LeanLeftUp);
	Cmd_AddCommand("+leanright", IN_LeanRightDown);
	Cmd_AddCommand("-leanright", IN_LeanRightUp);


	Cmd_AddCommand("+mlook", IN_MLookDown);
	Cmd_AddCommand("-mlook", IN_MLookUp);

	Cmd_AddCommand("help", IN_Help);

	cl_nodelta   = Cvar_Get("cl_nodelta", "0", 0);
	cl_debugMove = Cvar_Get("cl_debugMove", "0", 0);
}

/**
 * @brief CL_ClearKeys clears any active action keys
 */
void CL_ClearKeys(void)
{
	Com_Memset(kb, 0, sizeof(kb));
}

#ifdef __EMSCRIPTEN__
/**
 * Immediate look offset from the page (mouse/keyboard). Updates the
 * client viewangles so the next usercmd and predicted view rotate.
 */
EMSCRIPTEN_KEEPALIVE
void ETJS_AddLook(float yaw, float pitch)
{
	static int lookLog;

	/* Follow-cam: local mouse must not rotate the followed player's view. */
	if (cls.state == CA_ACTIVE && cl.snap.valid && (cl.snap.ps.pm_flags & 4096))
	{
		return;
	}
	if (Cvar_VariableIntegerValue("etjs_resetlook"))
	{
		cl.viewangles[PITCH] = 0.f;
		Cvar_Set("etjs_resetlook", "0");
	}

	/* Usercmd pitch is cyclic. Canonicalize hook-produced values such as 355
	 * to -5 before applying the browser delta and the manual-look clamp. */
	cl.viewangles[PITCH] = AngleNormalize180(cl.viewangles[PITCH]);
	cl.viewangles[YAW]   += yaw;
	cl.viewangles[PITCH] += pitch;
	if (cl.viewangles[PITCH] > 89.f)
	{
		cl.viewangles[PITCH] = 89.f;
	}
	else if (cl.viewangles[PITCH] < -89.f)
	{
		cl.viewangles[PITCH] = -89.f;
	}
	Cvar_Set("etjs_yaw", va("%d", (int)cl.viewangles[YAW]));
	Cvar_Set("etjs_pitch", va("%d", (int)cl.viewangles[PITCH]));
	if (lookLog < 8 && (yaw != 0.f || pitch != 0.f))
	{
		Com_DPrintf("ETJS look yaw=%.1f pitch=%.1f -> %.1f %.1f\n",
		           yaw, pitch, cl.viewangles[YAW], cl.viewangles[PITCH]);
		lookLog++;
	}
}

extern qboolean ETJS_StartupMenuClick(float x640, float y640);

EMSCRIPTEN_KEEPALIVE
void ETJS_KeyEvent(int key, int down)
{
	if (!key)
	{
		return;
	}
	if (down && cls.state == CA_DISCONNECTED)
	{
		/* Official parsed MAIN owns clicks. The leftover C-drawn JOIN
		 * hit-test must not swallow mouse1 when those menus loaded. */
		if (key == K_MOUSE1 && Cvar_VariableIntegerValue("etjs_menucount") <= 0)
		{
			if (ETJS_StartupMenuClick(Cvar_VariableValue("etjs_cx"), Cvar_VariableValue("etjs_cy")))
			{
				return;
			}
		}
	}
	CL_KeyEvent(key, down ? qtrue : qfalse, Sys_Milliseconds());
}

EMSCRIPTEN_KEEPALIVE
void ETJS_CharEvent(int ch)
{
	if (ch > 0)
	{
		CL_CharEvent(ch);
	}
}

/**
 * Open text or voice communication synchronously from the browser input
 * bridge. Queuing these commands from JavaScript races pointer-lock loss and
 * leaves the page guessing whether the UI catcher actually opened.
 *
 * mode 1: global chat, mode 2: team chat, mode 3: quick voice menu
 */
EMSCRIPTEN_KEEPALIVE
int ETJS_OpenCommunication(int mode)
{
	const char *command;
	int menu;
	intptr_t activeMenu;
	int opened;

	Com_Printf("ETJS communication request mode=%d state=%d cg=%d ui=%d catchers=%d active=%ld\n",
	           mode, (int)cls.state, cgvm ? 1 : 0, uivm ? 1 : 0,
	           cls.keyCatchers,
	           uivm ? (long)VM_Call(uivm, UI_GET_ACTIVE_MENU) : -1L);

	if (cls.state != CA_ACTIVE || !cgvm || !uivm)
	{
		Com_Printf("ETJS communication unavailable (state=%d cg=%d ui=%d)\n",
		           (int)cls.state, cgvm ? 1 : 0, uivm ? 1 : 0);
		return 0;
	}

	switch (mode)
	{
		case 1:
			command = "messagemode";
			menu = UIMENU_INGAME_MESSAGEMODE;
			break;
		case 2:
			command = "messagemode2";
			menu = UIMENU_INGAME_MESSAGEMODE;
			break;
		case 3:
			command = "mp_quickmessage";
			menu = UIMENU_WM_QUICKMESSAGE;
			break;
		default: return 0;
	}

	/* Execute the stock cgame command synchronously.  In particular,
	 * CG_QuickMessage_f clears cgame event handling before it asks the UI VM to
	 * open the voice menu.  Calling UI_SET_ACTIVE_MENU here skipped that state
	 * transition, so the next cgame frame immediately reclaimed input and T,
	 * Y, V and Escape all appeared to do nothing in the browser. */
	Cmd_ExecuteString(command);
	activeMenu = VM_Call(uivm, UI_GET_ACTIVE_MENU);
	opened = (cls.keyCatchers & KEYCATCH_UI) != 0 && activeMenu == menu;
	Com_Printf("ETJS communication result mode=%d command=%s requested=%d active=%ld catchers=%d opened=%d\n",
	           mode, command, menu, (long)activeMenu, cls.keyCatchers, opened);
	return opened;
}

EMSCRIPTEN_KEEPALIVE
int ETJS_CvarInt(const char *name)
{
	if (!name || !name[0])
	{
		return 0;
	}
	return Cvar_VariableIntegerValue(name);
}

EMSCRIPTEN_KEEPALIVE
void ETJS_SetMove(int forward, int right, int up)
{
	static int moveLog;

	etjsMoveForward = forward;
	etjsMoveRight   = right;
	etjsMoveUp      = up;

	kb[KB_FORWARD].active   = (forward > 0) ? qtrue : qfalse;
	kb[KB_BACK].active      = (forward < 0) ? qtrue : qfalse;
	kb[KB_MOVERIGHT].active = (right > 0) ? qtrue : qfalse;
	kb[KB_MOVELEFT].active  = (right < 0) ? qtrue : qfalse;
	kb[KB_UP].active        = (up > 0) ? qtrue : qfalse;
	kb[KB_DOWN].active      = (up < 0) ? qtrue : qfalse;

	if (moveLog < 8 && (forward || right || up))
	{
		Com_DPrintf("ETJS SetMove f=%d r=%d u=%d catchers=%d\n",
		           forward, right, up, cls.keyCatchers);
		moveLog++;
	}
}

EMSCRIPTEN_KEEPALIVE
void ETJS_MouseEvent(int dx, int dy)
{
	CL_MouseEvent(dx, dy, Sys_Milliseconds());
}

EMSCRIPTEN_KEEPALIVE
void ETJS_SetCursor(float x, float y)
{
	static float lastx = 320.f;
	static float lasty = 240.f;
	int          dx    = (int)(x - lastx);
	int          dy    = (int)(y - lasty);

	Cvar_Set("etjs_cx", va("%f", x));
	Cvar_Set("etjs_cy", va("%f", y));
	lastx = x;
	lasty = y;

	if (uivm && (cls.keyCatchers & KEYCATCH_UI))
	{
		/* Pin then place so a page click hits the official 640-space control. */
		VM_Call(uivm, UI_MOUSE_EVENT, -10000, -10000);
		VM_Call(uivm, UI_MOUSE_EVENT, (int)x, (int)y);
	}
	else if (cgvm && (cls.keyCatchers & KEYCATCH_CGAME))
	{
		/* Cgame panels consume relative deltas. Pin and place the cursor so
		 * browser coordinates remain exact across limbo/debrief transitions. */
		VM_Call(cgvm, CG_MOUSE_EVENT, -10000, -10000);
		VM_Call(cgvm, CG_MOUSE_EVENT, (int)x, (int)y);
	}
}

#ifdef __EMSCRIPTEN__
extern glconfig_t glConfig;
#endif

EMSCRIPTEN_KEEPALIVE
void ETJS_SetResolution(int w, int h)
{
	extern qboolean com_fullyInitialized;

	if (!com_fullyInitialized)
	{
		return;
	}
	if (w < 320)
	{
		w = 320;
	}
	if (h < 240)
	{
		h = 240;
	}
	cls.glconfig.vidWidth      = w;
	cls.glconfig.vidHeight     = h;
	cls.glconfig.windowAspect  = (float)w / (float)h;
	cls.glconfig.windowWidth   = w;
	cls.glconfig.windowHeight  = h;
	glConfig.vidWidth          = w;
	glConfig.vidHeight         = h;
	glConfig.windowAspect      = cls.glconfig.windowAspect;
	glConfig.windowWidth       = w;
	glConfig.windowHeight      = h;
	Cvar_Set("r_customwidth", va("%d", w));
	Cvar_Set("r_customheight", va("%d", h));
}
#endif
