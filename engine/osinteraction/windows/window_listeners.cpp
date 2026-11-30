#include "window_listeners.h"

using namespace lexgine::osinteraction;
using namespace lexgine::osinteraction::windows;

namespace
{

ControlKeyFlag transformControlFlag(WPARAM wparam)
{
    ControlKeyFlag rv{ 0 };

    if ((wparam & MK_CONTROL) == MK_CONTROL) rv.set(ControlKeyFlag::base_values::ctrl);
    if ((wparam & MK_LBUTTON) == MK_LBUTTON) rv.set(ControlKeyFlag::base_values::left_mouse_button);
    if ((wparam & MK_MBUTTON) == MK_MBUTTON) rv.set(ControlKeyFlag::base_values::middle_mouse_button);
    if ((wparam & MK_RBUTTON) == MK_RBUTTON) rv.set(ControlKeyFlag::base_values::right_mouse_button);
    if ((wparam & MK_SHIFT) == MK_SHIFT) rv.set(ControlKeyFlag::base_values::shift);
    if ((wparam & MK_XBUTTON1) == MK_XBUTTON1) rv.set(ControlKeyFlag::base_values::xbutton1);
    if ((wparam & MK_XBUTTON2) == MK_XBUTTON2) rv.set(ControlKeyFlag::base_values::xbutton2);

    return rv;
}

SystemKey transformSystemKey(uint64_t wparam, uint64_t lparam)
{
    bool isExtendedKey = (0x1000000 & lparam) != 0;

    switch (wparam)
    {
    case VK_TAB:        return SystemKey::tab;
    case VK_CAPITAL:    return SystemKey::caps;
    case VK_SHIFT:      return isExtendedKey ? SystemKey::rshift : SystemKey::lshift;
    case VK_CONTROL:    return isExtendedKey ? SystemKey::rctrl : SystemKey::lctrl;
    case VK_MENU:       return isExtendedKey ? SystemKey::ralt : SystemKey::lalt;
    case VK_BACK:       return SystemKey::backspace;
    case VK_RETURN:     return isExtendedKey ? SystemKey::keypad_enter : SystemKey::enter;
    case VK_ESCAPE:     return SystemKey::esc;

    case VK_F1:
    case VK_F2:
    case VK_F3:
    case VK_F4:
    case VK_F5:
    case VK_F6:
    case VK_F7:
    case VK_F8:
    case VK_F9:
    case VK_F10:
    case VK_F11:
    case VK_F12:
        return static_cast<SystemKey>(static_cast<int>(SystemKey::f1) + wparam - VK_F1);

    case VK_SNAPSHOT:   return SystemKey::print_screen;
    case VK_SCROLL:     return SystemKey::scroll_lock;
    case VK_NUMLOCK:    return SystemKey::num_lock;
    case VK_PAUSE:      return SystemKey::pause;
    case VK_INSERT:     return SystemKey::insert;
    case VK_HOME:       return SystemKey::home;
    case VK_PRIOR:      return SystemKey::page_up;
    case VK_DELETE:     return SystemKey::_delete;
    case VK_END:        return SystemKey::end;
    case VK_NEXT:       return SystemKey::page_down;
    case VK_LEFT:       return SystemKey::arrow_left;
    case VK_RIGHT:      return SystemKey::arrow_right;
    case VK_DOWN:       return SystemKey::arrow_down;
    case VK_UP:         return SystemKey::arrow_up;
    case VK_SPACE:      return SystemKey::space;

    case VK_NUMPAD0:
    case VK_NUMPAD1:
    case VK_NUMPAD2:
    case VK_NUMPAD3:
    case VK_NUMPAD4:
    case VK_NUMPAD5:
    case VK_NUMPAD6:
    case VK_NUMPAD7:
    case VK_NUMPAD8:
    case VK_NUMPAD9:
        return static_cast<SystemKey>(static_cast<int>(SystemKey::num_0) + wparam - VK_NUMPAD0);

    case VK_MULTIPLY:   return SystemKey::multiply;
    case VK_DIVIDE:     return SystemKey::divide;
    case VK_ADD:        return SystemKey::add;
    case VK_SUBTRACT:   return SystemKey::subtract;
    case VK_DECIMAL:    return SystemKey::decimal;

    case VK_OEM_PLUS:     return SystemKey::oem_plus;
    case VK_OEM_COMMA:    return SystemKey::oem_comma;
    case VK_OEM_MINUS:    return SystemKey::oem_minus;
    case VK_OEM_PERIOD:   return SystemKey::oem_period;
    case VK_OEM_1:        return SystemKey::oem_1;
    case VK_OEM_2:        return SystemKey::oem_2;
    case VK_OEM_3:        return SystemKey::oem_3;


        // keys from 0 to 9
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33:
    case 0x34:
    case 0x35:
    case 0x36:
    case 0x37:
    case 0x38:
    case 0x39:
        return static_cast<SystemKey>(static_cast<int>(SystemKey::_0) + wparam - 0x30);


        // keys from A to Z (case insensitive)
    case 0x41:
    case 0x42:
    case 0x43:
    case 0x44:
    case 0x45:
    case 0x46:
    case 0x47:
    case 0x48:
    case 0x49:
    case 0x4A:
    case 0x4B:
    case 0x4C:
    case 0x4D:
    case 0x4E:
    case 0x4F:
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x53:
    case 0x54:
    case 0x55:
    case 0x56:
    case 0x57:
    case 0x58:
    case 0x59:
    case 0x5A:
        return static_cast<SystemKey>(static_cast<int>(SystemKey::A) + wparam - 0x41);

    case VK_LBUTTON: return SystemKey::mouse_left_button;
    case VK_RBUTTON: return SystemKey::mouse_right_button;
    case VK_MBUTTON: return SystemKey::mouse_middle_button;
    case VK_XBUTTON1: return SystemKey::mouse_x_button_1;
    case VK_XBUTTON2: return SystemKey::mouse_x_button_2;

    default:
        return SystemKey::unknown;
    }
}


//! Helper template structure that defines integer type of the same size as the "size of pointers" on the underlying platform
template<unsigned char> struct pointer_sized_int;
template<> struct pointer_sized_int<4> { using type = uint32_t; };
template<> struct pointer_sized_int<8> { using type = uint64_t; };

}


bool KeyInputListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1,
    uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    bool is_key_down = false;

    switch (message)
    {
    case WM_KEYDOWN:
        return keyDown(transformSystemKey(wparam, lparam));

    case WM_KEYUP:
        return keyUp(transformSystemKey(wparam, lparam));

    case WM_CHAR:
    {
        return character(wparam);
    }

    case WM_SYSKEYDOWN:
        return systemKeyDown(transformSystemKey(wparam, lparam));

    case WM_SYSKEYUP:
        return systemKeyUp(transformSystemKey(wparam, lparam));

    default:
        __assume(0);
    }

    return false;
}



bool MouseButtonListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1,
    uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    uint16_t x = static_cast<uint16_t>(lparam & 0xFFFF);
    uint16_t y = static_cast<uint16_t>(lparam >> 16);
    ControlKeyFlag control_key_flag = transformControlFlag(static_cast<WPARAM>(wparam));

    MouseButton button;
    bool is_button_pressed = false;
    bool is_button_double_clicked = false;
    bool is_horizontal_wheel_moved = false;
    uint16_t x_button_id = 0xFF;

    switch (message)
    {
    case WM_LBUTTONDOWN:
        is_button_pressed = true;

    case WM_LBUTTONUP:
        button = MouseButton::left;
        break;

    case WM_MBUTTONDOWN:
        is_button_pressed = true;
    case WM_MBUTTONUP:
        button = MouseButton::middle;
        break;

    case WM_RBUTTONDOWN:
        is_button_pressed = true;
    case WM_RBUTTONUP:
        button = MouseButton::right;
        break;

    case WM_XBUTTONDOWN:
        is_button_pressed = true;
    case WM_XBUTTONUP:
        button = MouseButton::x;
        x_button_id = static_cast<uint16_t>(wparam >> 16);
        break;

    case WM_LBUTTONDBLCLK:
        is_button_double_clicked = true;
        button = MouseButton::left;
        break;

    case WM_RBUTTONDBLCLK:
        is_button_double_clicked = true;
        button = MouseButton::right;
        break;

    case WM_XBUTTONDBLCLK:
        is_button_double_clicked = true;
        button = MouseButton::x;
        x_button_id = static_cast<uint16_t>(wparam >> 16);
        break;

    case WM_MOUSEHWHEEL:
        is_horizontal_wheel_moved = true;
    case WM_MOUSEWHEEL:
        return wheelMove(static_cast<double>(GET_WHEEL_DELTA_WPARAM(wparam)) / WHEEL_DELTA, is_horizontal_wheel_moved, control_key_flag, x, y);

    default:
        __assume(0);
    }

    if (is_button_double_clicked)
    {
        return doubleClick(button, x_button_id, control_key_flag, x, y);
    }
    return is_button_pressed
        ? buttonDown(button, x_button_id, control_key_flag, x, y)
        : buttonUp(button, x_button_id, control_key_flag, x, y);
}



MouseMoveListener::MouseMoveListener():
    m_mouse_tracking_flags{ TME_HOVER | TME_LEAVE }
{

}


bool MouseMoveListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1,
    uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    uint16_t x = lparam & 0xFFFF;
    uint16_t y = (lparam & 0xFFFF0000) >> 16;
    ControlKeyFlag control_key_flag = transformControlFlag(static_cast<WPARAM>(wparam));
    bool success = false;    // 'true' if the message processing succeeds

    TRACKMOUSEEVENT track_mouse_event;
    track_mouse_event.cbSize = sizeof(TRACKMOUSEEVENT);
    track_mouse_event.hwndTrack = reinterpret_cast<Window*>(static_cast<pointer_sized_int<sizeof(Window*)>::type>(p_window))->native();
    track_mouse_event.dwHoverTime = HOVER_DEFAULT;
    track_mouse_event.dwFlags = m_mouse_tracking_flags;

    switch (message)
    {
    case WM_MOUSEMOVE:
        success = move(x, y, control_key_flag);
        break;

    case WM_MOUSEHOVER:
        m_mouse_tracking_flags = TME_LEAVE;
        track_mouse_event.dwFlags = m_mouse_tracking_flags;
        success = enter_client_area();
        break;

    case WM_MOUSELEAVE:
        m_mouse_tracking_flags = TME_HOVER;
        track_mouse_event.dwFlags = m_mouse_tracking_flags;
        success = leave_client_area();
        break;
    }

    TrackMouseEvent(&track_mouse_event);

    return success;
}



bool WindowSizeChangeListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam,
    uint64_t reserved1, uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    uint16_t new_width = lparam & 0xFFFF;
    uint16_t new_height = static_cast<uint16_t>(lparam >> 16);

    switch (wparam)
    {
    case SIZE_MAXIMIZED:
        return maximized(new_width, new_height);

    case SIZE_MINIMIZED:
        return minimized();

    case SIZE_RESTORED:
        return size_changed(new_width, new_height);

    default:
        return true;
    }
}




bool ClientAreaUpdateListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1,
    uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    bool success = false;    // 'true' if the message processing succeeds

    core::math::Rectangle rect{ core::math::Vector2f{0}, 0, 0 };
    HWND hWnd = reinterpret_cast<Window*>(static_cast<pointer_sized_int<sizeof(Window*)>::type>(p_window))->native();
    RECT windows_rect;

    if (GetUpdateRect(hWnd, &windows_rect, FALSE))
    {
        rect.setUpperLeft(core::math::Vector2f{ static_cast<float>(windows_rect.left), static_cast<float>(windows_rect.top) });
        rect.setSize(static_cast<float>(windows_rect.right - windows_rect.left), static_cast<float>(windows_rect.top - windows_rect.bottom));

        PAINTSTRUCT ps;
        ps.hdc = GetDC(hWnd);
        ps.fErase = FALSE;
        ps.rcPaint = windows_rect;
        BeginPaint(hWnd, &ps);
        success = paint(rect);
        EndPaint(hWnd, &ps);
    }
    else
    {
        PAINTSTRUCT ps{};
        BeginPaint(hWnd, &ps);
        success = paint(rect);
        EndPaint(hWnd, &ps);
    }

    return success;
}



bool CursorUpdateListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1, uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    if ((lparam & 0xFFFF) == HTCLIENT) return setCursor(wparam, lparam);
    return true;
}



bool FocusUpdateListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1, uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    switch (message)
    {
    case WM_SETFOCUS:
        return setFocus(wparam);

    case WM_KILLFOCUS:
        return killFocus(wparam);
    }
    return true;
}



bool lexgine::osinteraction::windows::InputLanguageChangeListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1, uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    return inputLanguageChanged();
}

bool lexgine::osinteraction::windows::DpiChangeListener::process_message(uint64_t message, uint64_t p_window, uint64_t wparam, uint64_t lparam, uint64_t reserved1, uint64_t reserved2, uint64_t reserved3, uint64_t reserved4, uint64_t reserved5)
{
    return dpiChanged(static_cast<uint32_t>(LOWORD(wparam)));
}
