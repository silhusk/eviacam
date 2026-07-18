/////////////////////////////////////////////////////////////////////////////
// Name:        mousecontrol.cpp
// Purpose: cross platform mouse control api
// Author:      Cesar Mauri Loba (cesar at crea-si dot com)
// Modified by: 
// Created:     
// Copyright:   (C) 2008-14 Cesar Mauri Loba - CREA Software Systems
// 
//  This program is free software: you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation, either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
/////////////////////////////////////////////////////////////////////////////

// TODO: under X11. Test XTest extensions enabled
//if(!XTestQueryExtension(display, &ev, &er, &ma, &mi))
//{
//fprintf(stderr, "XTest extension not supported on server.\n");
//exit(1);
//}
#include <math.h>
#include <stdio.h>
#include "simplelog.h"

#if defined(WIN32)
//
// Windows
//
#define _WIN32_WINNT 0x0500
#include <windows.h>
#define MOUSE_EXTRA_INFO 69

inline float roundf(float x) { return (x-floorf(x))>0.5 ? ceilf(x) : floorf(x); }

#else	// WIN32
//
// Linux
//
#include <stdexcept>
#include <unistd.h>

#endif // WIN32

#if defined(WITH_EI)
#include <wx/display.h>
#endif

#if defined(WITH_X11)
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#endif

#include <assert.h>
#include <string.h>
#include "mousecontrol.h"

// Mouse actions
#define MOUSE_MOVE_ABS	0x8000		// Absolute motion
#define MOUSE_MOVE_REL	0x0000		// Relative motion
#define MOUSE_LEFTDOWN  0x0002		// Left button down
#define MOUSE_LEFTUP    0x0004		// Left button up
#define MOUSE_RIGHTDOWN   0x0008	// Right button down
#define MOUSE_RIGHTUP     0x0010	// Right button up 
#define MOUSE_MIDDLEDOWN  0x0020	// Middle button down
#define MOUSE_MIDDLEUP    0x0040	// Middle button up 

static
void sleep_milliseconds(unsigned ms)
{
	if (!ms) return;
#ifdef WIN32
	Sleep (ms);
#else
	usleep (ms * 1000);
#endif
}

CMouseControl::CMouseControl ()
: m_enabledRestrictedWorkingArea(false)
, m_enabledWrapPointer(false)
{
	m_leftPercent= m_rightPercent= m_topPercent= m_bottomPercent= 1.0f;
	m_VirtualXIni= m_VirtualYIni= 0;

	m_fDx= m_fDy= 1.0f;
	m_minDeltaThreshold= 0.0f;
	m_actualMotionWeight= 1.0f;
	m_dxant= 0.0f; m_dyant= 0.0f;

	for (int i= 0; i< ACCEL_ARRAY_SIZE; i++) m_accelArray[i]= (float) 1;

	m_sendActionWait= 0;
}

CMouseControl::~CMouseControl()
{}

void CMouseControl::OpenDisplay()
{
	// Read screen size
	OnDisplayChanged ();

	m_VirtualHeight= (float) m_ScreenHeight;
	m_VirtualWidth= (float) m_ScreenWidth;
}

void CMouseControl::OnDisplayChanged ()
{
	GetScreenSize();
	RecomputeWorkingArea ();
}

void CMouseControl::SetAbsVirtualResolution (float xIni, float yIni, float width, float height)
{
	assert (xIni>= 0 && yIni>= 0 && width> 0 && height> 0);
	
	m_VirtualXIni= xIni;
	m_VirtualYIni= yIni;
	m_VirtualWidth= width;
	m_VirtualHeight= height;
}

void CMouseControl::SetWorkingArea (float leftPercent, float rightPercent, float topPercent, float bottomPercent)
{
	SetTopPercent (topPercent);		
	SetLeftPercent (leftPercent);
	SetRightPercent (rightPercent);
	SetBottomPercent (bottomPercent);
}

void CMouseControl::RecomputeWorkingArea ()
{
	m_minScreenX=	(m_ScreenWidth - 
					 (int) ((float) m_ScreenWidth * m_leftPercent)) / 2;
	m_minScreenY=	(m_ScreenHeight - 
					 (int) ((float) m_ScreenHeight * m_topPercent)) / 2;
	m_maxScreenX=	(m_ScreenWidth - 1) - (m_ScreenWidth - 
					 (int) ((float) m_ScreenWidth * m_rightPercent)) / 2;
	m_maxScreenY=	(m_ScreenHeight - 1) - (m_ScreenHeight - 
					 (int) ((float) m_ScreenHeight * m_bottomPercent)) / 2;
}

void CMouseControl::SetRelAcceleration2 (long delta0, float factor0,
						long delta1, float factor1)
{
	assert (delta0> 2 &&delta1> 2); 
	assert (factor0> 0.0f && factor1> 0.0f);
	
	if (delta0>= ACCEL_ARRAY_SIZE) delta0= ACCEL_ARRAY_SIZE;
	if (delta1>= ACCEL_ARRAY_SIZE) delta1= ACCEL_ARRAY_SIZE;

	int i;

	for (i= 0; i< delta0; i++) m_accelArray[i]= 1;
	for (;i< delta1; i++) m_accelArray[i]= factor0;
	float j= 0;
	for (;i< ACCEL_ARRAY_SIZE; i++) {
		m_accelArray[i]= factor0 * factor1 + j;
		j+= 0.1f;
	}
}

bool CMouseControl::EnforceWorkingAreaLimits (int &x, int &y)
{
	bool retval= false;

	if (x< m_minScreenX) { x= m_minScreenX; retval= true; }
	else if (x> m_maxScreenX) { x= m_maxScreenX; retval= true; }
	
	if (y< m_minScreenY) { y= m_minScreenY; retval= true; }
	else if (y> m_maxScreenY) { y= m_maxScreenY; retval= true; }

	return retval;
}

void CMouseControl::Virt2Fis (float virtX, float virtY, float &fisX, float &fisY)
{
	float fFisX, fFisY, fVirtWidth, fVirtHeight;

	fFisX= virtX - m_VirtualXIni;
	fFisY= virtY - m_VirtualYIni;
	fVirtWidth= m_VirtualWidth; 
	fVirtHeight= m_VirtualHeight;

	if (fFisX< 0.0f) fFisX= 0.0f;
	else if (fFisX>= fVirtWidth) fFisX= 1.0f; 
	else fFisX/= fVirtWidth;

	if (fFisY< 0.0f) fFisY= 0.0f;
	else if (fFisY>= fVirtHeight) fFisY= 1.0f; 
	else fFisY/= fVirtHeight;

	// To integer
	fisX= fFisX * (float) (m_ScreenWidth - 1);
	fisY= fFisY * (float) (m_ScreenHeight - 1);
}

void CMouseControl::MovePointerAbs (float x, float y)
{
//	OnDisplayChanged ();

	int iX, iY;
	float fisX, fisY, dx, dy;	

	Virt2Fis (x, y, fisX, fisY);

	GetPointerLocation (iX, iY);	
	dx= fisX - (float) iX;
	dy= fisY - (float) iY;
	
	// Low-pass filter	
	dx= dx * (1.0f - m_actualMotionWeight) + m_dxant * m_actualMotionWeight;
	dy= dy * (1.0f - m_actualMotionWeight) + m_dyant * m_actualMotionWeight;
	m_dxant= dx; m_dyant= dy;

	// Map to screen coordinates
	iX= iX + (int) dx;
	iY= iY + (int) dy;
	
	EnforceWorkingAreaLimits (iX, iY);
	DoMovePointerAbs (iX, iY);
}

float CMouseControl::MovePointerRel (float dx, float dy, int* dxRes, int* dyRes)
{
	OnDisplayChanged ();

	// Apply factors
	dx*= m_fDx;
	dy*= m_fDy;

	// Low-pass filter	
	dx= dx * (1.0f - m_actualMotionWeight) + m_dxant * m_actualMotionWeight;
	dy= dy * (1.0f - m_actualMotionWeight) + m_dyant * m_actualMotionWeight;
	m_dxant= dx; m_dyant= dy;

	// Acceleration
	float distance= (float) ::sqrt (dx * dx + dy * dy);

	unsigned int iAccelArray= (unsigned int) (distance + 0.5f);
	if (iAccelArray>= ACCEL_ARRAY_SIZE) iAccelArray= ACCEL_ARRAY_SIZE - 1;
	dx*= m_accelArray[iAccelArray];
	dy*= m_accelArray[iAccelArray];

	// Apply delta threshold
	if (-m_minDeltaThreshold < dx && dx < m_minDeltaThreshold) dx= 0.0f;
	if (-m_minDeltaThreshold < dy && dy < m_minDeltaThreshold) dy= 0.0f;
	
	int idx= (int) roundf(dx);
	int idy= (int) roundf(dy);
	int mouseX, mouseY;
	if (m_enabledRestrictedWorkingArea && !m_enabledWrapPointer) {
		GetPointerLocation (mouseX, mouseY);
		if (mouseX + idx< m_minScreenX) idx= m_minScreenX - mouseX;
		else if (mouseX + idx > m_maxScreenX) idx= m_maxScreenX - mouseX;
		if (mouseY + idy < m_minScreenY) idy= m_minScreenY - mouseY;
		else if (mouseY + idy > m_maxScreenY) idy= m_maxScreenY - mouseY;
	}
	
	if (m_enabledWrapPointer) {
		int minWrapX= 0;
		int maxWrapX= m_ScreenWidth;
		int minWrapY= 0;
		int maxWrapY= m_ScreenHeight;
				
		if (m_enabledRestrictedWorkingArea) {
			minWrapX= m_minScreenX;
			maxWrapX= m_maxScreenX;
			minWrapY= m_minScreenY;
			maxWrapY= m_maxScreenY;
		}

		GetPointerLocation(mouseX, mouseY);
		if (mouseX + idx < minWrapX) {
			idx -= mouseX - minWrapX;
			DoMovePointerAbs(maxWrapX, mouseY);
		}		
		if (mouseX + idx > maxWrapX) {
			idx -= maxWrapX - mouseX;
			DoMovePointerAbs(minWrapX, mouseY);
		}
		if (mouseY + idy < minWrapY) {
			idy -= mouseY - minWrapY;
			DoMovePointerAbs(mouseX, maxWrapY);
		}
		if (mouseY + idy > maxWrapY) {
			idy -= maxWrapY - mouseY;
			DoMovePointerAbs(mouseX, minWrapY);
		}
	}

	DoMovePointerRel (idx, idy);
	if (dxRes) *dxRes= idx;
	if (dyRes) *dyRes= idy;

	return (float) sqrt((double)(idx * idx + idy * idy));
}

void CMouseControl::DoMovePointerAbs (long x, long y)
{
	SendMouseCommand (x, y, MOUSE_MOVE_ABS);
}

void CMouseControl::DoMovePointerRel (long dx, long dy)
{
	SendMouseCommand (dx, dy, MOUSE_MOVE_REL);
}

void CMouseControl::CenterPointer ()
{
	DoMovePointerAbs(m_ScreenWidth/2, m_ScreenHeight/2);
}

void CMouseControl::LeftDown ()
{
	SendMouseCommand (0, 0,	MOUSE_LEFTDOWN);
}

void CMouseControl::LeftUp ()
{
	SendMouseCommand (0, 0,	MOUSE_LEFTUP);
}

void CMouseControl::MiddleDown ()
{
	SendMouseCommand (0, 0,	MOUSE_MIDDLEDOWN);
}

void CMouseControl::MiddleUp ()
{
	SendMouseCommand (0, 0,	MOUSE_MIDDLEUP);
}

void CMouseControl::RightDown ()
{
	SendMouseCommand (0, 0,	MOUSE_RIGHTDOWN);
}

void CMouseControl::RightUp ()
{
	SendMouseCommand (0, 0,	MOUSE_RIGHTUP);
}

void CMouseControl::LeftClick ()
{
	LeftDown ();
	sleep_milliseconds(m_sendActionWait);
	LeftUp ();
}

void CMouseControl::MiddleClick ()
{
	MiddleDown ();
	sleep_milliseconds(m_sendActionWait);
	MiddleUp ();
}

void CMouseControl::RightClick ()
{	
	RightDown ();
	sleep_milliseconds(m_sendActionWait);
	RightUp ();
}

void CMouseControl::LeftDblClick ()
{
	LeftClick ();
	sleep_milliseconds(m_sendActionWait);
	LeftClick ();
}

#if defined(WIN32)

CMouseControlWin::CMouseControlWin (void *pDisplay)
: CMouseControl()
{
	// Under Windows display parameter is ignored
	assert (pDisplay== NULL);
}

void CMouseControlWin::GetScreenSize()
{
	DEVMODE devMode;
	// Get screen size. TODO: test with multiple displays
	BOOL retval= EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &devMode);
	if (!retval) { exit (-1); }

	m_ScreenHeight= devMode.dmPelsHeight;
	m_ScreenWidth= devMode.dmPelsWidth;
	slog_write (SLOG_PRIO_DEBUG, "current screen size: %d, %d\n", m_ScreenWidth, m_ScreenHeight);
}

void CMouseControlWin::GetPointerLocation (int& x, int& y)
{
	CURSORINFO pci;

	pci.cbSize= sizeof(CURSORINFO);
	pci.ptScreenPos.x= 0;
	pci.ptScreenPos.y= 0;

	GetCursorInfo(&pci);

	x= (int) pci.ptScreenPos.x;
	y= (int) pci.ptScreenPos.y;
}

void CMouseControlWin::SendMouseCommand (long x, long y, int flags)
{
	INPUT ip;

	// Allways define MOUSEEVENTF_MOVE flag, other flags are coincident
	// with native flags under windows
	flags|= MOUSEEVENTF_MOVE;

	if (flags & MOUSE_MOVE_ABS)	{
		// Normalize absolute motion
		x= (x * 65535) / (m_ScreenWidth - 1);
		y= (y * 65535) / (m_ScreenHeight - 1);
	}

	/* Need to swap buttons? */
	if (flags & (MOUSE_LEFTDOWN | MOUSE_LEFTUP | MOUSE_RIGHTDOWN | MOUSE_RIGHTUP) &&
		::GetSystemMetrics(SM_SWAPBUTTON)) {
		if (flags & MOUSE_LEFTDOWN) {
			flags &= ~MOUSE_LEFTDOWN;
			flags |= MOUSE_RIGHTDOWN;
		}
		else if (flags & MOUSE_RIGHTDOWN) {
			flags &= ~MOUSE_RIGHTDOWN;
			flags |= MOUSE_LEFTDOWN;
		}
		if (flags & MOUSE_LEFTUP) {
			flags &= ~MOUSE_LEFTUP;
			flags |= MOUSE_RIGHTUP;
		}
		else if (flags & MOUSE_RIGHTUP) {
			flags &= ~MOUSE_RIGHTUP;
			flags |= MOUSE_LEFTUP;
		}
		}

		ip.type = INPUT_MOUSE;
		ip.mi.dwFlags = flags;
		ip.mi.mouseData = 0;
		ip.mi.dwExtraInfo = MOUSE_EXTRA_INFO;
		ip.mi.time = 0;
		ip.mi.dx= x;
		ip.mi.dy= y;

		SendInput(1, &ip, sizeof(ip));
}

#endif // WIN32
#if defined(WITH_X11)

CMouseControlX11::CMouseControlX11 (void *pDisplay)
: CMouseControl()
, m_closeDisplay(false)
{
	if (pDisplay) m_pDisplay= pDisplay;
	else {
		m_pDisplay= XOpenDisplay(NULL);
		m_closeDisplay= true;
		assert (m_pDisplay);
		if (!m_pDisplay) throw std::runtime_error("mousecontrol: cannot open display");
	}
}

CMouseControlX11::~CMouseControlX11()
{
	if (m_closeDisplay) XCloseDisplay(static_cast<Display*>(m_pDisplay));
}

void CMouseControlX11::GetScreenSize()
{
	m_ScreenHeight=
		DisplayHeight (static_cast<Display*>(m_pDisplay), DefaultScreen (static_cast<Display*>(m_pDisplay)));
	m_ScreenWidth=
		DisplayWidth (static_cast<Display*>(m_pDisplay), DefaultScreen (static_cast<Display*>(m_pDisplay)));
	slog_write (SLOG_PRIO_DEBUG, "current screen size: %d, %d\n", m_ScreenWidth, m_ScreenHeight);
}

void CMouseControlX11::GetPointerLocation (int& x, int& y)
{
	Window root, child;
	int rootX, rootY;
	unsigned int xstate;

	Window rootWin=
	RootWindow (static_cast<Display*>(m_pDisplay), DefaultScreen (static_cast<Display*>(m_pDisplay)));
	XQueryPointer(
		static_cast<Display*>(m_pDisplay), rootWin, &root, &child, &rootX, &rootY, &x, &y, &xstate );
}

void CMouseControlX11::SendMouseCommand (long x, long y, int flags)
{
	if (flags== MOUSE_MOVE_ABS)
		// Absolute motion
		XTestFakeMotionEvent(
			static_cast<Display*>(m_pDisplay),
							 DefaultScreen(static_cast<Display*>(m_pDisplay)),
							 x, y,
					   CurrentTime
		);
	else if (flags== MOUSE_MOVE_REL)
		// Relative motion
		XTestFakeRelativeMotionEvent(static_cast<Display*>(m_pDisplay), x, y, CurrentTime);
	else
	{
		// Button press
		bool is_press= false;
		unsigned int button= 0;;

		switch (flags)
		{
			case MOUSE_LEFTDOWN:  	// Left button down
				button= 1; is_press= true;
				break;
			case MOUSE_LEFTUP:		// Left button up
				button= 1; is_press= false;
				break;
			case MOUSE_RIGHTDOWN:	// Right button down
				button= 3; is_press= true;
				break;
			case MOUSE_RIGHTUP:		// Right button up
				button= 3; is_press= false;
				break;
			case MOUSE_MIDDLEDOWN:	// Middle button down
				button= 2; is_press= true;
				break;
			case MOUSE_MIDDLEUP:	// Middle button up
				button= 2; is_press= false;
				break;
			default:
				assert (false);
		}

		XTestFakeButtonEvent(static_cast<Display*>(m_pDisplay), button, is_press, CurrentTime);
	}
	XFlush (static_cast<Display*>(m_pDisplay));
}

#endif // X11
#if defined(WITH_EI)

void handleEiLogEvent(ei *ei, ei_log_priority priority, const char *message, ei_log_context *) {
	slog_write(SLOG_PRIO_DEBUG, "%s", message);
}

CMouseControlEI::CMouseControlEI()
: m_ei_open(false),
  m_ei_failed(false),
  m_xdp_portal(NULL),
  m_xdp_session(NULL),
  m_ei_sequence(0),
  m_ei(NULL),
  m_ei_device(NULL)
{}

CMouseControlEI::~CMouseControlEI()
{
	// ei_device_close(m_ei_device);
	// ei_device_ref(m_ei_device);
	// m_ei = ei_unref(m_ei);
}

void CMouseControlEI::handleCreateSession(GAsyncResult *res)
{
	GError *error = NULL;
	m_xdp_session = xdp_portal_create_remote_desktop_session_finish(m_xdp_portal, res, &error);
	if (m_xdp_session == NULL) {
		m_ei_failed = true;
		slog_write(SLOG_PRIO_ERR, "failed to create xdp session: %s", error->message);
		return;
	}
	slog_write(SLOG_PRIO_DEBUG, "xdp session created");

	xdp_session_start(
		m_xdp_session,
		NULL, // parent window
		NULL, // cancellable
		[](GObject *obj, GAsyncResult *res, gpointer data) {
			static_cast<CMouseControlEI *>(data)->handleStartSession(res);
		},
		this);
}

void CMouseControlEI::handleStartSession(GAsyncResult *res)
{
	GError *error = NULL;
	if (!xdp_session_start_finish(m_xdp_session, res, &error)) {
		m_ei_failed = true;
		slog_write(SLOG_PRIO_ERR, "failed to start xdp session: %s", error->message);
		return;
	}
	slog_write(SLOG_PRIO_DEBUG, "xdp session started");

	error = NULL;
	int fd = xdp_session_connect_to_eis(m_xdp_session, &error);
	if (error != NULL) {
		m_ei_failed = true;
		slog_write(SLOG_PRIO_ERR, "failed to connect to EIS: %s", error->message);
		return;
	}
	slog_write(SLOG_PRIO_DEBUG, "session connected to EIS");

	m_ei = ei_new_sender(NULL);
	if (m_ei == NULL) {
		m_ei_failed = true;
		slog_write(SLOG_PRIO_ERR, "ei_new_sender failed, input emulation will not be available");
		return;
	}
	slog_write(SLOG_PRIO_DEBUG, "ei sender created");
	ei_log_set_priority(m_ei, EI_LOG_PRIORITY_DEBUG);
	ei_log_set_handler(m_ei, handleEiLogEvent);
	ei_configure_name(m_ei, "eviacam");

	int rc = ei_setup_backend_fd(m_ei, fd);
	if (rc != 0) {
		m_ei_failed = true;
		slog_write(SLOG_PRIO_ERR, "failed to setup EI backend fd: %s", strerror(-rc));
		return;
	}
	slog_write(SLOG_PRIO_DEBUG, "ei backend setup done");
}

void CMouseControlEI::OpenDisplay()
{
	m_xdp_portal = xdp_portal_new();
	if (m_xdp_portal == NULL) {
		m_ei_failed = true;
		slog_write(SLOG_PRIO_ERR, "xdp_portal_new failed");
		return;
	}
	slog_write(SLOG_PRIO_DEBUG, "xdp portal created");

	xdp_portal_create_remote_desktop_session_full(
		m_xdp_portal, XDP_DEVICE_POINTER, XDP_OUTPUT_NONE,
		XDP_REMOTE_DESKTOP_FLAG_NONE, XDP_CURSOR_MODE_HIDDEN, XDP_PERSIST_MODE_PERSISTENT,
		NULL, // session restore token
		NULL, // cancellable
		[](GObject *obj, GAsyncResult *res, gpointer data) {
			static_cast<CMouseControlEI *>(data)->handleCreateSession(res);
		},
		this
	);
}

void CMouseControlEI::ProcessEvents()
{
	if (m_ei == NULL) return;
	ei_dispatch(m_ei);
	struct ei_event *event;
	while ((event = ei_get_event(m_ei)) != NULL) {
		enum ei_event_type type = ei_event_get_type(event);
		switch (type) {
			case EI_EVENT_CONNECT:
				/* only when we have the device we consider it open */
				// m_ei_open = true;
				break;
			case EI_EVENT_DISCONNECT:
				m_ei_open = false;
				break;
			case EI_EVENT_SEAT_ADDED: {
				auto seat = ei_event_get_seat(event);
				ei_seat_bind_capabilities(seat,
										  EI_DEVICE_CAP_POINTER,
										  EI_DEVICE_CAP_POINTER_ABSOLUTE,
										  EI_DEVICE_CAP_BUTTON,
										  NULL);
				break;
			}
			case EI_EVENT_DEVICE_ADDED: {
				struct ei_device *device = ei_event_get_device(event);

				if (ei_device_has_capability(device, EI_DEVICE_CAP_POINTER)) {
					slog_write(SLOG_PRIO_DEBUG, "New pointer device: %s",
							   ei_device_get_name(device));
					m_ei_device = ei_device_ref(device);
				} else {
					slog_write(SLOG_PRIO_DEBUG, "New device ignored: %s",
							   ei_device_get_name(device));
				}
				break;
			}
			case EI_EVENT_DEVICE_RESUMED:
				if (ei_event_get_device(event) == m_ei_device) {
					slog_write(SLOG_PRIO_DEBUG, "device resumed, starting emulation");
					ei_device_start_emulating(m_ei_device, ++m_ei_sequence);
					m_ei_open = true;
				}
				break;
			case EI_EVENT_DEVICE_PAUSED:
				if (ei_event_get_device(event) == m_ei_device) {
					slog_write(SLOG_PRIO_DEBUG, "device paused");
					m_ei_open = false;
				}
				break;
		}
		ei_event_unref(event);
	}
	// if (m_ei_open) {
	// 	slog_write(SLOG_PRIO_DEBUG, "sending motion");
	// 	ei_device_pointer_motion(m_ei_device, 50, 50);
	// 	ei_device_frame(m_ei_device, ei_now(m_ei));
	// 	m_ei_open = false;
	// }
}

void CMouseControlEI::GetScreenSize()
{
	// FIXME: docs say it gets the primary, but it does not. Also, will it be consistent with libEI?
	wxDisplay display;
	m_ScreenHeight = display.GetGeometry().GetHeight();
	m_ScreenWidth = display.GetGeometry().GetWidth();
	slog_write (SLOG_PRIO_DEBUG, "display count: %d", display.GetCount());
	slog_write (SLOG_PRIO_DEBUG, "current screen size: %d, %d", m_ScreenWidth, m_ScreenHeight);
}

void CMouseControlEI::GetPointerLocation (int& x, int& y)
{}

void CMouseControlEI::SendMouseCommand (long x, long y, int flags)
{
	// https://gitlab.freedesktop.org/libinput/libei/-/blob/main/tools/ei-demo-client.c#L606
	// https://libinput.pages.freedesktop.org/libei/api/group__libei.html

	/*
	 * ei_device_pointer_motion (struct ei_device *device, double x, double y)
	 * Generate a relative motion event
	 *
	 * ei_device_pointer_motion_absolute (struct ei_device *device, double x, double y)
	 * Generate an absolute motion event
	 *
	 * ei_device_button_button (struct ei_device *device, uint32_t button, bool is_press)
	 * Generate a button event
	 */
}

#endif // WITH_EI
