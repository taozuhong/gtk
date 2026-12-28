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

/* Printable HID usages use the US layout as a fallback when UIKit does not
 * provide layout-specific characters (for example while a command modifier is
 * held). Special keys are resolved by their UIKit enum names below. */
static const struct {
  guint keycode;
  guint keyval;
  guint shifted_keyval;
} keysym_table[] = {
  { UIKeyboardHIDUsageKeyboard1, GDK_KEY_1, GDK_KEY_exclam },
  { UIKeyboardHIDUsageKeyboard2, GDK_KEY_2, GDK_KEY_at },
  { UIKeyboardHIDUsageKeyboard3, GDK_KEY_3, GDK_KEY_numbersign },
  { UIKeyboardHIDUsageKeyboard4, GDK_KEY_4, GDK_KEY_dollar },
  { UIKeyboardHIDUsageKeyboard5, GDK_KEY_5, GDK_KEY_percent },
  { UIKeyboardHIDUsageKeyboard6, GDK_KEY_6, GDK_KEY_asciicircum },
  { UIKeyboardHIDUsageKeyboard7, GDK_KEY_7, GDK_KEY_ampersand },
  { UIKeyboardHIDUsageKeyboard8, GDK_KEY_8, GDK_KEY_asterisk },
  { UIKeyboardHIDUsageKeyboard9, GDK_KEY_9, GDK_KEY_parenleft },
  { UIKeyboardHIDUsageKeyboard0, GDK_KEY_0, GDK_KEY_parenright },
  { UIKeyboardHIDUsageKeyboardSpacebar, GDK_KEY_space, GDK_KEY_space },
  { UIKeyboardHIDUsageKeyboardHyphen, GDK_KEY_minus, GDK_KEY_underscore },
  { UIKeyboardHIDUsageKeyboardEqualSign, GDK_KEY_equal, GDK_KEY_plus },
  { UIKeyboardHIDUsageKeyboardOpenBracket, GDK_KEY_bracketleft, GDK_KEY_braceleft },
  { UIKeyboardHIDUsageKeyboardCloseBracket, GDK_KEY_bracketright, GDK_KEY_braceright },
  { UIKeyboardHIDUsageKeyboardBackslash, GDK_KEY_backslash, GDK_KEY_bar },
  { UIKeyboardHIDUsageKeyboardNonUSPound, GDK_KEY_numbersign, GDK_KEY_asciitilde },
  { UIKeyboardHIDUsageKeyboardSemicolon, GDK_KEY_semicolon, GDK_KEY_colon },
  { UIKeyboardHIDUsageKeyboardQuote, GDK_KEY_apostrophe, GDK_KEY_quotedbl },
  { UIKeyboardHIDUsageKeyboardGraveAccentAndTilde, GDK_KEY_grave, GDK_KEY_asciitilde },
  { UIKeyboardHIDUsageKeyboardComma, GDK_KEY_comma, GDK_KEY_less },
  { UIKeyboardHIDUsageKeyboardPeriod, GDK_KEY_period, GDK_KEY_greater },
  { UIKeyboardHIDUsageKeyboardSlash, GDK_KEY_slash, GDK_KEY_question },
  { UIKeyboardHIDUsageKeyboardNonUSBackslash, GDK_KEY_backslash, GDK_KEY_bar },
};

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
_gdk_ios_keysyms_translate_keycode (guint    hardware_keycode,
                                    gboolean shifted)
{
  if (hardware_keycode >= UIKeyboardHIDUsageKeyboardA &&
      hardware_keycode <= UIKeyboardHIDUsageKeyboardZ)
    {
      guint offset = hardware_keycode - UIKeyboardHIDUsageKeyboardA;

      return shifted ? GDK_KEY_A + offset : GDK_KEY_a + offset;
    }

  for (guint i = 0; i < G_N_ELEMENTS (keysym_table); i++)
    {
      if (keysym_table[i].keycode == hardware_keycode)
        return shifted ? keysym_table[i].shifted_keyval
                       : keysym_table[i].keyval;
    }

  switch (hardware_keycode)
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
    case UIKeyboardHIDUsageKeypadNumLock:
      return GDK_KEY_Num_Lock;
    case UIKeyboardHIDUsageKeyboardScrollLock:
      return GDK_KEY_Scroll_Lock;
    case UIKeyboardHIDUsageKeyboardPrintScreen:
      return GDK_KEY_Print;
    case UIKeyboardHIDUsageKeyboardPause:
      return GDK_KEY_Pause;
    case UIKeyboardHIDUsageKeypadSlash:
      return GDK_KEY_KP_Divide;
    case UIKeyboardHIDUsageKeypadAsterisk:
      return GDK_KEY_KP_Multiply;
    case UIKeyboardHIDUsageKeypadHyphen:
      return GDK_KEY_KP_Subtract;
    case UIKeyboardHIDUsageKeypadPlus:
      return GDK_KEY_KP_Add;
    case UIKeyboardHIDUsageKeypad1:
      return GDK_KEY_KP_1;
    case UIKeyboardHIDUsageKeypad2:
      return GDK_KEY_KP_2;
    case UIKeyboardHIDUsageKeypad3:
      return GDK_KEY_KP_3;
    case UIKeyboardHIDUsageKeypad4:
      return GDK_KEY_KP_4;
    case UIKeyboardHIDUsageKeypad5:
      return GDK_KEY_KP_5;
    case UIKeyboardHIDUsageKeypad6:
      return GDK_KEY_KP_6;
    case UIKeyboardHIDUsageKeypad7:
      return GDK_KEY_KP_7;
    case UIKeyboardHIDUsageKeypad8:
      return GDK_KEY_KP_8;
    case UIKeyboardHIDUsageKeypad9:
      return GDK_KEY_KP_9;
    case UIKeyboardHIDUsageKeypad0:
      return GDK_KEY_KP_0;
    case UIKeyboardHIDUsageKeypadPeriod:
      return GDK_KEY_KP_Decimal;
    case UIKeyboardHIDUsageKeypadEqualSign:
      return GDK_KEY_KP_Equal;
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
      return GDK_KEY_VoidSymbol;
    }
}

guint
_gdk_ios_keysyms_get_keyval (UIKey *key)
{
  GdkModifierType state = _gdk_ios_keysyms_get_modifiers (key.modifierFlags);
  gboolean shifted = (state & (GDK_SHIFT_MASK | GDK_LOCK_MASK)) != 0;
  guint keyval;

  /* UIKit resolves the layout-specific character for printable keys. Avoid
   * the control characters reported while Control or Command is held. */
  if ((state & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_META_MASK)) == 0)
    {
      NSString *chars = key.characters;

      if (chars.length > 0)
        {
          unichar uc = [chars characterAtIndex:0];

          if (uc >= 0x20 && uc != 0x7f)
            {
              keyval = gdk_unicode_to_keyval (uc);
              if (keyval != GDK_KEY_VoidSymbol)
                return keyval;
            }
        }
    }

  keyval = _gdk_ios_keysyms_translate_keycode (key.keyCode, shifted);
  if (keyval != GDK_KEY_VoidSymbol)
    return keyval;

  if (key.charactersIgnoringModifiers.length > 0)
    {
      unichar uc = [key.charactersIgnoringModifiers characterAtIndex:0];

      if (uc >= 0x20 && uc != 0x7f)
        return gdk_unicode_to_keyval (uc);
    }

  return GDK_KEY_VoidSymbol;
}
