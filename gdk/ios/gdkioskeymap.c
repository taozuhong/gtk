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

#include "gdkioskeymap-private.h"

/* Identity keymap: UIKit delivers already-resolved characters and HID
 * usages, which the event translation layer maps to GDK keyvals. */

G_DEFINE_TYPE (GdkIOSKeymap, gdk_ios_keymap, GDK_TYPE_KEYMAP)

static PangoDirection
gdk_ios_keymap_get_direction (GdkKeymap *keymap)
{
  return PANGO_DIRECTION_NEUTRAL;
}

static gboolean
gdk_ios_keymap_have_bidi_layouts (GdkKeymap *keymap)
{
  return FALSE;
}

static gboolean
gdk_ios_keymap_get_caps_lock_state (GdkKeymap *keymap)
{
  return FALSE;
}

static gboolean
gdk_ios_keymap_get_num_lock_state (GdkKeymap *keymap)
{
  return FALSE;
}

static gboolean
gdk_ios_keymap_get_scroll_lock_state (GdkKeymap *keymap)
{
  return FALSE;
}

static gboolean
gdk_ios_keymap_get_entries_for_keyval (GdkKeymap *keymap,
                                       guint keyval,
                                       GArray *keys)
{
  GdkKeymapKey key = { .keycode = keyval, .group = 0, .level = 0 };

  g_array_append_val (keys, key);

  return TRUE;
}

static gboolean
gdk_ios_keymap_get_entries_for_keycode (GdkKeymap *keymap,
                                        guint hardware_keycode,
                                        GdkKeymapKey **keys,
                                        guint **keyvals,
                                        int *n_entries)
{
  if (n_entries)
    *n_entries = 1;
  if (keys)
    {
      *keys = g_new0 (GdkKeymapKey, 1);
      (*keys)[0].keycode = hardware_keycode;
    }
  if (keyvals)
    {
      *keyvals = g_new0 (guint, 1);
      (*keyvals)[0] = hardware_keycode;
    }

  return TRUE;
}

static guint
gdk_ios_keymap_lookup_key (GdkKeymap *keymap,
                           const GdkKeymapKey *key)
{
  return key->keycode;
}

static gboolean
gdk_ios_keymap_translate_keyboard_state (GdkKeymap *keymap,
                                         guint hardware_keycode,
                                         GdkModifierType state,
                                         int group,
                                         guint *keyval,
                                         int *effective_group,
                                         int *level,
                                         GdkModifierType *consumed_modifiers)
{
  if (keyval)
    *keyval = hardware_keycode;
  if (effective_group)
    *effective_group = 0;
  if (level)
    *level = 0;
  if (consumed_modifiers)
    *consumed_modifiers = 0;

  return TRUE;
}

static void
gdk_ios_keymap_class_init (GdkIOSKeymapClass *klass)
{
  GdkKeymapClass *keymap_class = GDK_KEYMAP_CLASS (klass);

  keymap_class->get_direction = gdk_ios_keymap_get_direction;
  keymap_class->have_bidi_layouts = gdk_ios_keymap_have_bidi_layouts;
  keymap_class->get_caps_lock_state = gdk_ios_keymap_get_caps_lock_state;
  keymap_class->get_num_lock_state = gdk_ios_keymap_get_num_lock_state;
  keymap_class->get_scroll_lock_state = gdk_ios_keymap_get_scroll_lock_state;
  keymap_class->get_entries_for_keyval = gdk_ios_keymap_get_entries_for_keyval;
  keymap_class->get_entries_for_keycode = gdk_ios_keymap_get_entries_for_keycode;
  keymap_class->lookup_key = gdk_ios_keymap_lookup_key;
  keymap_class->translate_keyboard_state = gdk_ios_keymap_translate_keyboard_state;
}

static void
gdk_ios_keymap_init (GdkIOSKeymap *self)
{
}
