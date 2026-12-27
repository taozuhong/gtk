/*
 * Copyright (c) 2026 The GTK Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library. If not, see <http://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#import <UIKit/UIKit.h>

#include <gdk/gdkkeysyms.h>

#include "gdkioskeysyms-private.h"

GdkModifierType
_gdk_ios_keysyms_get_modifiers (UIKeyModifierFlags flags)
{
  GdkModifierType state = 0;

  if (flags & UIKeyModifierShift)
    state |= GDK_SHIFT_MASK;
  if (flags & UIKeyModifierControl)
    state |= GDK_CONTROL_MASK;
  if (flags & UIKeyModifierAlternate)
    state |= GDK_ALT_MASK;
  if (flags & UIKeyModifierCommand)
    state |= GDK_META_MASK;
  if (flags & UIKeyModifierAlphaShift)
    state |= GDK_LOCK_MASK;

  return state;
}

guint
_gdk_ios_keysyms_get_keyval (UIKey *key)
{
  switch (key.keyCode)
    {
    case UIKeyboardHIDUsageKeyboardReturnOrEnter:
      return GDK_KEY_Return;
    case UIKeyboardHIDUsageKeypadEnter:
      return GDK_KEY_KP_Enter;
    case UIKeyboardHIDUsageKeyboardEscape:
      return GDK_KEY_Escape;
    case UIKeyboardHIDUsageKeyboardDeleteOrBackspace:
      return GDK_KEY_BackSpace;
    case UIKeyboardHIDUsageKeyboardDeleteForward:
      return GDK_KEY_Delete;
    case UIKeyboardHIDUsageKeyboardTab:
      return GDK_KEY_Tab;
    case UIKeyboardHIDUsageKeyboardUpArrow:
      return GDK_KEY_Up;
    case UIKeyboardHIDUsageKeyboardDownArrow:
      return GDK_KEY_Down;
    case UIKeyboardHIDUsageKeyboardLeftArrow:
      return GDK_KEY_Left;
    case UIKeyboardHIDUsageKeyboardRightArrow:
      return GDK_KEY_Right;
    case UIKeyboardHIDUsageKeyboardHome:
      return GDK_KEY_Home;
    case UIKeyboardHIDUsageKeyboardEnd:
      return GDK_KEY_End;
    case UIKeyboardHIDUsageKeyboardPageUp:
      return GDK_KEY_Page_Up;
    case UIKeyboardHIDUsageKeyboardPageDown:
      return GDK_KEY_Page_Down;
    case UIKeyboardHIDUsageKeyboardInsert:
      return GDK_KEY_Insert;
    case UIKeyboardHIDUsageKeyboardLeftShift:
      return GDK_KEY_Shift_L;
    case UIKeyboardHIDUsageKeyboardRightShift:
      return GDK_KEY_Shift_R;
    case UIKeyboardHIDUsageKeyboardLeftControl:
      return GDK_KEY_Control_L;
    case UIKeyboardHIDUsageKeyboardRightControl:
      return GDK_KEY_Control_R;
    case UIKeyboardHIDUsageKeyboardLeftAlt:
      return GDK_KEY_Alt_L;
    case UIKeyboardHIDUsageKeyboardRightAlt:
      return GDK_KEY_Alt_R;
    case UIKeyboardHIDUsageKeyboardLeftGUI:
      return GDK_KEY_Meta_L;
    case UIKeyboardHIDUsageKeyboardRightGUI:
      return GDK_KEY_Meta_R;
    case UIKeyboardHIDUsageKeyboardCapsLock:
      return GDK_KEY_Caps_Lock;
    case UIKeyboardHIDUsageKeyboardF1:
      return GDK_KEY_F1;
    case UIKeyboardHIDUsageKeyboardF2:
      return GDK_KEY_F2;
    case UIKeyboardHIDUsageKeyboardF3:
      return GDK_KEY_F3;
    case UIKeyboardHIDUsageKeyboardF4:
      return GDK_KEY_F4;
    case UIKeyboardHIDUsageKeyboardF5:
      return GDK_KEY_F5;
    case UIKeyboardHIDUsageKeyboardF6:
      return GDK_KEY_F6;
    case UIKeyboardHIDUsageKeyboardF7:
      return GDK_KEY_F7;
    case UIKeyboardHIDUsageKeyboardF8:
      return GDK_KEY_F8;
    case UIKeyboardHIDUsageKeyboardF9:
      return GDK_KEY_F9;
    case UIKeyboardHIDUsageKeyboardF10:
      return GDK_KEY_F10;
    case UIKeyboardHIDUsageKeyboardF11:
      return GDK_KEY_F11;
    case UIKeyboardHIDUsageKeyboardF12:
      return GDK_KEY_F12;
    default:
      break;
    }

  NSString *chars = key.charactersIgnoringModifiers;
  if (chars.length > 0)
    {
      gunichar uc = [chars characterAtIndex:0];
      guint keyval = gdk_unicode_to_keyval (uc);

      if (keyval != (uc | 0x01000000) || uc >= 0x20)
        return keyval;
    }

  return GDK_KEY_VoidSymbol;
}
