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

#pragma once

#include "gdkdrop.h"

G_BEGIN_DECLS

#define GDK_TYPE_IOS_DROP (gdk_ios_drop_get_type ())

GType gdk_ios_drop_get_type (void);

void gdk_ios_drop_set_item_provider (GdkDrop *drop,
                                     gpointer item_provider);
GdkDragAction gdk_ios_drop_get_possible_actions (GdkDrop *drop);

G_END_DECLS
